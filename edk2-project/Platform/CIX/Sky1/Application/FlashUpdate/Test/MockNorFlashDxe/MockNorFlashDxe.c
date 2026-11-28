/** @file
  A Sky1 NOR flash in RAM, for running FlashUpdate and CIX's
  FwUpdateProtocolDxe under QEMU (emu/test-flashupdate.py).

  It puts on one handle what Silicon/CIX/Sky1/Drivers/NorFlashStmmRuntimeDxe
  puts there: the NOR flash device path (gCixNorFlashDevicePathGuid, index
  0), block I/O under gCixFlashBlockIoProtocolGuid and DiskIo, inside a
  NOR_FLASH_INSTANCE (CIX's update driver reaches the block size through
  INSTANCE_FROM_DISKIO_THIS).  It also installs CIX_FW_VERSION_PROTOCOL
  with a "running" version, as FwVersionDxe does.

  Its contents come from \nor.bin on the volume it was loaded from (the rest
  of the 8 MiB is 0xFF).  Faults, each read from a file of the same volume
  holding one hexadecimal number:
    \mockfail.txt  a write that covers this offset fails (EFI_DEVICE_ERROR)
    \mockflip.txt  the first write that covers this offset stores the byte
                   with bit 0 flipped (the driver's read-back then differs)

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/FileInfo.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/FwVersionProtocol.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/NorFlashLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#define MOCK_FLASH_SIZE  SIZE_8MB
#define MOCK_BLOCK_SIZE  SIZE_4KB

extern EFI_GUID  gCixNorFlashDevicePathGuid;
extern EFI_GUID  gCixFlashBlockIoProtocolGuid;
extern EFI_GUID  gCixFwVersionProtocolGuid;

STATIC NOR_FLASH_INSTANCE       *mInstance;
STATIC UINT8                    *mFlash;
STATIC UINT64                   mFailAt = MAX_UINT64;
STATIC UINT64                   mFlipAt = MAX_UINT64;
STATIC CIX_FW_VERSION_PROTOCOL  mFwVersion;

STATIC
EFI_STATUS
EFIAPI
MockReadDisk (
  IN  EFI_DISK_IO_PROTOCOL  *This,
  IN  UINT32                MediaId,
  IN  UINT64                Offset,
  IN  UINTN                 BufferSize,
  OUT VOID                  *Buffer
  )
{
  NOR_FLASH_INSTANCE  *Instance;

  Instance = INSTANCE_FROM_DISKIO_THIS (This);
  if (MediaId != Instance->Media.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if ((Offset > MOCK_FLASH_SIZE) || (BufferSize > MOCK_FLASH_SIZE - Offset)) {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (Buffer, mFlash + Offset, BufferSize);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MockWriteDisk (
  IN EFI_DISK_IO_PROTOCOL  *This,
  IN UINT32                MediaId,
  IN UINT64                Offset,
  IN UINTN                 BufferSize,
  IN VOID                  *Buffer
  )
{
  NOR_FLASH_INSTANCE  *Instance;
  UINT64              Stop;

  Instance = INSTANCE_FROM_DISKIO_THIS (This);
  if (MediaId != Instance->Media.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if ((Offset > MOCK_FLASH_SIZE) || (BufferSize > MOCK_FLASH_SIZE - Offset)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((mFailAt >= Offset) && (mFailAt < Offset + BufferSize)) {
    // what came before the failing sector is written, as on the real part
    Stop = mFailAt & ~(UINT64)(MOCK_BLOCK_SIZE - 1);
    if (Stop > Offset) {
      CopyMem (mFlash + Offset, Buffer, (UINTN)(Stop - Offset));
    }

    Print (L"[mock nor] write 0x%lx+0x%lx fails at 0x%lx\n", Offset, (UINT64)BufferSize, mFailAt);
    return EFI_DEVICE_ERROR;
  }

  //
  // Time like the part's (about 20 ms per 4 KiB sector erased and
  // written; here a tenth of it), so the tools' progress timers run.
  //
  gBS->Stall ((BufferSize / MOCK_BLOCK_SIZE) * 2000);
  CopyMem (mFlash + Offset, Buffer, BufferSize);
  if ((mFlipAt >= Offset) && (mFlipAt < Offset + BufferSize)) {
    mFlash[mFlipAt] ^= 1;
    Print (L"[mock nor] write 0x%lx+0x%lx: bit 0 of 0x%lx flipped\n", Offset, (UINT64)BufferSize, mFlipAt);
    mFlipAt = MAX_UINT64;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MockBlockReset (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN BOOLEAN                ExtendedVerification
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MockReadBlocks (
  IN  EFI_BLOCK_IO_PROTOCOL  *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                   *Buffer
  )
{
  return MockReadDisk (&mInstance->DiskIoProtocol, MediaId, MultU64x32 (Lba, MOCK_BLOCK_SIZE), BufferSize, Buffer);
}

STATIC
EFI_STATUS
EFIAPI
MockWriteBlocks (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                   *Buffer
  )
{
  return MockWriteDisk (&mInstance->DiskIoProtocol, MediaId, MultU64x32 (Lba, MOCK_BLOCK_SIZE), BufferSize, Buffer);
}

STATIC
EFI_STATUS
EFIAPI
MockFlushBlocks (
  IN EFI_BLOCK_IO_PROTOCOL  *This
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
ReadVolumeFile (
  IN  EFI_FILE_PROTOCOL  *Root,
  IN  CHAR16             *Name,
  OUT UINT8              **Data,
  OUT UINTN              *Size
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *File;
  EFI_FILE_INFO      *Info;
  UINTN              InfoSize;

  Status = Root->Open (Root, &File, Name, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  InfoSize = SIZE_OF_EFI_FILE_INFO + 512;
  Info     = AllocateZeroPool (InfoSize);
  Status   = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (!EFI_ERROR (Status)) {
    *Size  = (UINTN)Info->FileSize;
    *Data  = AllocateZeroPool (*Size + 1);
    Status = File->Read (File, Size, *Data);
  }

  FreePool (Info);
  File->Close (File);
  return Status;
}

STATIC
UINT64
ReadHexFile (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CHAR16             *Name
  )
{
  UINT8   *Data;
  UINTN   Size;
  UINT64  Value;

  if (EFI_ERROR (ReadVolumeFile (Root, Name, &Data, &Size))) {
    return MAX_UINT64;
  }

  Value = AsciiStrHexToUint64 ((CHAR8 *)Data);
  FreePool (Data);
  Print (L"[mock nor] %s: 0x%lx\n", Name, Value);
  return Value;
}

EFI_STATUS
EFIAPI
MockNorFlashDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                       Status;
  EFI_LOADED_IMAGE_PROTOCOL        *Loaded;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  UINT8                            *Data;
  UINTN                            Size;

  mFlash = AllocatePool (MOCK_FLASH_SIZE);
  if (mFlash == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  SetMem (mFlash, MOCK_FLASH_SIZE, 0xFF);

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status)) {
    Status = gBS->HandleProtocol (Loaded->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  }

  if (!EFI_ERROR (Status)) {
    Status = Fs->OpenVolume (Fs, &Root);
  }

  if (!EFI_ERROR (Status)) {
    if (!EFI_ERROR (ReadVolumeFile (Root, L"\\nor.bin", &Data, &Size))) {
      CopyMem (mFlash, Data, MIN (Size, MOCK_FLASH_SIZE));
      FreePool (Data);
      Print (L"[mock nor] nor.bin: 0x%lx bytes\n", (UINT64)Size);
    }

    mFailAt = ReadHexFile (Root, L"\\mockfail.txt");
    mFlipAt = ReadHexFile (Root, L"\\mockflip.txt");
    Root->Close (Root);
  }

  mInstance = AllocateRuntimeZeroPool (sizeof (NOR_FLASH_INSTANCE));
  if (mInstance == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  mInstance->Signature         = NOR_FLASH_SIGNATURE;
  mInstance->Size              = MOCK_FLASH_SIZE;
  mInstance->Media.MediaId     = 0;
  mInstance->Media.MediaPresent = TRUE;
  mInstance->Media.BlockSize   = MOCK_BLOCK_SIZE;
  mInstance->Media.LastBlock   = (MOCK_FLASH_SIZE / MOCK_BLOCK_SIZE) - 1;
  mInstance->Media.IoAlign     = 4;

  mInstance->BlockIoProtocol.Revision    = EFI_BLOCK_IO_PROTOCOL_REVISION2;
  mInstance->BlockIoProtocol.Media       = &mInstance->Media;
  mInstance->BlockIoProtocol.Reset       = MockBlockReset;
  mInstance->BlockIoProtocol.ReadBlocks  = MockReadBlocks;
  mInstance->BlockIoProtocol.WriteBlocks = MockWriteBlocks;
  mInstance->BlockIoProtocol.FlushBlocks = MockFlushBlocks;

  mInstance->DiskIoProtocol.Revision  = EFI_DISK_IO_PROTOCOL_REVISION;
  mInstance->DiskIoProtocol.ReadDisk  = MockReadDisk;
  mInstance->DiskIoProtocol.WriteDisk = MockWriteDisk;

  mInstance->DevicePath.Vendor.Header.Type    = HARDWARE_DEVICE_PATH;
  mInstance->DevicePath.Vendor.Header.SubType = HW_VENDOR_DP;
  SetDevicePathNodeLength (&mInstance->DevicePath.Vendor, sizeof (VENDOR_DEVICE_PATH) + 1);
  CopyGuid (&mInstance->DevicePath.Vendor.Guid, &gCixNorFlashDevicePathGuid);
  mInstance->DevicePath.Index = 0;
  SetDevicePathEndNode (&mInstance->DevicePath.End);

  //
  // As FwVersionDxe: "$UEFI_FIRMWARE$", NUL, version 1, the running UEFI's version
  //
  CopyMem (mFwVersion.FwHeader.Signature, "$UEFI_FIRMWARE$", 16);
  mFwVersion.FwHeader.HeaderVersion = FW_PROTOCOL_VERSION;
  AsciiStrCpyS (mFwVersion.FwHeader.FwVersion, sizeof (mFwVersion.FwHeader.FwVersion), "mock-running-version");

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mInstance->Handle,
                  &gEfiDevicePathProtocolGuid,
                  &mInstance->DevicePath,
                  &gCixFlashBlockIoProtocolGuid,
                  &mInstance->BlockIoProtocol,
                  &gEfiDiskIoProtocolGuid,
                  &mInstance->DiskIoProtocol,
                  NULL
                  );
  if (!EFI_ERROR (Status)) {
    Status = gBS->InstallProtocolInterface (&ImageHandle, &gCixFwVersionProtocolGuid, EFI_NATIVE_INTERFACE, &mFwVersion);
  }

  Print (L"[mock nor] 0x%x bytes, block 0x%x: %r\n", MOCK_FLASH_SIZE, MOCK_BLOCK_SIZE, Status);
  return Status;
}
