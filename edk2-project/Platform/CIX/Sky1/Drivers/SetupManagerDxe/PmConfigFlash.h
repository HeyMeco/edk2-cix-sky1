/** @file
  Live SPI NOR csu_pm_config.bin (PMCF v3.0) reader/patcher/writer and EC fan duty helper.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef _PM_CONFIG_FLASH_H_
#define _PM_CONFIG_FLASH_H_

#include "PmConfigVar.h"

#ifndef VFRCOMPILE
EFI_STATUS
PmConfigApplyToSpi (
  IN EFI_HII_HANDLE  HiiHandle
  );

EFI_STATUS
PmConfigResetStockSpi (
  IN EFI_HII_HANDLE  HiiHandle
  );

EFI_STATUS
PmConfigApplyLiveFanDuty (
  IN UINT8  Duty
  );
#endif

#endif
