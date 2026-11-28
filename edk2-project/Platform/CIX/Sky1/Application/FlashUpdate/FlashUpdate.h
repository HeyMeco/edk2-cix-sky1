/** @file
  FlashUpdate: the SPI NOR flash image and the parts of it this tool checks.

  The layout is CIX's (cix_package_tool, scripts/open/cixfw.py): a firmware
  header at 0x100000 lists every entry (type, flash address, length); an OTA
  package carries its own header at offset 0 with bit 31 of ControlFlag set
  and the entries back to back after it.

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef FLASH_UPDATE_H_
#define FLASH_UPDATE_H_

#include <Uefi.h>

#define FLASHUPDATE_VERSION_MAJOR  2
#define FLASHUPDATE_VERSION_MINOR  0

//
// Firmware header (FirmwareUpdateDxe/FirmwareUpdate.h)
//
#define FW_HEADER_SIGNATURE   0x55AA55AA
#define FW_HEADER_OFFSET      0x100000
#define FW_HEADER_OFFSET_ALT  0x200000      // read by CIX's driver on the board only
#define FW_CONTROL_OTA        BIT31
#define FW_MAX_ENTRIES        10            // CIX_FWUP_PRIVATE_DATA.ImageFwEntryInfo[10]
#define FW_BLOCK_SIZE         SIZE_4KB
#define FW_RAW_ENTRY_SIZE     SIZE_4KB      // CixFirmwareRawEntryUpdate takes 4 KiB, no more, no less

#pragma pack(push, 1)
typedef struct {
  UINT32    Type;
  UINT32    Base;
  UINT32    Length;
  UINT32    Reserved;
} FU_ENTRY;

typedef struct {
  UINT32    Signature;
  UINT32    Version;
  UINT32    EntryCount;
  UINT32    ControlFlag;
  // FU_ENTRY  Entry[EntryCount];
} FU_HEADER;
#pragma pack(pop)

//
// Entry types (FIRMWARE_PACKAGE_TYPE, scripts/build.py IMAGE_TYPES)
//
#define FU_TYPE_BOOTLOADER1  1
#define FU_TYPE_BOOTLOADER2  2
#define FU_TYPE_MEM_CONFIG   3
#define FU_TYPE_PM_CONFIG    4
#define FU_TYPE_SECURE_DEBUG 5
#define FU_TYPE_SE_CONFIG    6
#define FU_TYPE_BOOTLOADER3  7
#define FU_TYPE_SFH          8
#define FU_TYPE_TZ_CONFIG    9
#define FU_TYPE_EC           10
#define FU_TYPE_NVRAM        100

//
// What an entry starts with, where we know it
//
#define BL1_MAGIC          "CIXBTFF!"       // bootloader1 container
#define BL1_KEY1_OFFSET    0x1C             // 384-byte modulus + 4-byte exponent
#define BL1_KEY2_OFFSET    0x324
#define BL1_KEY_SIZE       388
#define BL1_CBFF_VERSION   8                // CBFF_IMAGE_HEADER.Cbff_version
#define FIP_TOC_MAGIC      0xAA640001       // bootloader2, bootloader3
#define MEMCFG_MAGIC_OFF   0x20             // "CDCB"
#define PMCFG_MAGIC_OFF    0x0C             // "PMCF"

#define UEFI_VERSION_SIG   "$UEFI_FIRMWARE$"   // FW_VER_HEADER.Signature
#define UEFI_VERSION_LEN   64

//
// An image file, as found by FuParseImage
//
typedef struct {
  UINT8       *Data;
  UINTN       Size;
  BOOLEAN     IsOta;
  UINT32      HeaderOffset;
  UINT32      EntryCount;
  FU_ENTRY    Entry[FW_MAX_ENTRIES];
  UINT32      DataOffset[FW_MAX_ENTRIES];   // where entry i's bytes are in Data
} FU_IMAGE;

//
// The onboard flash, read through the NOR flash driver
//
typedef struct {
  BOOLEAN     Present;
  UINT64      Size;                         // 0 when the driver gave no BlockIo
  UINT32      HeaderOffset;                 // 0 when no header was found
  UINT32      EntryCount;
  FU_ENTRY    Entry[FW_MAX_ENTRIES];
} FU_ONBOARD;

#endif
