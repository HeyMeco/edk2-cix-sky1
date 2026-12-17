/** @file
  Anti-aliased TTF atlas font renderer with HII Unicode fallback.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Font.h"
#include "FontAtlas.h"
#include <Protocol/HiiFont.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC EFI_HII_FONT_PROTOCOL  *mHiiFont = NULL;

EFI_STATUS
FontInit (
  VOID
  )
{
  if (mHiiFont != NULL) {
    return EFI_SUCCESS;
  }

  gBS->LocateProtocol (&gEfiHiiFontProtocolGuid, NULL, (VOID **)&mHiiFont);
  return EFI_SUCCESS;
}

INTN
FontLineHeight (
  VOID
  )
{
  return (INTN)GUI_FONT_LINE_HEIGHT;
}

STATIC
INTN
FontCharAdvance (
  IN CHAR16  Ch
  )
{
  if ((Ch >= GUI_FONT_FIRST_CHAR) && (Ch <= GUI_FONT_LAST_CHAR)) {
    return (INTN)mFontGlyphs[Ch - GUI_FONT_FIRST_CHAR].Advance;
  }

  return 12;
}

INTN
FontMeasureString (
  IN CONST CHAR16  *Str,
  IN INTN          Scale
  )
{
  INTN  Width;

  (VOID)Scale;
  Width = 0;
  if (Str == NULL) {
    return 0;
  }

  while (*Str != L'\0') {
    if ((*Str != L'\r') && (*Str != L'\n')) {
      Width += FontCharAdvance (*Str);
    }

    Str++;
  }

  return Width;
}

STATIC
INTN
FontDrawChar (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     CHAR16                         Ch,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  CONST GUI_FONT_GLYPH  *Glyph;
  UINTN                 Row;
  UINTN                 Col;
  EFI_STATUS            Status;
  EFI_IMAGE_OUTPUT      *Blt;
  UINTN                 Baseline;
  INTN                  Advance;

  if ((Ch >= GUI_FONT_FIRST_CHAR) && (Ch <= GUI_FONT_LAST_CHAR)) {
    Glyph = &mFontGlyphs[Ch - GUI_FONT_FIRST_CHAR];
    if ((Canvas->BackBuffer != NULL) && (Glyph->Width > 0) && (Glyph->Height > 0)) {
      for (Row = 0; Row < Glyph->Height; Row++) {
        INTN  Py = Y + (INTN)Row + (INTN)Glyph->YOffset;
        if ((Py < 0) || (Py >= (INTN)Canvas->Height)) {
          continue;
        }

        for (Col = 0; Col < Glyph->Width; Col++) {
          INTN   Px    = X + (INTN)Col + (INTN)Glyph->XOffset;
          UINTN  Alpha = mFontBitmap[Glyph->DataOffset + (Row * Glyph->Width) + Col];
          if ((Px < 0) || (Px >= (INTN)Canvas->Width) || (Alpha == 0)) {
            continue;
          }

          {
            EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Dst     = &Canvas->BackBuffer[(UINTN)Py * Canvas->Width + (UINTN)Px];
            UINTN                          InvAlpha = 255 - Alpha;
            Dst->Red   = (UINT8)((Color.Red   * Alpha + Dst->Red   * InvAlpha) / 255);
            Dst->Green = (UINT8)((Color.Green * Alpha + Dst->Green * InvAlpha) / 255);
            Dst->Blue  = (UINT8)((Color.Blue  * Alpha + Dst->Blue  * InvAlpha) / 255);
          }
        }
      }
    }

    return (INTN)Glyph->Advance;
  }

  if (mHiiFont == NULL) {
    return 12;
  }

  Blt    = NULL;
  Status = mHiiFont->GetGlyph (mHiiFont, Ch, NULL, &Blt, &Baseline);
  if (EFI_ERROR (Status) || (Blt == NULL)) {
    return 12;
  }

  Advance = (INTN)Blt->Width;
  if (Blt->Image.Bitmap != NULL) {
    for (Row = 0; Row < Blt->Height; Row++) {
      for (Col = 0; Col < Blt->Width; Col++) {
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Px = Blt->Image.Bitmap[Row * Blt->Width + Col];
        if ((Px.Red != 0) || (Px.Green != 0) || (Px.Blue != 0)) {
          CanvasFillRect (Canvas, X + (INTN)Col, Y + (INTN)Row + 4, 1, 1, Color);
        }
      }
    }

    FreePool (Blt->Image.Bitmap);
  }

  FreePool (Blt);
  return Advance;
}

VOID
FontDrawString (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     CONST CHAR16                   *Str,
  IN     INTN                           Scale,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INTN  CurX;

  (VOID)Scale;
  CurX = X;
  if (Str == NULL) {
    return;
  }

  while (*Str != L'\0') {
    if (*Str == L'\n') {
      CurX = X;
      Y   += GUI_FONT_LINE_HEIGHT + 4;
    } else if (*Str != L'\r') {
      CurX += FontDrawChar (Canvas, CurX, Y, *Str, Color);
    }

    Str++;
  }
}

VOID
FontDrawStringWrapped (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     INTN                           MaxWidth,
  IN     CONST CHAR16                   *Str,
  IN     INTN                           Scale,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INTN          CurX;
  INTN          CurY;
  INTN          StepY;
  CONST CHAR16  *WordEnd;
  INTN          WordWidth;

  (VOID)Scale;
  if ((Str == NULL) || (MaxWidth <= 0)) {
    return;
  }

  CurX  = X;
  CurY  = Y;
  StepY = GUI_FONT_LINE_HEIGHT + 6;

  while (*Str != L'\0') {
    if (*Str == L'\n') {
      CurX  = X;
      CurY += StepY;
      Str++;
      continue;
    }

    if (*Str == L'\r') {
      Str++;
      continue;
    }

    if (*Str == L' ') {
      INTN  SpaceW = FontCharAdvance (L' ');
      if ((CurX > X) && ((CurX + SpaceW) <= (X + MaxWidth))) {
        CurX += SpaceW;
      }

      Str++;
      continue;
    }

    WordEnd   = Str;
    WordWidth = 0;
    while ((*WordEnd != L'\0') && (*WordEnd != L' ') && (*WordEnd != L'\n') && (*WordEnd != L'\r')) {
      WordWidth += FontCharAdvance (*WordEnd);
      WordEnd++;
    }

    if ((CurX > X) && ((CurX + WordWidth) > (X + MaxWidth))) {
      CurX  = X;
      CurY += StepY;
    }

    while (Str < WordEnd) {
      INTN  ChW = FontCharAdvance (*Str);
      if ((CurX > X) && ((CurX + ChW) > (X + MaxWidth))) {
        CurX  = X;
        CurY += StepY;
      }
      CurX += FontDrawChar (Canvas, CurX, CurY, *Str, Color);
      Str++;
    }
  }
}
