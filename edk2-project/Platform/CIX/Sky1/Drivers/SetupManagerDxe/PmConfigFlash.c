/** @file
  Live SPI NOR csu_pm_config.bin (PMCF v3.0 @ 0x3FC000) editor with bit-exact CRC verification
  and EC manual fan duty helper.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/UefiRuntimeServicesTableLib.h>
#include "SetupManager.h"
#include "PmConfigFlash.h"
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>
#include <Protocol/HiiPopup.h>
#include <Protocol/EcPlatformProtocol.h>
#include <Library/HiiLib.h>

#define PMCF_FLASH_OFFSET  0x3FC000ULL
#define PMCF_FLASH_SIZE    4096
#define PMCF_SIGNATURE     0x46434D50U  // 'PMCF'
#define PMCF_V30_LEN       0xDC0U

// Verified exact byte offsets in Orange Pi 6 Plus PMCF v3.0
#define OFF_THERMAL_TRIP_SOC   0x076
#define OFF_VMIN_DISABLE       0xD03
#define OFF_VMIN_PROFILE       0xD07
#define OFF_NOC_IDLE_ENABLE    0xD0B
#define OFF_SPT_ENABLE_MASK    0xD1F
#define OFF_SPT_SETPOINT_FAST  0xD23
#define OFF_SPT_SETPOINT_SLOW  0xD27
#define OFF_SPT_SETPOINT_DIE   0xD2F
#define OFF_WDT_TIMEOUT        0xD47
#define OFF_OPP_100M_ENABLE    0xD4B

STATIC EFI_GUID  mPmConfigVarGuid = PM_CONFIG_VAR_GUID;

STATIC VOID
WriteU32 (
  IN OUT UINT8   *Buf,
  IN     UINTN   Offset,
  IN     UINT32  Val
  )
{
  CopyMem (Buf + Offset, &Val, sizeof (UINT32));
}

STATIC UINT32
ReadU32 (
  IN CONST UINT8  *Buf,
  IN       UINTN  Offset
  )
{
  UINT32  Val;

  CopyMem (&Val, Buf + Offset, sizeof (UINT32));
  return Val;
}

STATIC UINT32
PackConfigData (
  IN BOOLEAN  Valid,
  IN UINT32   RawValue
  )
{
  if (!Valid) {
    return 0xFFFFFFFFU;
  }

  return (RawValue << 1) | 0U;  // bit 0 = 0 means PM_CONFIG_VALID
}

STATIC VOID
ComputePmcfChecksum (
  IN OUT UINT8   *Buf,
  IN     UINT32  Length,
  OUT    UINT32  *OutCrc1,
  OUT    UINT32  *OutCrc2
  )
{
  UINT32  Idx;
  UINT32  Cka;
  UINT32  Ckb;

  WriteU32 (Buf, 16, 0);
  WriteU32 (Buf, 20, 0);
  Cka = 0;
  Ckb = 0;
  for (Idx = 0; (Idx * 4) < Length; Idx++) {
    Cka += ReadU32 (Buf, Idx * 4);
    Ckb += Cka;
  }

  WriteU32 (Buf, 16, Cka);
  WriteU32 (Buf, 20, Ckb);
  if (OutCrc1 != NULL) {
    *OutCrc1 = Cka;
  }

  if (OutCrc2 != NULL) {
    *OutCrc2 = Ckb;
  }
}

STATIC VOID
ShowPmPopup (
  IN EFI_HII_HANDLE  HiiHandle,
  IN EFI_STRING_ID   MsgToken
  )
{
  EFI_HII_POPUP_PROTOCOL   *Popup;
  EFI_HII_POPUP_SELECTION  Selection;

  if (!EFI_ERROR (gBS->LocateProtocol (&gEfiHiiPopupProtocolGuid, NULL, (VOID **)&Popup)) && (Popup != NULL)) {
    Popup->CreatePopup (Popup, EfiHiiPopupStyleInfo, EfiHiiPopupTypeOk, HiiHandle, MsgToken, &Selection);
  }
}

STATIC EFI_STATUS
LocateNorFlashDiskIo (
  OUT EFI_DISK_IO_PROTOCOL  **DiskIoOut,
  OUT UINT32                *MediaIdOut
  )
{
  EFI_STATUS                Status;
  EFI_HANDLE                *Handles;
  UINTN                     HandleCount;
  UINTN                     Idx;
  EFI_DEVICE_PATH_PROTOCOL  *Dp;
  EFI_DEVICE_PATH_PROTOCOL  *Node;
  EFI_BLOCK_IO_PROTOCOL     *BlockIo;

  *DiskIoOut  = NULL;
  *MediaIdOut = 0;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiDiskIoProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Idx = 0; Idx < HandleCount; Idx++) {
    Dp = DevicePathFromHandle (Handles[Idx]);
    if (Dp == NULL) {
      continue;
    }

    for (Node = Dp; !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
      if ((DevicePathType (Node) == HARDWARE_DEVICE_PATH) &&
          (DevicePathSubType (Node) == HW_VENDOR_DP) &&
          CompareGuid (&((VENDOR_DEVICE_PATH *)Node)->Guid, &gCixNorFlashDevicePathGuid))
      {
        Status = gBS->HandleProtocol (Handles[Idx], &gEfiDiskIoProtocolGuid, (VOID **)DiskIoOut);
        if (!EFI_ERROR (Status)) {
          if (!EFI_ERROR (gBS->HandleProtocol (Handles[Idx], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo)) &&
              (BlockIo != NULL) &&
              (BlockIo->Media != NULL))
          {
            *MediaIdOut = BlockIo->Media->MediaId;
          }

          FreePool (Handles);
          return EFI_SUCCESS;
        }
      }
    }
  }

  FreePool (Handles);
  return EFI_NOT_FOUND;
}

STATIC EFI_STATUS
WriteAndVerifyPmcf (
  IN EFI_DISK_IO_PROTOCOL  *DiskIo,
  IN UINT32                MediaId,
  IN CONST UINT8           *Buf
  )
{
  EFI_STATUS  Status;
  UINT8       *Verify;

  Verify = AllocatePool (PMCF_FLASH_SIZE);
  if (Verify == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskIo->WriteDisk (DiskIo, MediaId, PMCF_FLASH_OFFSET, PMCF_FLASH_SIZE, (VOID *)Buf);
  if (!EFI_ERROR (Status)) {
    Status = DiskIo->ReadDisk (DiskIo, MediaId, PMCF_FLASH_OFFSET, PMCF_FLASH_SIZE, Verify);
    if (!EFI_ERROR (Status) && (CompareMem (Buf, Verify, PMCF_FLASH_SIZE) != 0)) {
      Status = EFI_DEVICE_ERROR;
    }
  }

  FreePool (Verify);
  return Status;
}

EFI_STATUS
PmConfigApplyLiveFanDuty (
  IN UINT8  Duty
  )
{
  EFI_STATUS            Status;
  EC_PLATFORM_PROTOCOL  *Ec;
  EC_PARAM              Params;

  Status = gBS->LocateProtocol (&gCixEcPlatformProtocolGuid, NULL, (VOID **)&Ec);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((Duty >= 1) && (Duty <= 100)) {
    ZeroMem (&Params, sizeof (Params));
    Params.ThermalAutoFanCtl.FanAutoFlg = 0;  // manual mode
    Ec->Transfer (Ec, EC_COMMAND_SET_THERMAL_AUTO_FAN_CTL, &Params, NULL);

    ZeroMem (&Params, sizeof (Params));
    Params.PwmSetDuty.Duty    = Duty;
    Params.PwmSetDuty.Index   = 0;
    Params.PwmSetDuty.PwmType = 0;
    Status = Ec->Transfer (Ec, EC_COMMAND_SET_FAN_DUTY, &Params, NULL);
  } else {
    ZeroMem (&Params, sizeof (Params));
    Params.ThermalAutoFanCtl.FanAutoFlg = EC_FAN_MODE_AUTO;
    Status = Ec->Transfer (Ec, EC_COMMAND_SET_THERMAL_AUTO_FAN_CTL, &Params, NULL);
  }

  return Status;
}

EFI_STATUS
PmConfigApplyToSpi (
  IN EFI_HII_HANDLE  HiiHandle
  )
{
  EFI_STATUS            Status;
  PM_CONFIG_SETUP_DATA  Cfg;
  EFI_DISK_IO_PROTOCOL  *DiskIo;
  UINT32                MediaId;
  UINT8                 *Buf;
  UINT32                Length;
  UINT32                Sig;

  ZeroMem (&Cfg, sizeof (Cfg));
  if (!HiiGetBrowserData (&mPmConfigVarGuid, PM_CONFIG_VAR_NAME, sizeof (Cfg), (UINT8 *)&Cfg)) {
    UINTN  DataSize = sizeof (Cfg);
    Status = gRT->GetVariable (PM_CONFIG_VAR_NAME, &mPmConfigVarGuid, NULL, &DataSize, &Cfg);
    if (EFI_ERROR (Status)) {
      ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
      return Status;
    }
  }

  Status = LocateNorFlashDiskIo (&DiskIo, &MediaId);
  if (EFI_ERROR (Status)) {
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
    return Status;
  }

  Buf = AllocatePool (PMCF_FLASH_SIZE);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskIo->ReadDisk (DiskIo, MediaId, PMCF_FLASH_OFFSET, PMCF_FLASH_SIZE, Buf);
  if (EFI_ERROR (Status)) {
    FreePool (Buf);
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
    return Status;
  }

  Length = ReadU32 (Buf, 8);
  Sig    = ReadU32 (Buf, 12);
  if ((Sig != PMCF_SIGNATURE) || (Length < PMCF_V30_LEN) || (Length > PMCF_FLASH_SIZE) || ((Length & 3U) != 0)) {
    FreePool (Buf);
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_HDR));
    return EFI_VOLUME_CORRUPTED;
  }

  if (Cfg.ThermalTripMode == 1) {
    WriteU32 (Buf, OFF_THERMAL_TRIP_SOC, PackConfigData (TRUE, Cfg.ThermalTripC));
  } else {
    WriteU32 (Buf, OFF_THERMAL_TRIP_SOC, PackConfigData (FALSE, 0));
  }

  if (Cfg.Opp100MMode == 1) {
    WriteU32 (Buf, OFF_OPP_100M_ENABLE, PackConfigData (TRUE, 0));
  } else if (Cfg.Opp100MMode == 2) {
    WriteU32 (Buf, OFF_OPP_100M_ENABLE, PackConfigData (TRUE, 1));
  } else {
    WriteU32 (Buf, OFF_OPP_100M_ENABLE, PackConfigData (FALSE, 0));
  }

  if (Cfg.VminDisableMode == 1) {
    WriteU32 (Buf, OFF_VMIN_DISABLE, PackConfigData (TRUE, 0));
  } else if (Cfg.VminDisableMode == 2) {
    WriteU32 (Buf, OFF_VMIN_DISABLE, PackConfigData (TRUE, 1));
  } else {
    WriteU32 (Buf, OFF_VMIN_DISABLE, PackConfigData (FALSE, 0));
  }

  if ((Cfg.VminProfileMode >= 1) && (Cfg.VminProfileMode <= 4)) {
    WriteU32 (Buf, OFF_VMIN_PROFILE, PackConfigData (TRUE, (UINT32)(Cfg.VminProfileMode - 1)));
  } else {
    WriteU32 (Buf, OFF_VMIN_PROFILE, PackConfigData (FALSE, 0));
  }

  if (Cfg.NocIdleMode == 1) {
    WriteU32 (Buf, OFF_NOC_IDLE_ENABLE, PackConfigData (TRUE, 0));
  } else if (Cfg.NocIdleMode == 2) {
    WriteU32 (Buf, OFF_NOC_IDLE_ENABLE, PackConfigData (TRUE, 1));
  } else if (Cfg.NocIdleMode == 3) {
    WriteU32 (Buf, OFF_NOC_IDLE_ENABLE, PackConfigData (TRUE, 2));
  } else {
    WriteU32 (Buf, OFF_NOC_IDLE_ENABLE, PackConfigData (TRUE, 2));
  }

  if (Cfg.SptMaskMode == 1) {
    WriteU32 (Buf, OFF_SPT_ENABLE_MASK, PackConfigData (TRUE, 0x0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_FAST, PackConfigData (FALSE, 0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_SLOW, PackConfigData (FALSE, 0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_DIE, PackConfigData (FALSE, 0));
  } else if ((Cfg.SptMaskMode == 2) || (Cfg.SptMaskMode == 3)) {
    UINT32  Mask = (Cfg.SptMaskMode == 2) ? 0x3U : 0xFU;
    WriteU32 (Buf, OFF_SPT_ENABLE_MASK, PackConfigData (TRUE, Mask));
    WriteU32 (Buf, OFF_SPT_SETPOINT_FAST, PackConfigData (TRUE, Cfg.SptFastPowerMw));
    WriteU32 (Buf, OFF_SPT_SETPOINT_SLOW, PackConfigData (TRUE, Cfg.SptSlowPowerMw));
    WriteU32 (Buf, OFF_SPT_SETPOINT_DIE, PackConfigData (TRUE, Cfg.SptDieTempC));
  } else {
    WriteU32 (Buf, OFF_SPT_ENABLE_MASK, PackConfigData (FALSE, 0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_FAST, PackConfigData (FALSE, 0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_SLOW, PackConfigData (FALSE, 0));
    WriteU32 (Buf, OFF_SPT_SETPOINT_DIE, PackConfigData (FALSE, 0));
  }

  if (Cfg.WdtTimeoutSec > 0) {
    WriteU32 (Buf, OFF_WDT_TIMEOUT, PackConfigData (TRUE, (UINT32)Cfg.WdtTimeoutSec * 1000000U));
  } else {
    WriteU32 (Buf, OFF_WDT_TIMEOUT, PackConfigData (TRUE, 5000000U));
  }

  ComputePmcfChecksum (Buf, Length, NULL, NULL);
  Status = WriteAndVerifyPmcf (DiskIo, MediaId, Buf);
  FreePool (Buf);

  if (EFI_ERROR (Status)) {
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
    return Status;
  }

  ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_APPLY_OK));
  return EFI_SUCCESS;
}

EFI_STATUS
PmConfigResetStockSpi (
  IN EFI_HII_HANDLE  HiiHandle
  )
{
  EFI_STATUS            Status;
  EFI_DISK_IO_PROTOCOL  *DiskIo;
  UINT32                MediaId;
  UINT8                 *Buf;
  UINT32                Crc1;
  UINT32                Crc2;

  Status = LocateNorFlashDiskIo (&DiskIo, &MediaId);
  if (EFI_ERROR (Status)) {
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
    return Status;
  }

  Buf = AllocatePool (PMCF_FLASH_SIZE);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  SetMem (Buf, PMCF_FLASH_SIZE, 0xFF);
  WriteU32 (Buf, 0x000, 0x00000003U);
  WriteU32 (Buf, 0x004, 0x0790D625U);
  WriteU32 (Buf, 0x008, PMCF_V30_LEN);
  WriteU32 (Buf, 0x00C, PMCF_SIGNATURE);
  WriteU32 (Buf, 0xCF8, 0x3AFFFFFFU);
  WriteU32 (Buf, 0xCFC, 0x005B7418U);
  WriteU32 (Buf, 0xD00, 0xFF000384U);
  WriteU32 (Buf, 0xD08, 0x04FFFFFFU);
  WriteU32 (Buf, 0xD0C, 0x01000000U);
  WriteU32 (Buf, 0xD10, 0x01000000U);
  WriteU32 (Buf, 0xD14, 0x01000000U);
  WriteU32 (Buf, 0xD18, 0x01000000U);
  WriteU32 (Buf, 0xD1C, 0xFF000000U);
  WriteU32 (Buf, 0xD44, 0x80FFFFFFU);
  WriteU32 (Buf, 0xD48, 0xFF009896U);

  ComputePmcfChecksum (Buf, PMCF_V30_LEN, &Crc1, &Crc2);
  if ((Crc1 != 0x10303E08U) || (Crc2 != 0x029C4586U)) {
    FreePool (Buf);
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_HDR));
    return EFI_CRC_ERROR;
  }

  Status = WriteAndVerifyPmcf (DiskIo, MediaId, Buf);
  FreePool (Buf);

  if (EFI_ERROR (Status)) {
    ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_ERR_SPI));
    return Status;
  }

  ShowPmPopup (HiiHandle, STRING_TOKEN (STR_PMCF_RESET_OK));
  return EFI_SUCCESS;
}
