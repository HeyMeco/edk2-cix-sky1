/** @file
  Live hardware telemetry module (RTC clock, board info, optional EC stats).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef GUI_TELEMETRY_H_
#define GUI_TELEMETRY_H_

#include <Uefi.h>

VOID
TelemetryFormatHeader (
  OUT CHAR16  *Buffer,
  IN  UINTN   BufferSize
  );

#endif
