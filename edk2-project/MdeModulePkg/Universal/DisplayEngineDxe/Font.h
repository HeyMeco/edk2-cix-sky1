/** @file
  Anti-aliased TTF atlas font renderer with HII fallback.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef GUI_FONT_H_
#define GUI_FONT_H_

#include "Canvas.h"

EFI_STATUS
FontInit (
  VOID
  );

INTN
FontLineHeight (
  VOID
  );

INTN
FontMeasureString (
  IN CONST CHAR16  *Str,
  IN INTN          Scale
  );

VOID
FontDrawString (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     CONST CHAR16                   *Str,
  IN     INTN                           Scale,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

VOID
FontDrawStringWrapped (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           MaxWidth,
  IN     CONST CHAR16                   *Str,
  IN     INTN                           Scale,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

#endif
