/** @file
  Double-buffered 32-bit GOP framebuffer canvas.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef GUI_CANVAS_H_
#define GUI_CANVAS_H_

#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL   *Gop;
  UINTN                          Width;
  UINTN                          Height;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BackBuffer;
} GUI_CANVAS;

EFI_STATUS
CanvasInit (
  OUT GUI_CANVAS  *Canvas
  );

VOID
CanvasFree (
  IN OUT GUI_CANVAS  *Canvas
  );

VOID
CanvasClear (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

VOID
CanvasFillRect (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

VOID
CanvasFillRectAlpha (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN     UINT8                          Alpha
  );

VOID
CanvasDrawBorder (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     INTN                           Thickness,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

VOID
CanvasDrawToggleSwitch (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y,
  IN     INTN        W,
  IN     INTN        H,
  IN     BOOLEAN     Checked
  );

VOID
CanvasResetCursor (
  VOID
  );

VOID
CanvasDrawCursor (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y
  );

VOID
CanvasDrawCursorFast (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y
  );

EFI_STATUS
CanvasPresent (
  IN GUI_CANVAS  *Canvas
  );

EFI_STATUS
CanvasPresentRect (
  IN GUI_CANVAS  *Canvas,
  IN INTN        X,
  IN INTN        Y,
  IN INTN        W,
  IN INTN        H
  );

#endif
