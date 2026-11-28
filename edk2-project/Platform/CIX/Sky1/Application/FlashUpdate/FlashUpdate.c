/** @file
  FlashUpdate: write and read the SPI NOR flash of CIX Sky1 boards from the
  UEFI shell.

  An open replacement for CIX's FlashUpdate.efi
  (edk2-non-osi/Platform/CIX/Sky1/FlashTool, v1.04 and v1.05), written from
  what that tool does (differences.md next to this file).  It takes the same
  options and writes through the same CIX_FW_UPDATE_PROTOCOL
  (Platform/CIX/Sky1/Drivers/FirmwareUpdateDxe, in every board's firmware),
  so what lands on the flash is what CIX's tool would write.  It checks an
  image before handing it to that driver, reads the flash through the NOR
  flash driver's DiskIo (the driver's own FirmwareRead exists in its debug
  builds only), compares what was written, and reports a failure as one.

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/CixFwUpdateProtocol.h>
#include <Protocol/FwVersionProtocol.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/ShellLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>

#include "FlashUpdate.h"
#include "Sha256.h"

extern EFI_GUID  gCixFirmwareUpdateProtocolGuid;
extern EFI_GUID  gCixFwVersionProtocolGuid;
extern EFI_GUID  gCixNorFlashDevicePathGuid;
extern EFI_GUID  gCixFlashBlockIoProtocolGuid;

STATIC CONST SHELL_PARAM_ITEM  mParams[] = {
  { L"-?",     TypeFlag  },
  { L"-h",     TypeFlag  },
  { L"-f",     TypeValue },
  { L"-s",     TypeValue },
  { L"-r",     TypeValue },
  { L"-mem",   TypeValue },
  { L"-pm",    TypeValue },
  { L"-dump",  TypeValue },     // -b is the shell's page break
  { L"-i",     TypeFlag  },
  { L"-n",     TypeFlag  },
  { L"-force", TypeFlag  },
  { NULL,      TypeMax   }
};

STATIC CIX_FW_UPDATE_PROTOCOL  *mFwUpdate;
STATIC EFI_DISK_IO_PROTOCOL    *mNorDiskIo;
STATIC UINT32                  mNorMediaId;
STATIC FU_ONBOARD              mOnboard;
STATIC BOOLEAN                 mForce;

STATIC volatile UINTN          mPercent;
STATIC BOOLEAN                 mShowPercent;
STATIC UINTN                   mSeconds;
STATIC UINTN                   mMinutes;
STATIC UINTN                   mSavedAttribute;

// --------------------------------------------------------------------------
// Names
// --------------------------------------------------------------------------

STATIC
CONST CHAR16 *
TypeName (
  IN UINT32  Type
  )
{
  switch (Type) {
    case FU_TYPE_BOOTLOADER1:  return L"bootloader1";
    case FU_TYPE_BOOTLOADER2:  return L"bootloader2";
    case FU_TYPE_MEM_CONFIG:   return L"memory_config";
    case FU_TYPE_PM_CONFIG:    return L"pm_config";
    case FU_TYPE_SECURE_DEBUG: return L"secure_debug";
    case FU_TYPE_SE_CONFIG:    return L"se_config";
    case FU_TYPE_BOOTLOADER3:  return L"bootloader3 (UEFI)";
    case FU_TYPE_SFH:          return L"sfh_fw";
    case FU_TYPE_TZ_CONFIG:    return L"trustzone_config";
    case FU_TYPE_EC:           return L"ec";
    case FU_TYPE_NVRAM:        return L"reserved (NVRAM)";
    default:                   return L"unknown";
  }
}

//
// -r's default file names: CIX's for the types its tool reads, then ours.
//
STATIC
VOID
DefaultReadName (
  IN  UINT32  Type,
  OUT CHAR16  *Name,
  IN  UINTN   NameSize
  )
{
  CONST CHAR16  *Fixed;

  switch (Type) {
    case FU_TYPE_BOOTLOADER1: Fixed = L"BootLoader1.bin"; break;
    case FU_TYPE_BOOTLOADER2: Fixed = L"BootLoader2.bin"; break;
    case FU_TYPE_MEM_CONFIG:  Fixed = L"MemConfig.bin";   break;
    case FU_TYPE_PM_CONFIG:   Fixed = L"CsuPm.bin";       break;
    case FU_TYPE_NVRAM:       Fixed = L"Nvram.bin";       break;
    case FU_TYPE_SE_CONFIG:   Fixed = L"SeConfig.bin";    break;
    case FU_TYPE_BOOTLOADER3: Fixed = L"BootLoader3.bin"; break;
    case FU_TYPE_SFH:         Fixed = L"SfhFw.bin";       break;
    case FU_TYPE_TZ_CONFIG:   Fixed = L"TzConfig.bin";    break;
    default:                  Fixed = NULL;               break;
  }

  if (Fixed != NULL) {
    StrCpyS (Name, NameSize / sizeof (CHAR16), Fixed);
  } else {
    UnicodeSPrint (Name, NameSize, L"Type%u.bin", Type);
  }
}

//
// FIRMWARE_RETURN_VALUE, the low byte of what the driver returns; the high
// byte is the entry type it was working on.
//
STATIC
CONST CHAR16 *
RcText (
  IN UINT8  Rc
  )
{
  switch (Rc) {
    case 0:  return L"success";
    case 1:  return L"invalid input";
    case 2:  return L"no valid firmware header";
    case 3:  return L"bad size";
    case 4:  return L"integrity check failed";
    case 5:  return L"signature check failed";
    case 6:  return L"older than the version on the flash (the driver refuses downgrades with -s)";
    case 7:  return L"the layout differs from the flash's: write the full image with -f";
    case 8:  return L"an entry is not 4 KiB aligned";
    case 9:  return L"the NOR flash driver was not found";
    case 10: return L"type not supported";
    case 11: return L"type not in the header";
    case 20: return L"flash write failed";
    case 21: return L"read-back after the write differs";
    case 22: return L"flash read failed";
    case 30: return L"out of resources";
    case 40: return L"not in this build of the driver";
    default: return L"unknown status";
  }
}

STATIC
VOID
SetColor (
  IN UINTN  Attribute
  )
{
  gST->ConOut->SetAttribute (gST->ConOut, Attribute);
}

STATIC
VOID
RestoreColor (
  VOID
  )
{
  gST->ConOut->SetAttribute (gST->ConOut, mSavedAttribute);
}

STATIC
VOID
PrintError (
  IN CONST CHAR16  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR16   Buffer[512];

  VA_START (Args, Format);
  UnicodeVSPrint (Buffer, sizeof (Buffer), Format, Args);
  VA_END (Args);
  SetColor (EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK));
  Print (L"%s", Buffer);
  RestoreColor ();
}

// --------------------------------------------------------------------------
// Files
// --------------------------------------------------------------------------

STATIC
EFI_STATUS
ReadWholeFile (
  IN  CONST CHAR16  *Name,
  OUT UINT8         **Data,
  OUT UINTN         *Size
  )
{
  EFI_STATUS         Status;
  SHELL_FILE_HANDLE  Handle;
  UINT64             FileSize;
  UINTN              ReadSize;
  UINT8              *Buffer;

  Status = ShellOpenFileByName (Name, &Handle, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    PrintError (L"Cannot open %s: %r\n", Name, Status);
    return Status;
  }

  Status = ShellGetFileSize (Handle, &FileSize);
  if (EFI_ERROR (Status) || (FileSize == 0) || (FileSize > MAX_UINT32)) {
    // the driver takes a UINT32 size
    PrintError (L"%s: size %lu is not usable\n", Name, FileSize);
    ShellCloseFile (&Handle);
    return EFI_ERROR (Status) ? Status : EFI_BAD_BUFFER_SIZE;
  }

  Buffer = AllocatePool ((UINTN)FileSize);
  if (Buffer == NULL) {
    ShellCloseFile (&Handle);
    return EFI_OUT_OF_RESOURCES;
  }

  ReadSize = (UINTN)FileSize;
  Status   = ShellReadFile (Handle, &ReadSize, Buffer);
  ShellCloseFile (&Handle);
  if (EFI_ERROR (Status) || (ReadSize != FileSize)) {
    PrintError (L"Cannot read %s: %r\n", Name, EFI_ERROR (Status) ? Status : EFI_END_OF_FILE);
    FreePool (Buffer);
    return EFI_ERROR (Status) ? Status : EFI_END_OF_FILE;
  }

  *Data = Buffer;
  *Size = ReadSize;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
WriteWholeFile (
  IN CONST CHAR16  *Name,
  IN VOID          *Data,
  IN UINTN         Size
  )
{
  EFI_STATUS         Status;
  SHELL_FILE_HANDLE  Handle;
  UINTN              Written;

  //
  // An existing file is replaced, not overwritten in place (a longer old
  // file would keep its tail).
  //
  if (!EFI_ERROR (ShellOpenFileByName (Name, &Handle, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
    Status = ShellDeleteFile (&Handle);
    if (EFI_ERROR (Status)) {
      PrintError (L"Cannot replace %s: %r\n", Name, Status);
      return Status;
    }
  }

  Status = ShellOpenFileByName (
             Name,
             &Handle,
             EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
             0
             );
  if (EFI_ERROR (Status)) {
    PrintError (L"Cannot create %s: %r\n", Name, Status);
    return Status;
  }

  Written = Size;
  Status  = ShellWriteFile (Handle, &Written, Data);
  if (!EFI_ERROR (Status) && (Written != Size)) {
    Status = EFI_VOLUME_FULL;
  }

  if (!EFI_ERROR (Status)) {
    Status = ShellFlushFile (Handle);
  }

  ShellCloseFile (&Handle);
  if (EFI_ERROR (Status)) {
    PrintError (L"Cannot write %s: %r\n", Name, Status);
  }

  return Status;
}

// --------------------------------------------------------------------------
// The flash
// --------------------------------------------------------------------------

//
// The NOR flash driver (Silicon/CIX/Sky1/Drivers/NorFlashStmmRuntimeDxe)
// puts DiskIo on a handle whose device path has a vendor node with
// gCixNorFlashDevicePathGuid.  CIX's update driver takes the first such
// handle; so does this, so both use the same device.
//
STATIC
VOID
NorOpen (
  VOID
  )
{
  EFI_STATUS                Status;
  EFI_HANDLE                *Handles;
  UINTN                     Count;
  UINTN                     Index;
  EFI_DEVICE_PATH_PROTOCOL  *Node;
  EFI_BLOCK_IO_PROTOCOL     *BlockIo;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiDiskIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return;
  }

  for (Index = 0; Index < Count && mNorDiskIo == NULL; Index++) {
    for (Node = DevicePathFromHandle (Handles[Index]);
         Node != NULL && !IsDevicePathEnd (Node);
         Node = NextDevicePathNode (Node))
    {
      if ((DevicePathType (Node) != HARDWARE_DEVICE_PATH) ||
          (DevicePathSubType (Node) != HW_VENDOR_DP) ||
          (DevicePathNodeLength (Node) < sizeof (VENDOR_DEVICE_PATH)) ||
          !CompareGuid (&((VENDOR_DEVICE_PATH *)Node)->Guid, &gCixNorFlashDevicePathGuid))
      {
        continue;
      }

      Status = gBS->HandleProtocol (Handles[Index], &gEfiDiskIoProtocolGuid, (VOID **)&mNorDiskIo);
      if (EFI_ERROR (Status)) {
        mNorDiskIo = NULL;
        break;
      }

      //
      // The media id and size from the driver's block I/O (which it puts
      // under its own GUID); without it, the media id is the device path's
      // index byte, as CIX's update driver takes it.
      //
      if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gCixFlashBlockIoProtocolGuid, (VOID **)&BlockIo)) &&
          (BlockIo->Media != NULL) && (BlockIo->Media->BlockSize != 0))
      {
        mNorMediaId   = BlockIo->Media->MediaId;
        mOnboard.Size = MultU64x32 (BlockIo->Media->LastBlock + 1, BlockIo->Media->BlockSize);
      } else if (DevicePathNodeLength (Node) > sizeof (VENDOR_DEVICE_PATH)) {
        mNorMediaId = *((UINT8 *)Node + sizeof (VENDOR_DEVICE_PATH));
      }

      break;
    }
  }

  FreePool (Handles);
}

STATIC
EFI_STATUS
FlashRead (
  IN  UINT32  Offset,
  IN  UINTN   Size,
  OUT VOID    *Buffer
  )
{
  UINT16  Rc;

  if (mNorDiskIo != NULL) {
    return mNorDiskIo->ReadDisk (mNorDiskIo, mNorMediaId, Offset, Size, Buffer);
  }

  //
  // CIX's driver reads only in its debug builds (FirmwareReadNull otherwise)
  //
  if ((mFwUpdate != NULL) && (mFwUpdate->FirmwareRead != NULL)) {
    Rc = mFwUpdate->FirmwareRead (Offset, Size, Buffer);
    if (Rc == 0) {
      return EFI_SUCCESS;
    }

    return (Rc == 40) ? EFI_UNSUPPORTED : EFI_DEVICE_ERROR;
  }

  return EFI_NOT_FOUND;
}

STATIC
BOOLEAN
FlashReadable (
  VOID
  )
{
  return mOnboard.Present;
}

STATIC
VOID
ReadOnboard (
  VOID
  )
{
  STATIC UINT8      Block[FW_BLOCK_SIZE];
  STATIC CONST UINT32  Offsets[] = { FW_HEADER_OFFSET, FW_HEADER_OFFSET_ALT };
  UINTN             Index;
  FU_HEADER         *Header;

  for (Index = 0; Index < ARRAY_SIZE (Offsets); Index++) {
    if (EFI_ERROR (FlashRead (Offsets[Index], sizeof (Block), Block))) {
      return;
    }

    mOnboard.Present = TRUE;
    Header           = (FU_HEADER *)Block;
    if ((Header->Signature == FW_HEADER_SIGNATURE) &&
        (Header->EntryCount >= 1) && (Header->EntryCount <= FW_MAX_ENTRIES))
    {
      mOnboard.HeaderOffset = Offsets[Index];
      mOnboard.EntryCount   = Header->EntryCount;
      CopyMem (mOnboard.Entry, Header + 1, Header->EntryCount * sizeof (FU_ENTRY));
      return;
    }
  }
}

STATIC
FU_ENTRY *
OnboardEntry (
  IN UINT32  Type
  )
{
  UINT32  Index;

  for (Index = 0; Index < mOnboard.EntryCount; Index++) {
    if (mOnboard.Entry[Index].Type == Type) {
      return &mOnboard.Entry[Index];
    }
  }

  return NULL;
}

// --------------------------------------------------------------------------
// Images
// --------------------------------------------------------------------------

STATIC
EFI_STATUS
ParseImage (
  IN  UINT8     *Data,
  IN  UINTN     Size,
  OUT FU_IMAGE  *Image
  )
{
  FU_HEADER  Header;
  UINT32     HeaderSize;
  UINT64     Offset;
  UINT64     End;
  UINT32     Index;
  FU_ENTRY   *Entry;

  ZeroMem (Image, sizeof (*Image));
  Image->Data = Data;
  Image->Size = Size;

  //
  // As CixFirmwareUpdateInitialize decides: a header at 0 is an OTA
  // package (and must say so), else the header is at 0x100000.  The
  // driver has no case for a header at 0 without the OTA flag nor for an
  // image without either; it goes on with an unset pointer.
  //
  if ((Size >= sizeof (FU_HEADER)) && (ReadUnaligned32 ((UINT32 *)Data) == FW_HEADER_SIGNATURE)) {
    CopyMem (&Header, Data, sizeof (Header));
    if ((Header.ControlFlag & FW_CONTROL_OTA) == 0) {
      PrintError (L"The image has a firmware header at offset 0 without the OTA flag (bit 31 of\n"
                  L"ControlFlag 0x%08x): CIX's driver cannot use it.\n", Header.ControlFlag);
      return EFI_UNSUPPORTED;
    }

    Image->IsOta        = TRUE;
    Image->HeaderOffset = 0;
  } else if ((Size >= FW_HEADER_OFFSET + sizeof (FU_HEADER)) &&
             (ReadUnaligned32 ((UINT32 *)(Data + FW_HEADER_OFFSET)) == FW_HEADER_SIGNATURE))
  {
    CopyMem (&Header, Data + FW_HEADER_OFFSET, sizeof (Header));
    Image->HeaderOffset = FW_HEADER_OFFSET;
  } else {
    PrintError (L"Not a Sky1 flash image: no firmware header (0x55AA55AA) at 0x100000, nor an\n"
                L"OTA package header at 0.\n");
    return EFI_INVALID_PARAMETER;
  }

  if ((Header.EntryCount == 0) || (Header.EntryCount > FW_MAX_ENTRIES)) {
    // CIX_FWUP_PRIVATE_DATA has room for ten; more would overrun it
    PrintError (L"The firmware header lists %u entries; CIX's driver takes 1 to %u.\n",
      Header.EntryCount, FW_MAX_ENTRIES);
    return EFI_INVALID_PARAMETER;
  }

  HeaderSize = (UINT32)sizeof (FU_HEADER) + Header.EntryCount * (UINT32)sizeof (FU_ENTRY);
  if ((UINT64)Image->HeaderOffset + HeaderSize > Size) {
    PrintError (L"The image ends inside its firmware header.\n");
    return EFI_INVALID_PARAMETER;
  }

  Image->EntryCount = Header.EntryCount;
  CopyMem (Image->Entry, Data + Image->HeaderOffset + sizeof (FU_HEADER), Header.EntryCount * sizeof (FU_ENTRY));

  Offset = HeaderSize;
  for (Index = 0; Index < Image->EntryCount; Index++) {
    Entry = &Image->Entry[Index];
    if (Image->IsOta) {
      // the entries follow the header back to back
      Image->DataOffset[Index] = (UINT32)Offset;
      End                      = Offset + Entry->Length;
      Offset                   = End;
    } else {
      if ((Entry->Base % FW_BLOCK_SIZE) != 0) {
        PrintError (L"Entry type %u at 0x%x is not 4 KiB aligned (CIX's driver refuses it).\n",
          Entry->Type, Entry->Base);
        return EFI_INVALID_PARAMETER;
      }

      Image->DataOffset[Index] = Entry->Base;
      End                      = (UINT64)Entry->Base + Entry->Length;
    }

    if (End > Size) {
      PrintError (L"Entry type %u (0x%x bytes) ends at 0x%lx, past the end of the file (0x%lx).\n",
        Entry->Type, Entry->Length, End, (UINT64)Size);
      return EFI_INVALID_PARAMETER;
    }
  }

  return EFI_SUCCESS;
}

STATIC
INTN
ImageEntryIndex (
  IN FU_IMAGE  *Image,
  IN UINT32    Type
  )
{
  UINT32  Index;

  for (Index = 0; Index < Image->EntryCount; Index++) {
    if (Image->Entry[Index].Type == Type) {
      return (INTN)Index;
    }
  }

  return -1;
}

typedef enum {
  CheckUnknown,
  CheckOk,
  CheckBad
} ENTRY_CHECK;

//
// Does an entry start the way its type does?
//
STATIC
ENTRY_CHECK
CheckEntry (
  IN UINT32       Type,
  IN CONST UINT8  *Data,
  IN UINTN        Size
  )
{
  switch (Type) {
    case FU_TYPE_BOOTLOADER1:
      return ((Size >= BL1_KEY2_OFFSET + BL1_KEY_SIZE) && (CompareMem (Data, BL1_MAGIC, 8) == 0)) ? CheckOk : CheckBad;
    case FU_TYPE_BOOTLOADER2:
    case FU_TYPE_BOOTLOADER3:
      return ((Size >= 16) && (ReadUnaligned32 ((CONST UINT32 *)Data) == FIP_TOC_MAGIC)) ? CheckOk : CheckBad;
    case FU_TYPE_MEM_CONFIG:
      return ((Size >= MEMCFG_MAGIC_OFF + 4) && (CompareMem (Data + MEMCFG_MAGIC_OFF, "CDCB", 4) == 0)) ? CheckOk : CheckBad;
    case FU_TYPE_PM_CONFIG:
      return ((Size >= PMCFG_MAGIC_OFF + 4) && (CompareMem (Data + PMCFG_MAGIC_OFF, "PMCF", 4) == 0)) ? CheckOk : CheckBad;
    default:
      return CheckUnknown;
  }
}

STATIC
CONST CHAR16 *
CheckText (
  IN ENTRY_CHECK  Check
  )
{
  return (Check == CheckOk) ? L"ok" : (Check == CheckBad) ? L"BAD" : L"-";
}

//
// List an image's entries; FALSE when one does not start the way its type does.
//
STATIC
BOOLEAN
ShowImage (
  IN CONST CHAR16  *Name,
  IN FU_IMAGE      *Image
  )
{
  UINT32       Index;
  FU_ENTRY     *Entry;
  ENTRY_CHECK  Check;
  BOOLEAN      Good;

  Print (
    L"Image %s: 0x%lx bytes, %s, %u entries\n",
    Name,
    (UINT64)Image->Size,
    Image->IsOta ? L"OTA package" : L"full flash image",
    Image->EntryCount
    );
  Print (L"  type  flash at   length     start  name\n");
  Good = TRUE;
  for (Index = 0; Index < Image->EntryCount; Index++) {
    Entry = &Image->Entry[Index];
    Check = CheckEntry (Entry->Type, Image->Data + Image->DataOffset[Index], Entry->Length);
    Good  = Good && (Check != CheckBad);
    Print (L"  %4u  0x%06x   0x%06x   %-5s  %s\n", Entry->Type, Entry->Base, Entry->Length, CheckText (Check), TypeName (Entry->Type));
  }

  return Good;
}

// --------------------------------------------------------------------------
// Signing chain
// --------------------------------------------------------------------------

STATIC
VOID
KeyId (
  IN  CONST UINT8  *Key,
  OUT CHAR8        Id[9]
  )
{
  STATIC CONST CHAR8  Hex[] = "0123456789abcdef";
  UINT8               Digest[32];
  UINTN               Index;

  // lower case, as docs/open-firmware.md writes them (PrintLib's %x is upper case)
  FuSha256 (Key, 384, Digest);
  for (Index = 0; Index < 4; Index++) {
    Id[2 * Index]     = Hex[Digest[Index] >> 4];
    Id[2 * Index + 1] = Hex[Digest[Index] & 0xF];
  }

  Id[8] = 0;
}

//
// The chains of docs/open-firmware.md ("Which boards")
//
STATIC
CONST CHAR8 *
ChainName (
  IN CONST CHAR8  *Id1,
  IN CONST CHAR8  *Id2
  )
{
  if ((AsciiStrCmp (Id1, "c6d0e93f") == 0) && (AsciiStrCmp (Id2, "5672dfd9") == 0)) {
    return "chain A";
  }

  if ((AsciiStrCmp (Id1, "fb3f60e4") == 0) && (AsciiStrCmp (Id2, "fb3f60e4") == 0)) {
    return "chain B";
  }

  return "unknown chain";
}

STATIC
VOID
Bl1Keys (
  IN  CONST UINT8  *Bl1,
  OUT CHAR8        Id1[9],
  OUT CHAR8        Id2[9]
  )
{
  KeyId (Bl1 + BL1_KEY1_OFFSET, Id1);
  KeyId (Bl1 + BL1_KEY2_OFFSET, Id2);
}

//
// Read the onboard bootloader1's key area; FALSE if there is none to read.
//
STATIC
BOOLEAN
ReadOnboardBl1 (
  OUT UINT8  Bl1[BL1_KEY2_OFFSET + BL1_KEY_SIZE]
  )
{
  FU_ENTRY  *Entry;

  Entry = OnboardEntry (FU_TYPE_BOOTLOADER1);
  if ((Entry == NULL) || (Entry->Length < BL1_KEY2_OFFSET + BL1_KEY_SIZE)) {
    return FALSE;
  }

  if (EFI_ERROR (FlashRead (Entry->Base, BL1_KEY2_OFFSET + BL1_KEY_SIZE, Bl1))) {
    return FALSE;
  }

  return CheckEntry (FU_TYPE_BOOTLOADER1, Bl1, BL1_KEY2_OFFSET + BL1_KEY_SIZE) == CheckOk;
}

//
// The boot ROM checks bootloader1's keys.  An image whose keys differ from
// the ones the board boots with now is refused (unless -force): a chip
// that only takes the other keys stays silent (the MS-R1 with a chain-A
// bootloader1) and only an SPI programmer brings it back.
//
STATIC
EFI_STATUS
CheckChain (
  IN FU_IMAGE  *Image
  )
{
  STATIC UINT8  Onboard[BL1_KEY2_OFFSET + BL1_KEY_SIZE];
  INTN          Index;
  CONST UINT8   *New;
  CHAR8         New1[9], New2[9], Old1[9], Old2[9];

  Index = ImageEntryIndex (Image, FU_TYPE_BOOTLOADER1);
  if (Index < 0) {
    return EFI_SUCCESS;                 // bootloader1 is not written
  }

  New = Image->Data + Image->DataOffset[Index];
  if (CheckEntry (FU_TYPE_BOOTLOADER1, New, Image->Entry[Index].Length) != CheckOk) {
    return EFI_SUCCESS;                 // reported by ShowImage
  }

  Bl1Keys (New, New1, New2);
  if (!ReadOnboardBl1 (Onboard)) {
    Print (L"Signing chain: image %a/%a (%a); the flash has no bootloader1 to compare with.\n",
      New1, New2, ChainName (New1, New2));
    return EFI_SUCCESS;
  }

  Bl1Keys (Onboard, Old1, Old2);
  if (CompareMem (New + BL1_KEY1_OFFSET, Onboard + BL1_KEY1_OFFSET, BL1_KEY_SIZE) == 0 &&
      CompareMem (New + BL1_KEY2_OFFSET, Onboard + BL1_KEY2_OFFSET, BL1_KEY_SIZE) == 0)
  {
    Print (L"Signing chain: %a/%a (%a), the same as the flash's.\n", New1, New2, ChainName (New1, New2));
    return EFI_SUCCESS;
  }

  PrintError (
    L"Signing chain: the image's bootloader1 keys are %a/%a (%a), the flash's\n"
    L"%a/%a (%a). Whether this chip's boot ROM takes other keys than the ones it\n"
    L"boots with now depends on its eFuses; a board that does not stays silent until\n"
    L"its flash is rewritten with an SPI programmer.\n",
    New1,
    New2,
    ChainName (New1, New2),
    Old1,
    Old2,
    ChainName (Old1, Old2)
    );
  if (!mForce) {
    PrintError (L"Refused. -force writes it anyway.\n");
    return EFI_SECURITY_VIOLATION;
  }

  Print (L"-force: writing it anyway.\n");
  return EFI_SUCCESS;
}

// --------------------------------------------------------------------------
// Versions
// --------------------------------------------------------------------------

STATIC
VOID
CopyVersion (
  IN  CONST UINT8  *Src,
  IN  UINTN        Max,
  OUT CHAR8        Out[UEFI_VERSION_LEN + 1]
  )
{
  UINTN  Index;

  for (Index = 0; Index < Max && Index < UEFI_VERSION_LEN && Src[Index] != 0; Index++) {
    Out[Index] = (Src[Index] >= 0x20 && Src[Index] < 0x7F) ? (CHAR8)Src[Index] : '?';
  }

  Out[Index] = 0;
}

//
// FwVersionDxe's FW_VER_HEADER: "$UEFI_FIRMWARE$", NUL, a version byte, the
// version string.  In an image it sits in bootloader3 (uncompressed).
//
STATIC
BOOLEAN
FindUefiVersion (
  IN  CONST UINT8  *Data,
  IN  UINTN        Size,
  OUT CHAR8        Out[UEFI_VERSION_LEN + 1]
  )
{
  STATIC CONST CHAR8  Sig[] = UEFI_VERSION_SIG;    // with its NUL: 16 bytes
  UINTN               Index;

  if (Size < sizeof (Sig) + 1) {
    return FALSE;
  }

  for (Index = 0; Index + sizeof (Sig) + 1 < Size; Index++) {
    if ((Data[Index] == '$') && (CompareMem (Data + Index, Sig, sizeof (Sig)) == 0)) {
      CopyVersion (Data + Index + sizeof (Sig) + 1, Size - Index - sizeof (Sig) - 1, Out);
      return Out[0] != 0;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
RunningUefiVersion (
  OUT CHAR8  Out[UEFI_VERSION_LEN + 1]
  )
{
  CIX_FW_VERSION_PROTOCOL  *FwVersion;

  if (EFI_ERROR (gBS->LocateProtocol (&gCixFwVersionProtocolGuid, NULL, (VOID **)&FwVersion)) ||
      (AsciiStrnCmp (FwVersion->FwHeader.Signature, UEFI_VERSION_SIG, sizeof (FwVersion->FwHeader.Signature)) != 0))
  {
    return FALSE;
  }

  CopyVersion ((CONST UINT8 *)FwVersion->FwHeader.FwVersion, sizeof (FwVersion->FwHeader.FwVersion), Out);
  return Out[0] != 0;
}

STATIC
VOID
ShowVersions (
  IN FU_IMAGE  *Image
  )
{
  CHAR8  Version[UEFI_VERSION_LEN + 1];

  if (RunningUefiVersion (Version)) {
    Print (L"Running UEFI: %a\n", Version);
  } else {
    Print (L"Running UEFI: N/A\n");
  }

  if (FindUefiVersion (Image->Data, Image->Size, Version)) {
    Print (L"Image UEFI:   %a\n", Version);
  } else {
    Print (L"Image UEFI:   N/A\n");
  }
}

// --------------------------------------------------------------------------
// Progress
// --------------------------------------------------------------------------

//
// The driver calls this from SplitAndWriteFirmware with the percentage
// (2026Q3 driver).  CIX's v1.04 took the argument for a pointer to a
// FIRMWARE_PROGRAM_STATUS; anything above 100 is not a percentage.
//
STATIC
EFI_STATUS
EFIAPI
ProgressCallback (
  IN UINTN  Completion
  )
{
  if (Completion <= 100) {
    mPercent = Completion;
  }

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
ProgressTick (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (++mSeconds == 60) {
    mSeconds = 0;
    mMinutes++;
  }

  SetColor (mMinutes < 2 ? EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK));
  if (mShowPercent) {
    Print (L"\r[%02u.%02u] [%3u%%] Processing...", mMinutes, mSeconds, mPercent);
  } else {
    Print (L"\r[%02u.%02u] Processing...", mMinutes, mSeconds);
  }

  RestoreColor ();
}

STATIC
EFI_EVENT
ProgressStart (
  IN BOOLEAN  ShowPercent
  )
{
  EFI_EVENT  Event;

  mSeconds     = 0;
  mMinutes     = 0;
  mPercent     = 0;
  mShowPercent = ShowPercent;
  if (EFI_ERROR (gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ProgressTick, NULL, &Event))) {
    return NULL;
  }

  gBS->SetTimer (Event, TimerPeriodic, EFI_TIMER_PERIOD_SECONDS (1));
  return Event;
}

STATIC
VOID
ProgressStop (
  IN EFI_EVENT  Event
  )
{
  if (Event != NULL) {
    gBS->SetTimer (Event, TimerCancel, 0);
    gBS->CloseEvent (Event);
  }

  RestoreColor ();
  Print (L"\n");
}

STATIC
EFI_STATUS
ReportRc (
  IN CONST CHAR16  *What,
  IN UINT16        Rc
  )
{
  UINT8  Code;

  Code = (UINT8)(Rc & 0xFF);
  if (Code == 0) {
    return EFI_SUCCESS;
  }

  PrintError (L"%s failed: status 0x%04x, type %u: %s.\n", What, Rc, Rc >> 8, RcText (Code));
  switch (Code) {
    case 9:  return EFI_NOT_FOUND;
    case 10:
    case 11: return EFI_UNSUPPORTED;
    case 20:
    case 21:
    case 22: return EFI_DEVICE_ERROR;
    case 30: return EFI_OUT_OF_RESOURCES;
    case 40: return EFI_UNSUPPORTED;
    default: return EFI_ABORTED;
  }
}

//
// Compare the flash with what was meant to be written.
//
STATIC
EFI_STATUS
VerifyFlash (
  IN UINT32       Offset,
  IN CONST UINT8  *Data,
  IN UINTN        Size
  )
{
  STATIC UINT8  Chunk[SIZE_64KB];
  UINTN         Done;
  UINTN         Part;
  UINTN         Index;
  EFI_STATUS    Status;

  for (Done = 0; Done < Size; Done += Part) {
    Part   = MIN (Size - Done, sizeof (Chunk));
    Status = FlashRead ((UINT32)(Offset + Done), Part, Chunk);
    if (EFI_ERROR (Status)) {
      PrintError (L"Cannot read the flash back at 0x%x: %r\n", (UINT32)(Offset + Done), Status);
      return Status;
    }

    if (CompareMem (Chunk, Data + Done, Part) != 0) {
      for (Index = 0; Index < Part && Chunk[Index] == Data[Done + Index]; Index++) {
      }

      PrintError (L"The flash differs from the image at 0x%x.\n", (UINT32)(Offset + Done + Index));
      return EFI_VOLUME_CORRUPTED;
    }
  }

  return EFI_SUCCESS;
}

STATIC
VOID
PrintPartlyWritten (
  VOID
  )
{
  PrintError (
    L"The flash may now hold a partly written image. Do not reset or power off:\n"
    L"run the update again, or write back a backup (FlashUpdate -f backup.bin).\n"
    );
}

// --------------------------------------------------------------------------
// Commands
// --------------------------------------------------------------------------

STATIC
EFI_STATUS
RequireUpdateProtocol (
  VOID
  )
{
  if (mFwUpdate == NULL) {
    PrintError (L"Firmware update protocol is not installed (FwUpdateProtocolDxe).\n");
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}

//
// -f: a full flash image, or an OTA package
//
STATIC
EFI_STATUS
CmdFull (
  IN CONST CHAR16  *File,
  IN BOOLEAN       NoReset
  )
{
  EFI_STATUS  Status;
  UINT8       *Data;
  UINTN       Size;
  FU_IMAGE    Image;
  UINT32      Index;
  FU_ENTRY    *Entry;
  FU_ENTRY    *Onboard;
  EFI_EVENT   Event;
  UINT16      Rc;

  Status = RequireUpdateProtocol ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ReadWholeFile (File, &Data, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ParseImage (Data, Size, &Image);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  if (!ShowImage (File, &Image)) {
    PrintError (L"An entry does not start the way its type does (BAD above): not an image for this board, or damaged.\n");
    if (!mForce) {
      Status = EFI_VOLUME_CORRUPTED;
      goto Done;
    }
  }

  if (!Image.IsOta) {
    if ((mOnboard.Size != 0) && (Size > mOnboard.Size)) {
      PrintError (L"The image (0x%lx bytes) is larger than the flash (0x%lx).\n", (UINT64)Size, mOnboard.Size);
      Status = EFI_BAD_BUFFER_SIZE;
      goto Done;
    }

    if ((mOnboard.HeaderOffset != 0) && (mOnboard.HeaderOffset != FW_HEADER_OFFSET)) {
      Print (L"The flash's firmware header is at 0x%x; the image puts it at 0x%x.\n", mOnboard.HeaderOffset, FW_HEADER_OFFSET);
    }
  } else {
    //
    // CIX's driver writes an OTA package entry by entry and gives up at the
    // first one the flash does not have at the same address: what it wrote
    // before stays.  Find that out before writing anything.
    //
    if (mOnboard.HeaderOffset == 0) {
      PrintError (L"The flash has no firmware header to place an OTA package by: write a full image.\n");
      Status = EFI_NOT_FOUND;
      goto Done;
    }

    for (Index = 0; Index < Image.EntryCount; Index++) {
      Entry   = &Image.Entry[Index];
      Onboard = OnboardEntry (Entry->Type);
      if ((Onboard == NULL) || (Onboard->Base != Entry->Base)) {
        PrintError (
          L"Entry type %u is %s on the flash: the layouts differ, write the full image.\n",
          Entry->Type,
          (Onboard == NULL) ? L"not" : L"elsewhere"
          );
        Status = EFI_INCOMPATIBLE_VERSION;
        goto Done;
      }
    }
  }

  Status = CheckChain (&Image);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  ShowVersions (&Image);

  Print (L"Writing...\n");
  Event = ProgressStart (TRUE);
  Rc    = mFwUpdate->FirmwarePackageProgram (Data, (UINT32)Size, ProgressCallback);
  ProgressStop (Event);
  Status = ReportRc (L"Flash update", Rc);
  if (EFI_ERROR (Status)) {
    if (((Rc & 0xFF) == 20) || ((Rc & 0xFF) == 21)) {
      PrintPartlyWritten ();
    }

    goto Done;
  }

  if (mNorDiskIo != NULL) {
    if (Image.IsOta) {
      for (Index = 0; Index < Image.EntryCount && !EFI_ERROR (Status); Index++) {
        Status = VerifyFlash (Image.Entry[Index].Base, Data + Image.DataOffset[Index], Image.Entry[Index].Length);
      }
    } else {
      Status = VerifyFlash (0, Data, Size);
    }

    if (EFI_ERROR (Status)) {
      PrintPartlyWritten ();
      goto Done;
    }

    Print (L"Read back: the flash holds the image.\n");
  }

  SetColor (EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK));
  Print (L"Flash update success.\n");
  RestoreColor ();

  if (NoReset) {
    Print (L"The new firmware runs from the next reset.\n");
  } else {
    Print (L"System will be reset...\n");
    gBS->Stall (500 * 1000);
    //
    // As CIX's tool: platform specific, which CIX's reset library turns
    // into a reset through the EC (a power cycle) and, without one, PSCI.
    //
    gRT->ResetSystem (EfiResetPlatformSpecific, EFI_SUCCESS, 0, NULL);
  }

Done:
  FreePool (Data);
  return Status;
}

//
// -s: one entry of an image
//
STATIC
EFI_STATUS
CmdSingle (
  IN CONST CHAR16  *File,
  IN UINT32        Type
  )
{
  EFI_STATUS   Status;
  UINT8        *Data;
  UINTN        Size;
  FU_IMAGE     Image;
  INTN         Index;
  FU_ENTRY     *Entry;
  FU_ENTRY     *Onboard;
  EFI_EVENT    Event;
  UINT16       Rc;
  FU_IMAGE     One;

  //
  // CixFirmwareSingleProgram takes 1, 2, 3, 4, 7 and 100, but its version
  // check (IfNeedToUpdate) has no case for 100 and refuses it every time.
  //
  if ((Type != FU_TYPE_BOOTLOADER1) && (Type != FU_TYPE_BOOTLOADER2) && (Type != FU_TYPE_MEM_CONFIG) &&
      (Type != FU_TYPE_PM_CONFIG) && (Type != FU_TYPE_BOOTLOADER3))
  {
    PrintError (L"-s writes types 1, 2, 3, 4 and 7; CIX's driver refuses type %u.\n", Type);
    return EFI_UNSUPPORTED;
  }

  Status = RequireUpdateProtocol ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ReadWholeFile (File, &Data, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ParseImage (Data, Size, &Image);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Index = ImageEntryIndex (&Image, Type);
  if (Index < 0) {
    ShowImage (File, &Image);
    PrintError (L"The image has no entry of type %u.\n", Type);
    Status = EFI_NOT_FOUND;
    goto Done;
  }

  Entry = &Image.Entry[Index];
  Print (L"Image %s: type %u (%s), 0x%x bytes for 0x%x\n", File, Type, TypeName (Type), Entry->Length, Entry->Base);
  if (CheckEntry (Type, Data + Image.DataOffset[Index], Entry->Length) == CheckBad) {
    PrintError (L"The entry does not start the way a %s does.\n", TypeName (Type));
    if (!mForce) {
      Status = EFI_VOLUME_CORRUPTED;
      goto Done;
    }
  }

  Onboard = OnboardEntry (Type);
  if ((mOnboard.HeaderOffset != 0) && ((Onboard == NULL) || (Onboard->Base != Entry->Base))) {
    PrintError (L"The flash has this entry %s: the layouts differ, write the full image with -f.\n",
      (Onboard == NULL) ? L"nowhere" : L"elsewhere");
    Status = EFI_INCOMPATIBLE_VERSION;
    goto Done;
  }

  //
  // only this entry is written: check the chain on it alone
  //
  One            = Image;
  One.EntryCount = 1;
  One.Entry[0]   = *Entry;
  One.DataOffset[0] = Image.DataOffset[Index];
  Status         = CheckChain (&One);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Print (L"Writing...\n");
  Event = ProgressStart (FALSE);
  Rc    = mFwUpdate->FirmwareSingleProgram ((UINT8)Type, Data, (UINT32)Size, ProgressCallback);
  ProgressStop (Event);
  Status = ReportRc (L"Single firmware update", Rc);
  if (EFI_ERROR (Status)) {
    if (((Rc & 0xFF) == 20) || ((Rc & 0xFF) == 21)) {
      PrintPartlyWritten ();
    }

    goto Done;
  }

  if (mNorDiskIo != NULL) {
    Status = VerifyFlash (Entry->Base, Data + Image.DataOffset[Index], Entry->Length);
    if (EFI_ERROR (Status)) {
      PrintPartlyWritten ();
      goto Done;
    }

    Print (L"Read back: the flash holds the entry.\n");
  }

  SetColor (EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK));
  Print (L"Single firmware type %u update success.\n", Type);
  RestoreColor ();
  Print (L"It runs from the next reset.\n");

Done:
  FreePool (Data);
  return Status;
}

//
// -mem, -pm: a configuration entry, written as one 4 KiB sector
//
STATIC
EFI_STATUS
CmdRaw (
  IN CONST CHAR16  *File,
  IN UINT32        Type
  )
{
  EFI_STATUS  Status;
  UINT8       *Data;
  UINTN       Size;
  UINT8       *Sector;
  FU_ENTRY    *Onboard;
  EFI_EVENT   Event;
  UINT16      Rc;

  Status = RequireUpdateProtocol ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // CixFirmwareRawEntryUpdate looks the address up in the flash's header
  // and, when the type is not there, writes 4 KiB to an address it never
  // set.  Only write what can be placed.
  //
  Onboard = OnboardEntry (Type);
  if (Onboard == NULL) {
    PrintError (
      L"%s: the flash %s; CIX's driver would write it to an undefined address.\n",
      TypeName (Type),
      FlashReadable () ? ((mOnboard.HeaderOffset != 0) ? L"has no such entry" : L"has no firmware header")
                       : L"cannot be read to find the entry"
      );
    return EFI_NOT_FOUND;
  }

  Status = ReadWholeFile (File, &Data, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Print (L"%s %s: 0x%x bytes for 0x%x (0x%x bytes in the flash's header)\n",
    TypeName (Type), File, (UINT32)Size, Onboard->Base, Onboard->Length);

  if (Size > FW_RAW_ENTRY_SIZE) {
    PrintError (L"The file is larger than the 4 KiB CIX's driver writes.\n");
    Status = EFI_BAD_BUFFER_SIZE;
    goto Done;
  }

  //
  // The header keeps its length: a shorter file is padded the way the
  // packer fills (zeros); a file longer than the header's length is cut
  // where the readers stop.
  //
  if ((Size < FW_RAW_ENTRY_SIZE) && (Size > Onboard->Length)) {
    PrintError (L"The file is longer than the entry in the flash's header; what follows 0x%x would not be read.\n",
      Onboard->Length);
    Status = EFI_BAD_BUFFER_SIZE;
    goto Done;
  }

  if (CheckEntry (Type, Data, Size) == CheckBad) {
    PrintError (L"The file does not start the way a %s does.\n", TypeName (Type));
    if (!mForce) {
      Status = EFI_VOLUME_CORRUPTED;
      goto Done;
    }
  }

  Sector = AllocateZeroPool (FW_RAW_ENTRY_SIZE);
  if (Sector == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  CopyMem (Sector, Data, Size);

  Print (L"Writing...\n");
  Event = ProgressStart (FALSE);
  Rc    = mFwUpdate->FirmwareRawEntryUpdate ((UINT8)Type, Sector, FW_RAW_ENTRY_SIZE, ENTRY_WRITE, ProgressCallback);
  ProgressStop (Event);
  Status = ReportRc (L"Raw entry update", Rc);
  if (!EFI_ERROR (Status) && (mNorDiskIo != NULL)) {
    Status = VerifyFlash (Onboard->Base, Sector, FW_RAW_ENTRY_SIZE);
    if (!EFI_ERROR (Status)) {
      Print (L"Read back: the flash holds the file.\n");
    }
  }

  if (!EFI_ERROR (Status)) {
    SetColor (EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK));
    Print (L"Raw entry type %u update success.\n", Type);
    RestoreColor ();
    Print (L"It is used from the next reset.\n");
  }

  FreePool (Sector);

Done:
  FreePool (Data);
  return Status;
}

//
// -r: one entry of the flash to a file
//
STATIC
EFI_STATUS
CmdRead (
  IN UINT32        Type,
  IN CONST CHAR16  *File OPTIONAL
  )
{
  EFI_STATUS  Status;
  FU_ENTRY    *Entry;
  UINT8       *Buffer;
  CHAR16      Name[32];

  if (!FlashReadable ()) {
    PrintError (L"The flash cannot be read (no NOR flash driver, and no read in the update driver).\n");
    return EFI_NOT_FOUND;
  }

  Entry = OnboardEntry (Type);
  if (Entry == NULL) {
    PrintError (L"Read Firmware Type:%u: the flash %s.\n", Type,
      (mOnboard.HeaderOffset != 0) ? L"has no entry of this type (-i lists them)" : L"has no firmware header");
    return EFI_NOT_FOUND;
  }

  if (File == NULL) {
    DefaultReadName (Type, Name, sizeof (Name));
    File = Name;
  }

  Buffer = AllocatePool (MAX (Entry->Length, 1));
  if (Buffer == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = FlashRead (Entry->Base, Entry->Length, Buffer);
  if (EFI_ERROR (Status)) {
    PrintError (L"Read Firmware Type:%u Fail Status:%r\n", Type, Status);
  } else {
    Status = WriteWholeFile (File, Buffer, Entry->Length);
    if (!EFI_ERROR (Status)) {
      Print (L"Read Firmware Type:%u (%s, 0x%x bytes at 0x%x) to file %s Status:%r\n",
        Type, TypeName (Type), Entry->Length, Entry->Base, File, Status);
    }
  }

  FreePool (Buffer);
  return Status;
}

//
// -dump: the whole flash to a file
//
STATIC
EFI_STATUS
CmdBackup (
  IN CONST CHAR16  *File
  )
{
  EFI_STATUS  Status;
  UINT8       *Buffer;
  UINT64      Done;
  UINTN       Part;

  if ((mNorDiskIo == NULL) || (mOnboard.Size == 0) || (mOnboard.Size > MAX_UINT32)) {
    PrintError (L"The NOR flash driver was not found, or gave no size.\n");
    return EFI_NOT_FOUND;
  }

  Buffer = AllocatePool ((UINTN)mOnboard.Size);
  if (Buffer == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  for (Done = 0; Done < mOnboard.Size; Done += Part) {
    Part   = (UINTN)MIN (mOnboard.Size - Done, SIZE_1MB);
    Status = FlashRead ((UINT32)Done, Part, Buffer + Done);
    if (EFI_ERROR (Status)) {
      Print (L"\n");
      PrintError (L"Cannot read the flash at 0x%lx: %r\n", Done, Status);
      goto Done;
    }

    Print (L"\rReading the flash: 0x%06lx of 0x%06lx", Done + Part, mOnboard.Size);
  }

  Print (L"\n");
  Status = WriteWholeFile (File, Buffer, (UINTN)mOnboard.Size);
  if (!EFI_ERROR (Status)) {
    Print (L"Saved the whole flash (0x%lx bytes) to %s.\n", mOnboard.Size, File);
  }

Done:
  FreePool (Buffer);
  return Status;
}

//
// -i: what is on the flash
//
STATIC
EFI_STATUS
CmdInfo (
  VOID
  )
{
  STATIC UINT8  Block[FW_BLOCK_SIZE];
  UINT32        Index;
  FU_ENTRY      *Entry;
  UINTN         Part;
  ENTRY_CHECK   Check;
  CHAR8         Id1[9], Id2[9];
  CHAR8         Version[UEFI_VERSION_LEN + 1];
  UINT8         *Bl3;

  Print (L"Update driver: %a", (mFwUpdate != NULL) ? "CIX_FW_UPDATE_PROTOCOL" : "not installed");
  if (mFwUpdate != NULL) {
    Print (L", version %u", mFwUpdate->Version);
  }

  Print (L"\n");
  if (RunningUefiVersion (Version)) {
    Print (L"Running UEFI: %a\n", Version);
  }

  if (mNorDiskIo != NULL) {
    Print (L"NOR flash: media %u, 0x%lx bytes\n", mNorMediaId, mOnboard.Size);
  } else {
    Print (L"NOR flash: driver not found%s\n", FlashReadable () ? L" (reading through the update driver)" : L"");
  }

  if (!FlashReadable ()) {
    return EFI_NOT_FOUND;
  }

  if (mOnboard.HeaderOffset == 0) {
    PrintError (L"The flash has no firmware header at 0x100000 or 0x200000.\n");
    return EFI_NOT_FOUND;
  }

  Print (L"Firmware header at 0x%x, %u entries\n", mOnboard.HeaderOffset, mOnboard.EntryCount);
  Print (L"  type  flash at   length     start  name\n");
  for (Index = 0; Index < mOnboard.EntryCount; Index++) {
    Entry = &mOnboard.Entry[Index];
    Part  = MIN (Entry->Length, sizeof (Block));
    Check = EFI_ERROR (FlashRead (Entry->Base, Part, Block)) ? CheckBad : CheckEntry (Entry->Type, Block, Part);
    Print (L"  %4u  0x%06x   0x%06x   %-5s  %s", Entry->Type, Entry->Base, Entry->Length, CheckText (Check), TypeName (Entry->Type));
    if ((Check == CheckOk) && (Entry->Type == FU_TYPE_BOOTLOADER1)) {
      Bl1Keys (Block, Id1, Id2);
      Print (L", CBFF version 0x%08x, keys %a/%a (%a)", ReadUnaligned32 ((UINT32 *)(Block + BL1_CBFF_VERSION)), Id1, Id2, ChainName (Id1, Id2));
    } else if ((Check == CheckOk) && ((Entry->Type == FU_TYPE_BOOTLOADER2) || (Entry->Type == FU_TYPE_BOOTLOADER3))) {
      Print (L", FIP serial 0x%08x", ReadUnaligned32 ((UINT32 *)(Block + 4)));
    }

    Print (L"\n");
  }

  Entry = OnboardEntry (FU_TYPE_BOOTLOADER3);
  if (Entry != NULL) {
    Bl3 = AllocatePool (MAX (Entry->Length, 1));
    if ((Bl3 != NULL) && !EFI_ERROR (FlashRead (Entry->Base, Entry->Length, Bl3))) {
      Print (L"UEFI in the flash: %a\n", FindUefiVersion (Bl3, Entry->Length, Version) ? Version : "N/A");
    }

    if (Bl3 != NULL) {
      FreePool (Bl3);
    }
  }

  return EFI_SUCCESS;
}

// --------------------------------------------------------------------------
// Main
// --------------------------------------------------------------------------

STATIC
VOID
PrintBanner (
  VOID
  )
{
  Print (L"========================================================================\n");
  Print (L" FlashUpdate v%u.%02u (edk2-cix, open; options as CIX's FlashUpdate v1.04)\n",
    FLASHUPDATE_VERSION_MAJOR, FLASHUPDATE_VERSION_MINOR);
  Print (L" Build Date: %a\n", __DATE__);
  Print (L"========================================================================\n");
}

STATIC
VOID
PrintHelp (
  VOID
  )
{
  Print (
    L"FlashUpdate -f <image> [-n]    write a full flash image or an OTA package, then reset\n"
    L"FlashUpdate -s <image> <type>  write one entry of an image (type 1, 2, 3, 4 or 7)\n"
    L"FlashUpdate -mem <file>        write the memory configuration (at most 4 KiB)\n"
    L"FlashUpdate -pm <file>         write the CSU_PM configuration (at most 4 KiB)\n"
    L"FlashUpdate -r <type> [<file>] save one entry of the flash to a file\n"
    L"FlashUpdate -dump <file>       save the whole flash to a file\n"
    L"FlashUpdate -i                 show the flash's entries, versions and signing chain\n"
    L"FlashUpdate -?                 this help\n"
    L"\n"
    L"  -n      no reset after -f; the new firmware runs from the next reset\n"
    L"  -force  write even when the image's bootloader1 is signed with other keys than\n"
    L"          the flash's, or an entry does not start the way its type does\n"
    L"\n"
    L"Types: 1 bootloader1, 2 bootloader2, 3 memory_config, 4 pm_config, 6 se_config,\n"
    L"       7 bootloader3 (UEFI), 8 sfh_fw, 9 trustzone_config, 100 reserved (NVRAM);\n"
    L"       -r takes 5 for 100, as CIX's tool lists it.\n"
    L"\n"
    L"Example: FlashUpdate -dump backup.bin\n"
    L"         FlashUpdate -f orion-o6_2026Q3.bin\n"
    );
}

STATIC
BOOLEAN
ParseType (
  IN  CONST CHAR16  *Text,
  OUT UINT32        *Type
  )
{
  UINTN  Value;

  if (Text == NULL) {
    return FALSE;
  }

  Value = ShellStrToUintn (Text);
  if ((Value == (UINTN)-1) || (Value > MAX_UINT8)) {
    PrintError (L"Not a type: %s\n", Text);
    return FALSE;
  }

  *Type = (UINT32)Value;
  return TRUE;
}

EFI_STATUS
EFIAPI
FlashUpdateMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     Status;
  LIST_ENTRY     *Package;
  CHAR16         *Problem;
  CONST CHAR16   *Actions[] = { L"-f", L"-s", L"-r", L"-mem", L"-pm", L"-dump", L"-i" };
  CONST CHAR16   *Action;
  CONST CHAR16   *Value;
  UINTN          Index;
  UINTN          Count;
  UINTN          Positional;
  UINTN          MaxPositional;
  UINT32         Type;

  mSavedAttribute = gST->ConOut->Mode->Attribute;

  Package = NULL;
  Problem = NULL;
  Status  = ShellCommandLineParse (mParams, &Package, &Problem, TRUE);
  if (EFI_ERROR (Status)) {
    PrintBanner ();
    if ((Status == EFI_VOLUME_CORRUPTED) && (Problem != NULL)) {
      PrintError (L"Unknown option, or an option without its value: %s\n", Problem);
      FreePool (Problem);
    } else {
      PrintError (L"Cannot parse the command line: %r\n", Status);
    }

    PrintHelp ();
    return EFI_INVALID_PARAMETER;
  }

  PrintBanner ();

  Action = NULL;
  Count  = 0;
  for (Index = 0; Index < ARRAY_SIZE (Actions); Index++) {
    if (ShellCommandLineGetFlag (Package, Actions[Index])) {
      Action = Actions[Index];
      Count++;
    }
  }

  if (ShellCommandLineGetFlag (Package, L"-?") || ShellCommandLineGetFlag (Package, L"-h") || (Count == 0)) {
    PrintHelp ();
    Status = EFI_SUCCESS;
    goto Done;
  }

  if (Count > 1) {
    PrintError (L"One of -f, -s, -r, -mem, -pm, -dump, -i at a time.\n");
    Status = EFI_INVALID_PARAMETER;
    goto Done;
  }

  Value = ShellCommandLineGetValue (Package, (CHAR16 *)Action);
  if ((Value == NULL) && (StrCmp (Action, L"-i") != 0)) {
    PrintError (L"%s needs a value.\n", Action);
    Status = EFI_INVALID_PARAMETER;
    goto Done;
  }

  // positional values after the program name: -s <type>, -r [<file>]
  Positional    = ShellCommandLineGetCount (Package) - 1;
  MaxPositional = (StrCmp (Action, L"-s") == 0 || StrCmp (Action, L"-r") == 0) ? 1 : 0;
  if (Positional > MaxPositional) {
    PrintError (L"Unexpected argument: %s\n", ShellCommandLineGetRawValue (Package, MaxPositional + 1));
    Status = EFI_INVALID_PARAMETER;
    goto Done;
  }

  mForce = ShellCommandLineGetFlag (Package, L"-force");

  if (EFI_ERROR (gBS->LocateProtocol (&gCixFirmwareUpdateProtocolGuid, NULL, (VOID **)&mFwUpdate))) {
    mFwUpdate = NULL;
  }

  NorOpen ();
  ReadOnboard ();

  if (StrCmp (Action, L"-f") == 0) {
    Status = CmdFull (Value, ShellCommandLineGetFlag (Package, L"-n"));
  } else if (StrCmp (Action, L"-s") == 0) {
    if (Positional != 1) {
      PrintError (L"-s needs a type after the file name.\n");
      Status = EFI_INVALID_PARAMETER;
    } else if (!ParseType (ShellCommandLineGetRawValue (Package, 1), &Type)) {
      Status = EFI_INVALID_PARAMETER;
    } else {
      Status = CmdSingle (Value, Type);
    }
  } else if (StrCmp (Action, L"-r") == 0) {
    if (!ParseType (Value, &Type)) {
      Status = EFI_INVALID_PARAMETER;
    } else {
      if (Type == FU_TYPE_SECURE_DEBUG) {
        Type = FU_TYPE_NVRAM;           // CIX's help: "5: Nvram"
      }

      Status = CmdRead (Type, (Positional == 1) ? ShellCommandLineGetRawValue (Package, 1) : NULL);
    }
  } else if (StrCmp (Action, L"-mem") == 0) {
    Status = CmdRaw (Value, FU_TYPE_MEM_CONFIG);
  } else if (StrCmp (Action, L"-pm") == 0) {
    Status = CmdRaw (Value, FU_TYPE_PM_CONFIG);
  } else if (StrCmp (Action, L"-dump") == 0) {
    Status = CmdBackup (Value);
  } else {
    Status = CmdInfo ();
  }

Done:
  RestoreColor ();
  ShellCommandLineFreeVarList (Package);
  return Status;
}
