/** @file
  Double-buffered 32-bit GOP framebuffer canvas implementation.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Canvas.h"
#include "Theme.h"
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define CURSOR_BOX_X_PAD  2
#define CURSOR_BOX_W      24
#define CURSOR_BOX_H      24

STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCursorSaved[CURSOR_BOX_W * CURSOR_BOX_H];
STATIC BOOLEAN                        mCursorHasSaved = FALSE;
STATIC INTN                           mSavedBoxX      = 0;
STATIC INTN                           mSavedBoxY      = 0;

EFI_STATUS
CanvasInit (
  OUT GUI_CANVAS  *Canvas
  )
{
  EFI_STATUS  Status;

  ZeroMem (Canvas, sizeof (GUI_CANVAS));
  Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Canvas->Gop);
  if (EFI_ERROR (Status) || (Canvas->Gop == NULL) || (Canvas->Gop->Mode == NULL)) {
    return EFI_UNSUPPORTED;
  }

  Canvas->Width      = Canvas->Gop->Mode->Info->HorizontalResolution;
  Canvas->Height     = Canvas->Gop->Mode->Info->VerticalResolution;
  Canvas->BackBuffer = AllocateZeroPool (Canvas->Width * Canvas->Height * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Canvas->BackBuffer == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  mCursorHasSaved = FALSE;
  return EFI_SUCCESS;
}

VOID
CanvasFree (
  IN OUT GUI_CANVAS  *Canvas
  )
{
  if (Canvas->BackBuffer != NULL) {
    FreePool (Canvas->BackBuffer);
    Canvas->BackBuffer = NULL;
  }

  mCursorHasSaved = FALSE;
}

VOID
CanvasClear (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  mCursorHasSaved = FALSE;
  CanvasFillRect (Canvas, 0, 0, (INTN)Canvas->Width, (INTN)Canvas->Height, Color);
}

VOID
CanvasFillRect (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INTN  X0, Y0, X1, Y1, Row, Col;

  if ((Canvas->BackBuffer == NULL) || (W <= 0) || (H <= 0)) {
    return;
  }

  X0 = (X < 0) ? 0 : X;
  Y0 = (Y < 0) ? 0 : Y;
  X1 = ((X + W) > (INTN)Canvas->Width)  ? (INTN)Canvas->Width  : (X + W);
  Y1 = ((Y + H) > (INTN)Canvas->Height) ? (INTN)Canvas->Height : (Y + H);

  for (Row = Y0; Row < Y1; Row++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Line = Canvas->BackBuffer + ((UINTN)Row * Canvas->Width);
    for (Col = X0; Col < X1; Col++) {
      Line[Col] = Color;
    }
  }
}

VOID
CanvasFillRectAlpha (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN     UINT8                          Alpha
  )
{
  INTN   X0, Y0, X1, Y1, Row, Col;
  UINTN  InvAlpha = 255 - Alpha;

  if ((Canvas->BackBuffer == NULL) || (W <= 0) || (H <= 0)) {
    return;
  }

  X0 = (X < 0) ? 0 : X;
  Y0 = (Y < 0) ? 0 : Y;
  X1 = ((X + W) > (INTN)Canvas->Width)  ? (INTN)Canvas->Width  : (X + W);
  Y1 = ((Y + H) > (INTN)Canvas->Height) ? (INTN)Canvas->Height : (Y + H);

  for (Row = Y0; Row < Y1; Row++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Line = Canvas->BackBuffer + ((UINTN)Row * Canvas->Width);
    for (Col = X0; Col < X1; Col++) {
      Line[Col].Red   = (UINT8)((Color.Red   * Alpha + Line[Col].Red   * InvAlpha) / 255);
      Line[Col].Green = (UINT8)((Color.Green * Alpha + Line[Col].Green * InvAlpha) / 255);
      Line[Col].Blue  = (UINT8)((Color.Blue  * Alpha + Line[Col].Blue  * InvAlpha) / 255);
    }
  }
}

VOID
CanvasDrawBorder (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           W,
  IN     INTN                           H,
  IN     INTN                           Thickness,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  CanvasFillRect (Canvas, X, Y, W, Thickness, Color);
  CanvasFillRect (Canvas, X, Y + H - Thickness, W, Thickness, Color);
  CanvasFillRect (Canvas, X, Y, Thickness, H, Color);
  CanvasFillRect (Canvas, X + W - Thickness, Y, Thickness, H, Color);
}

VOID
CanvasDrawToggleSwitch (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y,
  IN     INTN        W,
  IN     INTN        H,
  IN     BOOLEAN     Checked
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TrackCol;
  INTN                           KnobSize;
  INTN                           KnobX;
  INTN                           KnobY;

  TrackCol = Checked ? COLOR_ACCENT : COLOR_BG_ROW_HOVER;
  CanvasFillRect (Canvas, X + 2, Y, W - 4, H, TrackCol);
  CanvasFillRect (Canvas, X, Y + 2, W, H - 4, TrackCol);

  if (!Checked) {
    CanvasDrawBorder (Canvas, X + 1, Y + 1, W - 2, H - 2, 1, COLOR_BORDER);
  }

  KnobSize = H - 6;
  KnobY    = Y + 3;
  KnobX    = Checked ? (X + W - KnobSize - 4) : (X + 4);
  CanvasFillRect (Canvas, KnobX, KnobY, KnobSize, KnobSize, COLOR_TEXT_PRIMARY);
}

STATIC
VOID
SaveCursorBox (
  IN GUI_CANVAS  *Canvas,
  IN INTN        BoxX,
  IN INTN        BoxY
  )
{
  INTN  Row;
  INTN  Col;

  if (Canvas->BackBuffer == NULL) {
    return;
  }

  for (Row = 0; Row < CURSOR_BOX_H; Row++) {
    INTN  Py = BoxY + Row;
    for (Col = 0; Col < CURSOR_BOX_W; Col++) {
      INTN  Px = BoxX + Col;
      if ((Px >= 0) && (Px < (INTN)Canvas->Width) && (Py >= 0) && (Py < (INTN)Canvas->Height)) {
        mCursorSaved[Row * CURSOR_BOX_W + Col] = Canvas->BackBuffer[(UINTN)Py * Canvas->Width + (UINTN)Px];
      }
    }
  }

  mSavedBoxX      = BoxX;
  mSavedBoxY      = BoxY;
  mCursorHasSaved = TRUE;
}

STATIC
VOID
RestoreCursorBox (
  IN OUT GUI_CANVAS  *Canvas
  )
{
  INTN  Row;
  INTN  Col;

  if (!mCursorHasSaved || (Canvas->BackBuffer == NULL)) {
    return;
  }

  for (Row = 0; Row < CURSOR_BOX_H; Row++) {
    INTN  Py = mSavedBoxY + Row;
    if ((Py < 0) || (Py >= (INTN)Canvas->Height)) {
      continue;
    }

    for (Col = 0; Col < CURSOR_BOX_W; Col++) {
      INTN  Px = mSavedBoxX + Col;
      if ((Px >= 0) && (Px < (INTN)Canvas->Width)) {
        Canvas->BackBuffer[(UINTN)Py * Canvas->Width + (UINTN)Px] = mCursorSaved[Row * CURSOR_BOX_W + Col];
      }
    }
  }

  mCursorHasSaved = FALSE;
}

VOID
CanvasResetCursor (
  VOID
  )
{
  mCursorHasSaved = FALSE;
}

VOID
CanvasDrawCursor (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y
  )
{
  INTN  Row;

  SaveCursorBox (Canvas, X - CURSOR_BOX_X_PAD, Y - 1);
  for (Row = 0; Row < 16; Row++) {
    INTN  Span = (Row < 12) ? (Row + 1) : (16 - Row);
    CanvasFillRect (Canvas, X - 1, Y + Row, Span + 2, 1, COLOR_CURSOR_OUTLINE);
    CanvasFillRect (Canvas, X, Y + Row, Span, 1, COLOR_CURSOR_FILL);
  }
}

VOID
CanvasDrawCursorFast (
  IN OUT GUI_CANVAS  *Canvas,
  IN     INTN        X,
  IN     INTN        Y
  )
{
  INTN  OldX;
  INTN  OldY;
  INTN  NewBoxX;
  INTN  NewBoxY;
  INTN  DiffX;
  INTN  DiffY;
  INTN  MinX;
  INTN  MinY;
  INTN  MaxX;
  INTN  MaxY;

  OldX    = mSavedBoxX;
  OldY    = mSavedBoxY;
  NewBoxX = X - CURSOR_BOX_X_PAD;
  NewBoxY = Y - 1;

  if (mCursorHasSaved) {
    RestoreCursorBox (Canvas);

    DiffX = (NewBoxX > OldX) ? (NewBoxX - OldX) : (OldX - NewBoxX);
    DiffY = (NewBoxY > OldY) ? (NewBoxY - OldY) : (OldY - NewBoxY);

    if ((DiffX < 96) && (DiffY < 96)) {
      MinX = (OldX < NewBoxX) ? OldX : NewBoxX;
      MinY = (OldY < NewBoxY) ? OldY : NewBoxY;
      MaxX = ((OldX > NewBoxX) ? OldX : NewBoxX) + CURSOR_BOX_W;
      MaxY = ((OldY > NewBoxY) ? OldY : NewBoxY) + CURSOR_BOX_H;

      CanvasDrawCursor (Canvas, X, Y);
      CanvasPresentRect (Canvas, MinX, MinY, MaxX - MinX, MaxY - MinY);
      return;
    }

    CanvasPresentRect (Canvas, OldX, OldY, CURSOR_BOX_W, CURSOR_BOX_H);
  }

  CanvasDrawCursor (Canvas, X, Y);
  CanvasPresentRect (Canvas, NewBoxX, NewBoxY, CURSOR_BOX_W, CURSOR_BOX_H);
}

EFI_STATUS
CanvasPresent (
  IN GUI_CANVAS  *Canvas
  )
{
  if ((Canvas->Gop == NULL) || (Canvas->BackBuffer == NULL)) {
    return EFI_NOT_READY;
  }

  return Canvas->Gop->Blt (
                        Canvas->Gop,
                        Canvas->BackBuffer,
                        EfiBltBufferToVideo,
                        0,
                        0,
                        0,
                        0,
                        Canvas->Width,
                        Canvas->Height,
                        0
                        );
}

EFI_STATUS
CanvasPresentRect (
  IN GUI_CANVAS  *Canvas,
  IN INTN        X,
  IN INTN        Y,
  IN INTN        W,
  IN INTN        H
  )
{
  INTN   X0;
  INTN   Y0;
  INTN   X1;
  INTN   Y1;
  UINTN  PresentWidth;
  UINTN  PresentHeight;

  if ((Canvas->Gop == NULL) || (Canvas->BackBuffer == NULL)) {
    return EFI_NOT_READY;
  }

  X0 = (X < 0) ? 0 : X;
  Y0 = (Y < 0) ? 0 : Y;
  X1 = ((X + W) > (INTN)Canvas->Width)  ? (INTN)Canvas->Width  : (X + W);
  Y1 = ((Y + H) > (INTN)Canvas->Height) ? (INTN)Canvas->Height : (Y + H);

  if ((X1 <= X0) || (Y1 <= Y0)) {
    return EFI_SUCCESS;
  }

  PresentWidth  = (UINTN)(X1 - X0);
  PresentHeight = (UINTN)(Y1 - Y0);

  return Canvas->Gop->Blt (
                        Canvas->Gop,
                        Canvas->BackBuffer,
                        EfiBltBufferToVideo,
                        (UINTN)X0,
                        (UINTN)Y0,
                        (UINTN)X0,
                        (UINTN)Y0,
                        PresentWidth,
                        PresentHeight,
                        Canvas->Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL)
                        );
}
