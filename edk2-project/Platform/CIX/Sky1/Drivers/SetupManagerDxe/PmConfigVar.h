/** @file
  Shared PMCF + Fan Duty setup variable definition for CIX Sky1.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef _PM_CONFIG_VAR_H_
#define _PM_CONFIG_VAR_H_

#ifndef VFRCOMPILE
#include <Uefi.h>
#endif

#define PM_CONFIG_VAR_NAME  L"PmConfigVar"
#define PM_CONFIG_VAR_GUID  { 0x8F4C2A10, 0x6B3E, 0x4D91, { 0x92, 0xA5, 0x4E, 0x71, 0xC8, 0x3B, 0x19, 0xF0 } }

#define QUESTION_PMCF_APPLY_SPI   0x1850
#define QUESTION_PMCF_RESET_SPI   0x1851
#define QUESTION_MANUAL_FAN_DUTY  0x1852

#pragma pack(1)
typedef struct {
  UINT8   ThermalTripMode;    // 0 = Auto (Stock), 1 = Custom
  UINT16  ThermalTripC;       // 75..115 C
  UINT8   Opp100MMode;        // 0 = Auto (Stock), 1 = Disabled, 2 = Enabled
  UINT8   VminDisableMode;    // 0 = Auto (Stock), 1 = Active (Safe), 2 = Disabled (Unlock)
  UINT8   VminProfileMode;    // 0 = Auto (Stock), 1..4 = Profile 0..3
  UINT8   NocIdleMode;        // 0 = Auto (Stock), 1 = Disabled (Max Perf), 2 = Level 1, 3 = Level 2
  UINT8   SptMaskMode;        // 0 = Auto (Stock), 1 = Disabled (Uncap), 2 = Fast+Slow (0x3), 3 = All (0xF)
  UINT16  SptFastPowerMw;     // 15000..65000 mW
  UINT16  SptSlowPowerMw;     // 15000..55000 mW
  UINT16  SptDieTempC;        // 70..105 C
  UINT16  WdtTimeoutSec;      // 0 = Auto (Stock 5s), 5..120 s
  UINT8   ManualFanDuty;      // 0 = Auto 5-Zone Curve, 1..100 = Fixed Duty (%)
} PM_CONFIG_SETUP_DATA;
#pragma pack()

#endif
