/** @file
  Live hardware telemetry implementation (CIX Sky1 EC + RTC).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Telemetry.h"
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#define GUI_EC_CMD_GET_FAN_RPM   0x0020
#define GUI_EC_CMD_GET_FAN_DUTY  0x0026
#define GUI_EC_CMD_GET_PVT_TEMP  0x3E0C

typedef struct _GUI_EC_PROTOCOL GUI_EC_PROTOCOL;

typedef union {
  struct {
    UINT8  PwmType;
    UINT8  Index;
  } PwmGetDuty;
  UINT8  Raw[64];
} GUI_EC_PARAM;

typedef union {
  struct {
    UINT32  Rpm;
  } FanGetRpm;
  struct {
    UINT16  Duty;
  } PwmGetDuty;
  struct {
    UINT8  PvtTempH;
    UINT8  PvtTempL;
  } PvtTemp;
  UINT8  Raw[64];
} GUI_EC_RESPONSE;

typedef
EFI_STATUS
(EFIAPI *GUI_EC_TRANSFER)(
  IN  GUI_EC_PROTOCOL  *This,
  IN  UINT32           Command,
  IN  GUI_EC_PARAM     *Params,
  OUT GUI_EC_RESPONSE  *Response
  );

struct _GUI_EC_PROTOCOL {
  EFI_HANDLE       Handle;
  UINT32           Version;
  GUI_EC_TRANSFER  Transfer;
};

STATIC EFI_GUID  mCixEcPlatformProtocolGuid = {
  0x1422C857, 0x10C5, 0x43C5, { 0xAB, 0x6D, 0x47, 0x15, 0x5A, 0xD1, 0x3D, 0xC5 }
};

STATIC
VOID
QueryEcTelemetry (
  OUT BOOLEAN  *HasTemp,
  OUT UINT32   *TempC,
  OUT BOOLEAN  *HasFan,
  OUT UINT32   *FanDuty,
  OUT UINT32   *FanRpm
  )
{
  EFI_STATUS       Status;
  GUI_EC_PROTOCOL  *Ec;
  GUI_EC_PARAM     Param;
  GUI_EC_RESPONSE  Resp;

  *HasTemp = FALSE;
  *TempC   = 0;
  *HasFan  = FALSE;
  *FanDuty = 0;
  *FanRpm  = 0;

  Ec     = NULL;
  Status = gBS->LocateProtocol (&mCixEcPlatformProtocolGuid, NULL, (VOID **)&Ec);
  if (EFI_ERROR (Status) || (Ec == NULL) || (Ec->Transfer == NULL)) {
    return;
  }

  ZeroMem (&Param, sizeof (Param));
  ZeroMem (&Resp, sizeof (Resp));
  Status = Ec->Transfer (Ec, GUI_EC_CMD_GET_PVT_TEMP, &Param, &Resp);
  if (!EFI_ERROR (Status) && (Resp.PvtTemp.PvtTempH > 0) && (Resp.PvtTemp.PvtTempH < 130)) {
    *HasTemp = TRUE;
    *TempC   = Resp.PvtTemp.PvtTempH;
  }

  ZeroMem (&Param, sizeof (Param));
  ZeroMem (&Resp, sizeof (Resp));
  Param.PwmGetDuty.PwmType = 0;
  Param.PwmGetDuty.Index   = 0;
  Status = Ec->Transfer (Ec, GUI_EC_CMD_GET_FAN_DUTY, &Param, &Resp);
  if (!EFI_ERROR (Status) && (Resp.PwmGetDuty.Duty <= 100)) {
    *HasFan  = TRUE;
    *FanDuty = Resp.PwmGetDuty.Duty;
  }

  ZeroMem (&Param, sizeof (Param));
  ZeroMem (&Resp, sizeof (Resp));
  Status = Ec->Transfer (Ec, GUI_EC_CMD_GET_FAN_RPM, &Param, &Resp);
  if (!EFI_ERROR (Status) && (Resp.FanGetRpm.Rpm < 25000)) {
    *HasFan = TRUE;
    *FanRpm = Resp.FanGetRpm.Rpm;
  }
}

VOID
TelemetryFormatHeader (
  OUT CHAR16  *Buffer,
  IN  UINTN   BufferSize
  )
{
  EFI_TIME    Time;
  EFI_STATUS  TimeStatus;
  BOOLEAN     HasTemp;
  UINT32      TempC;
  BOOLEAN     HasFan;
  UINT32      FanDuty;
  UINT32      FanRpm;
  CHAR16      SensorPart[64];
  CHAR16      TimePart[32];

  QueryEcTelemetry (&HasTemp, &TempC, &HasFan, &FanDuty, &FanRpm);

  if (HasTemp && HasFan && (FanRpm > 0)) {
    UnicodeSPrint (SensorPart, sizeof (SensorPart), L"SoC %uC | Fan %u%% (%u RPM)", TempC, FanDuty, FanRpm);
  } else if (HasTemp && HasFan) {
    UnicodeSPrint (SensorPart, sizeof (SensorPart), L"SoC %uC | Fan %u%%", TempC, FanDuty);
  } else if (HasTemp) {
    UnicodeSPrint (SensorPart, sizeof (SensorPart), L"SoC %uC", TempC);
  } else if (HasFan) {
    UnicodeSPrint (SensorPart, sizeof (SensorPart), L"Fan %u%% (%u RPM)", FanDuty, FanRpm);
  } else {
    UnicodeSPrint (SensorPart, sizeof (SensorPart), L"CIX Sky1");
  }

  TimeStatus = gRT->GetTime (&Time, NULL);
  if (!EFI_ERROR (TimeStatus)) {
    UnicodeSPrint (
      TimePart,
      sizeof (TimePart),
      L"%04u-%02u-%02u %02u:%02u",
      Time.Year,
      Time.Month,
      Time.Day,
      Time.Hour,
      Time.Minute
      );
    UnicodeSPrint (Buffer, BufferSize, L"Orange Pi 6 Plus | %s | %s", SensorPart, TimePart);
  } else {
    UnicodeSPrint (Buffer, BufferSize, L"Orange Pi 6 Plus | %s", SensorPart);
  }
}
