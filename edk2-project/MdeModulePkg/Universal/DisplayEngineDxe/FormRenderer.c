/** @file
  Modular graphical HII Form Renderer implementation.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Base.h>
#include <Uefi/UefiInternalFormRepresentation.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HiiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Protocol/DisplayProtocol.h>
#include <Protocol/FormBrowserEx.h>
#include <Protocol/HiiPopup.h>

#include "FormRenderer.h"
#include "Canvas.h"
#include "Font.h"
#include "Input.h"
#include "Telemetry.h"
#include "Theme.h"

#define MAX_VISIBLE_STATEMENTS  256
#define MAX_ONE_OF_OPTIONS      128

STATIC GUI_CANVAS  mCanvas;
STATIC BOOLEAN     mCanvasReady = FALSE;

STATIC
EFI_STATUS
EnsureGuiReady (
  VOID
  )
{
  EFI_STATUS  Status;

  if (mCanvasReady) {
    return EFI_SUCCESS;
  }

  Status = CanvasInit (&mCanvas);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  FontInit ();
  InputInit (mCanvas.Width, mCanvas.Height);
  mCanvasReady = TRUE;
  return EFI_SUCCESS;
}

STATIC
CHAR16
LowerChar16 (
  IN CHAR16  Ch
  )
{
  if ((Ch >= L'A') && (Ch <= L'Z')) {
    return (CHAR16)(Ch - L'A' + L'a');
  }
  return Ch;
}

STATIC
BOOLEAN
WideContainsNoCase (
  IN CONST CHAR16  *Haystack,
  IN CONST CHAR16  *Needle
  )
{
  UINTN  I;
  UINTN  J;

  if ((Haystack == NULL) || (Needle == NULL) || (*Needle == L'\0')) {
    return FALSE;
  }

  for (I = 0; Haystack[I] != L'\0'; I++) {
    for (J = 0; Needle[J] != L'\0'; J++) {
      if (Haystack[I + J] == L'\0') {
        return FALSE;
      }
      if (LowerChar16 (Haystack[I + J]) != LowerChar16 (Needle[J])) {
        break;
      }
    }
    if (Needle[J] == L'\0') {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
WideEqualsTrimmedNoCase (
  IN CONST CHAR16  *Str,
  IN CONST CHAR16  *Target
  )
{
  UINTN  Start;
  UINTN  End;
  UINTN  Idx;

  if ((Str == NULL) || (Target == NULL)) {
    return FALSE;
  }

  Start = 0;
  while ((Str[Start] == L' ') || (Str[Start] == L'\t')) {
    Start++;
  }

  End = StrLen (Str);
  while ((End > Start) && ((Str[End - 1] == L' ') || (Str[End - 1] == L'\t') || (Str[End - 1] == L'.'))) {
    End--;
  }

  for (Idx = 0; Target[Idx] != L'\0'; Idx++) {
    if ((Start + Idx) >= End) {
      return FALSE;
    }
    if (LowerChar16 (Str[Start + Idx]) != LowerChar16 (Target[Idx])) {
      return FALSE;
    }
  }

  return (Start + Idx) == End;
}

STATIC
BOOLEAN
IsBlankString (
  IN CONST CHAR16  *Str
  )
{
  if (Str == NULL) {
    return TRUE;
  }

  while (*Str != L'\0') {
    if ((*Str != L' ') && (*Str != L'\t') && (*Str != L'\r') && (*Str != L'\n')) {
      return FALSE;
    }
    Str++;
  }

  return TRUE;
}

STATIC
BOOLEAN
IsLegacyBackEntry (
  IN CONST CHAR16  *Prompt
  )
{
  if (Prompt == NULL) {
    return FALSE;
  }

  if (WideContainsNoCase (Prompt, L"press esc to exit") ||
      WideContainsNoCase (Prompt, L"press <esc>") ||
      WideContainsNoCase (Prompt, L"return to main menu") ||
      WideContainsNoCase (Prompt, L"return to previous") ||
      WideContainsNoCase (Prompt, L"back to main menu") ||
      WideContainsNoCase (Prompt, L"commit changes and exit") ||
      WideContainsNoCase (Prompt, L"discard changes and exit") ||
      WideContainsNoCase (Prompt, L"go back to main page") ||
      WideContainsNoCase (Prompt, L"go back to previous") ||
      WideContainsNoCase (Prompt, L"to choose a boot option") ||
      WideEqualsTrimmedNoCase (Prompt, L"discard & exit"))
  {
    return TRUE;
  }

  if (WideEqualsTrimmedNoCase (Prompt, L"exit") ||
      WideEqualsTrimmedNoCase (Prompt, L"exit form") ||
      WideEqualsTrimmedNoCase (Prompt, L"back"))
  {
    return TRUE;
  }

  return FALSE;
}

STATIC
VOID
GetStatementHeader (
  IN  FORM_DISPLAY_ENGINE_STATEMENT  *Stmt,
  OUT EFI_STRING_ID                  *Prompt,
  OUT EFI_STRING_ID                  *Help,
  OUT EFI_STRING_ID                  *TextTwo
  )
{
  EFI_IFR_STATEMENT_HEADER  *Hdr;

  *Prompt  = 0;
  *Help    = 0;
  *TextTwo = 0;
  if ((Stmt == NULL) || (Stmt->OpCode == NULL)) {
    return;
  }

  Hdr     = (EFI_IFR_STATEMENT_HEADER *)((UINT8 *)Stmt->OpCode + sizeof (EFI_IFR_OP_HEADER));
  *Prompt = Hdr->Prompt;
  *Help   = Hdr->Help;

  if (Stmt->OpCode->OpCode == EFI_IFR_TEXT_OP) {
    EFI_IFR_TEXT  *TextOp = (EFI_IFR_TEXT *)Stmt->OpCode;
    *TextTwo = TextOp->TextTwo;
  }
}

STATIC
BOOLEAN
IsStatementSelectable (
  IN FORM_DISPLAY_ENGINE_STATEMENT  *Stmt
  )
{
  UINT8  Op;

  if ((Stmt == NULL) || (Stmt->OpCode == NULL)) {
    return FALSE;
  }

  Op = Stmt->OpCode->OpCode;
  if (Op == EFI_IFR_SUBTITLE_OP) {
    return FALSE;
  }

  if (Op == EFI_IFR_TEXT_OP) {
    EFI_IFR_QUESTION_HEADER  *QHdr = (EFI_IFR_QUESTION_HEADER *)((UINT8 *)Stmt->OpCode + sizeof (EFI_IFR_OP_HEADER));
    return ((QHdr->Flags & EFI_IFR_FLAG_CALLBACK) != 0);
  }

  return TRUE;
}

STATIC
UINT64
HiiValueToUint64 (
  IN UINT8                     Type,
  IN CONST EFI_IFR_TYPE_VALUE  *Val
  )
{
  switch (Type) {
    case EFI_IFR_TYPE_BOOLEAN:
      return Val->b ? 1 : 0;
    case EFI_IFR_TYPE_NUM_SIZE_8:
      return Val->u8;
    case EFI_IFR_TYPE_NUM_SIZE_16:
      return Val->u16;
    case EFI_IFR_TYPE_NUM_SIZE_32:
      return Val->u32;
    case EFI_IFR_TYPE_NUM_SIZE_64:
      return Val->u64;
    default:
      return 0;
  }
}

STATIC
VOID
Uint64ToHiiValue (
  IN  UINT8               Type,
  IN  UINT64              Num,
  OUT EFI_IFR_TYPE_VALUE  *Val
  )
{
  switch (Type) {
    case EFI_IFR_TYPE_BOOLEAN:
      Val->b = (Num != 0);
      break;
    case EFI_IFR_TYPE_NUM_SIZE_8:
      Val->u8 = (UINT8)Num;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_16:
      Val->u16 = (UINT16)Num;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_32:
      Val->u32 = (UINT32)Num;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_64:
      Val->u64 = Num;
      break;
    default:
      break;
  }
}


STATIC
UINT64
GetArrayData (
  IN CONST UINT8  *Array,
  IN UINT8        Type,
  IN UINTN        Index
  )
{
  switch (Type) {
    case EFI_IFR_TYPE_NUM_SIZE_8:
      return Array[Index];
    case EFI_IFR_TYPE_NUM_SIZE_16:
      return ((CONST UINT16 *)Array)[Index];
    case EFI_IFR_TYPE_NUM_SIZE_32:
      return ((CONST UINT32 *)Array)[Index];
    case EFI_IFR_TYPE_NUM_SIZE_64:
      return ((CONST UINT64 *)Array)[Index];
    default:
      return 0;
  }
}

STATIC
VOID
SetArrayData (
  IN OUT UINT8   *Array,
  IN     UINT8   Type,
  IN     UINTN   Index,
  IN     UINT64  Value
  )
{
  switch (Type) {
    case EFI_IFR_TYPE_NUM_SIZE_8:
      Array[Index] = (UINT8)Value;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_16:
      ((UINT16 *)Array)[Index] = (UINT16)Value;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_32:
      ((UINT32 *)Array)[Index] = (UINT32)Value;
      break;
    case EFI_IFR_TYPE_NUM_SIZE_64:
      ((UINT64 *)Array)[Index] = Value;
      break;
    default:
      break;
  }
}

STATIC
VOID
FormatStatementValue (
  IN  FORM_DISPLAY_ENGINE_FORM       *FormData,
  IN  FORM_DISPLAY_ENGINE_STATEMENT  *Stmt,
  OUT CHAR16                         *OutBuf,
  IN  UINTN                          OutBufBytes,
  OUT BOOLEAN                        *IsActiveAccent
  )
{
  UINT8          Op;
  EFI_STRING_ID  PromptId;
  EFI_STRING_ID  HelpId;
  EFI_STRING_ID  TextTwoId;

  OutBuf[0]       = L'\0';
  *IsActiveAccent = FALSE;
  if ((Stmt == NULL) || (Stmt->OpCode == NULL)) {
    return;
  }

  Op = Stmt->OpCode->OpCode;
  if (Op == EFI_IFR_TEXT_OP) {
    GetStatementHeader (Stmt, &PromptId, &HelpId, &TextTwoId);
    if (TextTwoId != 0) {
      EFI_STRING  Txt = HiiGetString (FormData->HiiHandle, TextTwoId, NULL);
      if (Txt != NULL) {
        UnicodeSPrint (OutBuf, OutBufBytes, L"%s", Txt);
        FreePool (Txt);
      }
    }
    return;
  }

  if (Op == EFI_IFR_REF_OP) {
    UnicodeSPrint (OutBuf, OutBufBytes, L">");
    return;
  }

  if (Op == EFI_IFR_CHECKBOX_OP) {
    BOOLEAN  Checked = (Stmt->CurrentValue.Value.b != FALSE);
    UnicodeSPrint (OutBuf, OutBufBytes, Checked ? L"[ON]" : L"[OFF]");
    *IsActiveAccent = Checked;
    return;
  }

  if (Op == EFI_IFR_ONE_OF_OP) {
    LIST_ENTRY  *Link;
    UINT64      CurVal = HiiValueToUint64 (Stmt->CurrentValue.Type, &Stmt->CurrentValue.Value);

    for (Link = GetFirstNode (&Stmt->OptionListHead);
         !IsNull (&Stmt->OptionListHead, Link);
         Link = GetNextNode (&Stmt->OptionListHead, Link))
    {
      DISPLAY_QUESTION_OPTION  *Opt = DISPLAY_QUESTION_OPTION_FROM_LINK (Link);
      if ((Opt->OptionOpCode != NULL) &&
          (HiiValueToUint64 (Opt->OptionOpCode->Type, &Opt->OptionOpCode->Value) == CurVal))
      {
        EFI_STRING  OptStr = HiiGetString (FormData->HiiHandle, Opt->OptionOpCode->Option, NULL);
        if (OptStr != NULL) {
          UnicodeSPrint (OutBuf, OutBufBytes, L"[%s]", OptStr);
          FreePool (OptStr);
          return;
        }
      }
    }

    UnicodeSPrint (OutBuf, OutBufBytes, L"[...]");
    return;
  }

  if (Op == EFI_IFR_NUMERIC_OP) {
    EFI_IFR_NUMERIC  *NumOp = (EFI_IFR_NUMERIC *)Stmt->OpCode;
    UINT64           CurVal = HiiValueToUint64 (Stmt->CurrentValue.Type, &Stmt->CurrentValue.Value);
    if ((NumOp->Flags & EFI_IFR_DISPLAY) == EFI_IFR_DISPLAY_UINT_HEX) {
      UnicodeSPrint (OutBuf, OutBufBytes, L"[0x%lx]", CurVal);
    } else {
      UnicodeSPrint (OutBuf, OutBufBytes, L"[%lu]", CurVal);
    }
    return;
  }

  if (Op == EFI_IFR_DATE_OP) {
    UnicodeSPrint (
      OutBuf,
      OutBufBytes,
      L"[%04u-%02u-%02u]",
      Stmt->CurrentValue.Value.date.Year,
      Stmt->CurrentValue.Value.date.Month,
      Stmt->CurrentValue.Value.date.Day
      );
    return;
  }

  if (Op == EFI_IFR_ORDERED_LIST_OP) {
    LIST_ENTRY               *Link = GetFirstNode (&Stmt->OptionListHead);
    UINTN                    Count = 0;
    EFI_IFR_ORDERED_LIST     *Ord  = (EFI_IFR_ORDERED_LIST *)Stmt->OpCode;
    if (!IsNull (&Stmt->OptionListHead, Link) && (Stmt->CurrentValue.Buffer != NULL)) {
      DISPLAY_QUESTION_OPTION  *FirstOpt = DISPLAY_QUESTION_OPTION_FROM_LINK (Link);
      UINT8                    ValType   = FirstOpt->OptionOpCode->Type;
      while (Count < Ord->MaxContainers) {
        if (GetArrayData (Stmt->CurrentValue.Buffer, ValType, Count) == 0) {
          break;
        }
        Count++;
      }
    }
    UnicodeSPrint (OutBuf, OutBufBytes, L"[%u items]", Count);
    return;
  }

  if (Op == EFI_IFR_TIME_OP) {
    UnicodeSPrint (
      OutBuf,
      OutBufBytes,
      L"[%02u:%02u:%02u]",
      Stmt->CurrentValue.Value.time.Hour,
      Stmt->CurrentValue.Value.time.Minute,
      Stmt->CurrentValue.Value.time.Second
      );
    return;
  }
}

STATIC
UINTN
RunChoiceModal (
  IN CONST CHAR16  *Title,
  IN CONST CHAR16  *Message,
  IN CONST CHAR16  **Buttons,
  IN UINTN         ButtonCount,
  IN UINTN         DefaultBtn,
  IN UINTN         CancelBtn
  )
{
  INTN             ModalW;
  INTN             ModalH;
  INTN             ModalX;
  INTN             ModalY;
  INTN             BtnW;
  INTN             BtnH;
  INTN             BtnGap;
  INTN             TotalBtnW;
  INTN             StartBtnX;
  INTN             BtnY;
  UINTN            Sel;
  GUI_INPUT_EVENT  Event;
  INTN             MouseX;
  INTN             MouseY;
  UINTN            Idx;

  if ((ButtonCount == 0) || (ButtonCount > 3)) {
    return CancelBtn;
  }

  Sel       = (DefaultBtn < ButtonCount) ? DefaultBtn : 0;
  ModalW    = (ButtonCount == 3) ? 720 : 620;
  ModalH    = 248;
  ModalX    = ((INTN)mCanvas.Width - ModalW) / 2;
  ModalY    = ((INTN)mCanvas.Height - ModalH) / 2;
  BtnW      = (ButtonCount == 3) ? 180 : 210;
  BtnH      = 44;
  BtnGap    = 20;
  TotalBtnW = (INTN)(ButtonCount * (UINTN)BtnW) + (INTN)((ButtonCount - 1) * (UINTN)BtnGap);
  StartBtnX = ModalX + (ModalW - TotalBtnW) / 2;
  BtnY      = ModalY + ModalH - 68;

  InputGetCursor (&MouseX, &MouseY);
  for (Idx = 0; Idx < ButtonCount; Idx++) {
    INTN  BX = StartBtnX + (INTN)Idx * (BtnW + BtnGap);
    if ((MouseX >= BX) && (MouseX < (BX + BtnW)) &&
        (MouseY >= BtnY) && (MouseY < (BtnY + BtnH)))
    {
      Sel = Idx;
      break;
    }
  }

  CanvasFillRectAlpha (&mCanvas, 0, 0, (INTN)mCanvas.Width, (INTN)mCanvas.Height, GUI_RGB (0, 0, 0), 160);

  while (TRUE) {
    CanvasFillRect (&mCanvas, ModalX, ModalY, ModalW, ModalH, COLOR_BG_MODAL);
    CanvasDrawBorder (&mCanvas, ModalX, ModalY, ModalW, ModalH, LAYOUT_BORDER_W, COLOR_ACCENT);

    FontDrawString (&mCanvas, ModalX + 24, ModalY + 20, (Title != NULL) ? Title : L"CONFIRM", 1, COLOR_ACCENT);
    CanvasFillRect (&mCanvas, ModalX + 20, ModalY + 60, ModalW - 40, 2, COLOR_BORDER);

    if (Message != NULL) {
      FontDrawStringWrapped (&mCanvas, ModalX + 24, ModalY + 78, ModalW - 48, Message, 1, COLOR_TEXT_PRIMARY);
    }

    for (Idx = 0; Idx < ButtonCount; Idx++) {
      INTN                           BX    = StartBtnX + (INTN)Idx * (BtnW + BtnGap);
      INTN                           TextW = FontMeasureString (Buttons[Idx], 1);
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Bg    = (Idx == Sel) ? COLOR_ACCENT : COLOR_BG_ROW_HOVER;
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Brd   = (Idx == Sel) ? COLOR_ACCENT : COLOR_BORDER;

      CanvasFillRect (&mCanvas, BX, BtnY, BtnW, BtnH, Bg);
      CanvasDrawBorder (&mCanvas, BX, BtnY, BtnW, BtnH, 1, Brd);
      FontDrawString (
        &mCanvas,
        BX + (BtnW - TextW) / 2,
        BtnY + (BtnH - FontLineHeight ()) / 2,
        Buttons[Idx],
        1,
        COLOR_TEXT_PRIMARY
        );
    }

    InputGetCursor (&MouseX, &MouseY);
    CanvasDrawCursor (&mCanvas, MouseX, MouseY);
    CanvasPresent (&mCanvas);

    InputWaitEvent (&Event);
    if ((Event.Type == GuiInputLeft) && (Sel > 0)) {
      Sel--;
    } else if ((Event.Type == GuiInputRight) && ((Sel + 1) < ButtonCount)) {
      Sel++;
    } else if (Event.Type == GuiInputMouseMove) {
      for (Idx = 0; Idx < ButtonCount; Idx++) {
        INTN  BX = StartBtnX + (INTN)Idx * (BtnW + BtnGap);
        if ((Event.MouseX >= BX) && (Event.MouseX < (BX + BtnW)) &&
            (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + BtnH)))
        {
          Sel = Idx;
          break;
        }
      }
    } else if (Event.Type == GuiInputMouseClick) {
      if ((Event.MouseX < ModalX) || (Event.MouseX >= (ModalX + ModalW)) ||
          (Event.MouseY < ModalY) || (Event.MouseY >= (ModalY + ModalH)))
      {
        return CancelBtn;
      }
      for (Idx = 0; Idx < ButtonCount; Idx++) {
        INTN  BX = StartBtnX + (INTN)Idx * (BtnW + BtnGap);
        if ((Event.MouseX >= BX) && (Event.MouseX < (BX + BtnW)) &&
            (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + BtnH)))
        {
          return Idx;
        }
      }
    } else if (Event.Type == GuiInputEnter) {
      return Sel;
    } else if ((Event.Type == GuiInputEsc) || (Event.Type == GuiInputBack) || (Event.Type == GuiInputMouseRightClick)) {
      return CancelBtn;
    }
  }
}

STATIC
BOOLEAN
RunOneOfModal (
  IN  FORM_DISPLAY_ENGINE_FORM       *FormData,
  IN  FORM_DISPLAY_ENGINE_STATEMENT  *Stmt,
  OUT EFI_HII_VALUE                  *NewValue
  )
{
  LIST_ENTRY               *Link;
  DISPLAY_QUESTION_OPTION  *Options[MAX_ONE_OF_OPTIONS];
  UINTN                    OptCount;
  UINTN                    SelOpt;
  UINTN                    Scroll;
  UINT64                   CurVal;
  EFI_STRING_ID            PromptId;
  EFI_STRING_ID            HelpId;
  EFI_STRING_ID            TextTwoId;
  EFI_STRING               Title;
  INTN                     ModalW;
  INTN                     ModalH;
  INTN                     ModalX;
  INTN                     ModalY;
  INTN                     ListY;
  INTN                     CancelX;
  INTN                     CancelY;
  UINTN                    MaxRows;
  GUI_INPUT_EVENT          Event;
  INTN                     MouseX;
  INTN                     MouseY;

  OptCount = 0;
  SelOpt   = 0;
  CurVal   = HiiValueToUint64 (Stmt->CurrentValue.Type, &Stmt->CurrentValue.Value);

  for (Link = GetFirstNode (&Stmt->OptionListHead);
       !IsNull (&Stmt->OptionListHead, Link) && (OptCount < MAX_ONE_OF_OPTIONS);
       Link = GetNextNode (&Stmt->OptionListHead, Link))
  {
    DISPLAY_QUESTION_OPTION  *Opt = DISPLAY_QUESTION_OPTION_FROM_LINK (Link);
    if (Opt->OptionOpCode != NULL) {
      if (HiiValueToUint64 (Opt->OptionOpCode->Type, &Opt->OptionOpCode->Value) == CurVal) {
        SelOpt = OptCount;
      }
      Options[OptCount++] = Opt;
    }
  }

  if (OptCount == 0) {
    return FALSE;
  }

  MaxRows = (OptCount > 10) ? 10 : OptCount;
  ModalW  = LAYOUT_MODAL_W;
  ModalH  = 86 + (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H) + 72;
  ModalX  = ((INTN)mCanvas.Width - ModalW) / 2;
  ModalY  = ((INTN)mCanvas.Height - ModalH) / 2;
  ListY   = ModalY + 78;
  CancelX = ModalX + ModalW - 140;
  CancelY = ModalY + ModalH - 56;
  Scroll  = (SelOpt >= MaxRows) ? (SelOpt - MaxRows + 1) : 0;

  GetStatementHeader (Stmt, &PromptId, &HelpId, &TextTwoId);
  Title = HiiGetString (FormData->HiiHandle, PromptId, NULL);

  CanvasFillRectAlpha (&mCanvas, 0, 0, (INTN)mCanvas.Width, (INTN)mCanvas.Height, GUI_RGB (0, 0, 0), 160);

  while (TRUE) {
    UINTN  Idx;
    CanvasFillRect (&mCanvas, ModalX, ModalY, ModalW, ModalH, COLOR_BG_MODAL);
    CanvasDrawBorder (&mCanvas, ModalX, ModalY, ModalW, ModalH, LAYOUT_BORDER_W, COLOR_ACCENT);

    FontDrawString (&mCanvas, ModalX + 24, ModalY + 20, (Title != NULL) ? Title : L"Select Option", 1, COLOR_ACCENT);
    CanvasFillRect (&mCanvas, ModalX + 20, ModalY + 64, ModalW - 40, 2, COLOR_BORDER);

    for (Idx = 0; (Idx < MaxRows) && ((Scroll + Idx) < OptCount); Idx++) {
      UINTN       CurIdx = Scroll + Idx;
      INTN        RowY   = ListY + (INTN)Idx * LAYOUT_ROW_H;
      EFI_STRING  OptStr = HiiGetString (FormData->HiiHandle, Options[CurIdx]->OptionOpCode->Option, NULL);

      if (CurIdx == SelOpt) {
        CanvasFillRect (&mCanvas, ModalX + 12, RowY, ModalW - 24, LAYOUT_ROW_H - 4, COLOR_BG_ROW_HOVER);
        CanvasFillRect (&mCanvas, ModalX + 12, RowY, LAYOUT_ACCENT_BAR_W, LAYOUT_ROW_H - 4, COLOR_ACCENT);
      }

      if (OptStr != NULL) {
        FontDrawString (
          &mCanvas,
          ModalX + 32,
          RowY + (LAYOUT_ROW_H - 4 - FontLineHeight ()) / 2,
          OptStr,
          1,
          (CurIdx == SelOpt) ? COLOR_TEXT_PRIMARY : COLOR_TEXT_SECONDARY
          );
        FreePool (OptStr);
      }
    }

    if (OptCount > MaxRows) {
      INTN  TrackX = ModalX + ModalW - 14;
      INTN  TrackY = ListY;
      INTN  TrackH = (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H);
      INTN  ThumbH = (INTN)(((UINTN)TrackH * MaxRows) / OptCount);
      INTN  ThumbY;
      if (ThumbH < 24) {
        ThumbH = 24;
      }
      ThumbY = TrackY + (INTN)(((UINTN)(TrackH - ThumbH) * Scroll) / (OptCount - MaxRows));
      CanvasFillRect (&mCanvas, TrackX, TrackY, 5, TrackH, COLOR_BG_HEADER);
      CanvasFillRect (&mCanvas, TrackX, ThumbY, 5, ThumbH, COLOR_ACCENT);
    }

    CanvasFillRect (&mCanvas, CancelX, CancelY, 116, 40, COLOR_BG_ROW_HOVER);
    CanvasDrawBorder (&mCanvas, CancelX, CancelY, 116, 40, 1, COLOR_BORDER);
    FontDrawString (&mCanvas, CancelX + 24, CancelY + (40 - FontLineHeight ()) / 2, L"Cancel", 1, COLOR_TEXT_SECONDARY);

    FontDrawString (
      &mCanvas,
      ModalX + 24,
      CancelY + (40 - FontLineHeight ()) / 2,
      L"Enter/Click: Apply   Bksp/Esc: Cancel",
      1,
      COLOR_TEXT_DIM
      );

    InputGetCursor (&MouseX, &MouseY);
    CanvasDrawCursor (&mCanvas, MouseX, MouseY);
    CanvasPresent (&mCanvas);

    InputWaitEvent (&Event);
    if (((Event.Type == GuiInputUp) || (Event.Type == GuiInputWheelUp)) && (SelOpt > 0)) {
      SelOpt--;
      if (SelOpt < Scroll) {
        Scroll = SelOpt;
      }
    } else if (((Event.Type == GuiInputDown) || (Event.Type == GuiInputWheelDown)) && ((SelOpt + 1) < OptCount)) {
      SelOpt++;
      if (SelOpt >= (Scroll + MaxRows)) {
        Scroll = SelOpt - MaxRows + 1;
      }
    } else if (Event.Type == GuiInputPageUp) {
      SelOpt = (SelOpt >= MaxRows) ? (SelOpt - MaxRows) : 0;
      if (SelOpt < Scroll) {
        Scroll = SelOpt;
      }
    } else if (Event.Type == GuiInputPageDown) {
      SelOpt = ((SelOpt + MaxRows) < OptCount) ? (SelOpt + MaxRows) : (OptCount - 1);
      if (SelOpt >= (Scroll + MaxRows)) {
        Scroll = SelOpt - MaxRows + 1;
      }
    } else if (Event.Type == GuiInputMouseMove) {
      if ((Event.MouseX >= ModalX) && (Event.MouseX < (ModalX + ModalW)) &&
          (Event.MouseY >= ListY) && (Event.MouseY < (ListY + (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H))))
      {
        UINTN  Hover = (UINTN)((Event.MouseY - ListY) / LAYOUT_ROW_H);
        if ((Scroll + Hover) < OptCount) {
          SelOpt = Scroll + Hover;
        }
      }
    } else if (Event.Type == GuiInputMouseClick) {
      if ((Event.MouseX < ModalX) || (Event.MouseX >= (ModalX + ModalW)) ||
          (Event.MouseY < ModalY) || (Event.MouseY >= (ModalY + ModalH)) ||
          ((Event.MouseX >= CancelX) && (Event.MouseX < (CancelX + 116)) &&
           (Event.MouseY >= CancelY) && (Event.MouseY < (CancelY + 40))))
      {
        if (Title != NULL) {
          FreePool (Title);
        }
        return FALSE;
      }

      if ((Event.MouseY >= ListY) && (Event.MouseY < (ListY + (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H)))) {
        UINTN  Clicked = (UINTN)((Event.MouseY - ListY) / LAYOUT_ROW_H);
        if ((Scroll + Clicked) < OptCount) {
          SelOpt = Scroll + Clicked;
          CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
          NewValue->Type = Options[SelOpt]->OptionOpCode->Type;
          CopyMem (&NewValue->Value, &Options[SelOpt]->OptionOpCode->Value, sizeof (EFI_IFR_TYPE_VALUE));
          if (Title != NULL) {
            FreePool (Title);
          }
          return TRUE;
        }
      }
    } else if (Event.Type == GuiInputEnter) {
      CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
      NewValue->Type = Options[SelOpt]->OptionOpCode->Type;
      CopyMem (&NewValue->Value, &Options[SelOpt]->OptionOpCode->Value, sizeof (EFI_IFR_TYPE_VALUE));
      if (Title != NULL) {
        FreePool (Title);
      }
      return TRUE;
    } else if ((Event.Type == GuiInputEsc) || (Event.Type == GuiInputBack) || (Event.Type == GuiInputMouseRightClick)) {
      if (Title != NULL) {
        FreePool (Title);
      }
      return FALSE;
    }
  }
}

STATIC
BOOLEAN
RunNumericModal (
  IN  FORM_DISPLAY_ENGINE_FORM       *FormData,
  IN  FORM_DISPLAY_ENGINE_STATEMENT  *Stmt,
  OUT EFI_HII_VALUE                  *NewValue
  )
{
  EFI_IFR_NUMERIC  *NumOp;
  UINT64           MinVal;
  UINT64           MaxVal;
  UINT64           StepVal;
  UINT64           CurVal;
  EFI_STRING_ID    PromptId;
  EFI_STRING_ID    HelpId;
  EFI_STRING_ID    TextTwoId;
  EFI_STRING       Title;
  INTN             ModalW;
  INTN             ModalH;
  INTN             ModalX;
  INTN             ModalY;
  INTN             MinusX;
  INTN             PlusX;
  INTN             BtnY;
  INTN             BtnW;
  INTN             BtnH;
  INTN             ApplyX;
  INTN             CancelX;
  INTN             ActionY;
  GUI_INPUT_EVENT  Event;
  INTN             MouseX;
  INTN             MouseY;
  CHAR16           ValBuf[64];

  NumOp   = (EFI_IFR_NUMERIC *)Stmt->OpCode;
  CurVal  = HiiValueToUint64 (Stmt->CurrentValue.Type, &Stmt->CurrentValue.Value);
  MinVal  = 0;
  MaxVal  = 0;
  StepVal = 1;

  switch (NumOp->Flags & EFI_IFR_NUMERIC_SIZE) {
    case EFI_IFR_NUMERIC_SIZE_1:
      MinVal  = NumOp->data.u8.MinValue;
      MaxVal  = NumOp->data.u8.MaxValue;
      StepVal = (NumOp->data.u8.Step != 0) ? NumOp->data.u8.Step : 1;
      break;
    case EFI_IFR_NUMERIC_SIZE_2:
      MinVal  = NumOp->data.u16.MinValue;
      MaxVal  = NumOp->data.u16.MaxValue;
      StepVal = (NumOp->data.u16.Step != 0) ? NumOp->data.u16.Step : 1;
      break;
    case EFI_IFR_NUMERIC_SIZE_4:
      MinVal  = NumOp->data.u32.MinValue;
      MaxVal  = NumOp->data.u32.MaxValue;
      StepVal = (NumOp->data.u32.Step != 0) ? NumOp->data.u32.Step : 1;
      break;
    case EFI_IFR_NUMERIC_SIZE_8:
      MinVal  = NumOp->data.u64.MinValue;
      MaxVal  = NumOp->data.u64.MaxValue;
      StepVal = (NumOp->data.u64.Step != 0) ? NumOp->data.u64.Step : 1;
      break;
    default:
      break;
  }

  ModalW  = 580;
  ModalH  = 316;
  ModalX  = ((INTN)mCanvas.Width - ModalW) / 2;
  ModalY  = ((INTN)mCanvas.Height - ModalH) / 2;
  BtnW    = 72;
  BtnH    = 48;
  BtnY    = ModalY + 86;
  MinusX  = ModalX + 40;
  PlusX   = ModalX + ModalW - 40 - BtnW;
  ApplyX  = ModalX + ModalW / 2 - 170;
  CancelX = ModalX + ModalW / 2 + 10;
  ActionY = ModalY + 240;

  GetStatementHeader (Stmt, &PromptId, &HelpId, &TextTwoId);
  Title = HiiGetString (FormData->HiiHandle, PromptId, NULL);

  CanvasFillRectAlpha (&mCanvas, 0, 0, (INTN)mCanvas.Width, (INTN)mCanvas.Height, GUI_RGB (0, 0, 0), 160);

  while (TRUE) {
    INTN    ValW;
    INTN    SliderX = ModalX + 40;
    INTN    SliderY = ModalY + 166;
    INTN    SliderW = ModalW - 80;
    INTN    SliderH = 12;
    INTN    FillW   = 0;
    CHAR16  RangeBuf[64];

    if ((MaxVal > MinVal) && (CurVal >= MinVal)) {
      UINT64  Span = MaxVal - MinVal;
      UINT64  Off  = (CurVal > MaxVal) ? Span : (CurVal - MinVal);
      FillW = (INTN)((Off * (UINT64)SliderW) / Span);
    }

    CanvasFillRect (&mCanvas, ModalX, ModalY, ModalW, ModalH, COLOR_BG_MODAL);
    CanvasDrawBorder (&mCanvas, ModalX, ModalY, ModalW, ModalH, LAYOUT_BORDER_W, COLOR_ACCENT);

    FontDrawString (&mCanvas, ModalX + 24, ModalY + 20, (Title != NULL) ? Title : L"Edit Number", 1, COLOR_ACCENT);
    CanvasFillRect (&mCanvas, ModalX + 20, ModalY + 62, ModalW - 40, 2, COLOR_BORDER);

    CanvasFillRect (&mCanvas, MinusX, BtnY, BtnW, BtnH, COLOR_BG_ROW_HOVER);
    CanvasDrawBorder (&mCanvas, MinusX, BtnY, BtnW, BtnH, 1, COLOR_BORDER);
    FontDrawString (&mCanvas, MinusX + 30, BtnY + 8, L"-", 1, COLOR_TEXT_PRIMARY);

    CanvasFillRect (&mCanvas, PlusX, BtnY, BtnW, BtnH, COLOR_BG_ROW_HOVER);
    CanvasDrawBorder (&mCanvas, PlusX, BtnY, BtnW, BtnH, 1, COLOR_BORDER);
    FontDrawString (&mCanvas, PlusX + 28, BtnY + 8, L"+", 1, COLOR_TEXT_PRIMARY);

    if ((NumOp->Flags & EFI_IFR_DISPLAY) == EFI_IFR_DISPLAY_UINT_HEX) {
      UnicodeSPrint (ValBuf, sizeof (ValBuf), L"0x%lx", CurVal);
      UnicodeSPrint (RangeBuf, sizeof (RangeBuf), L"Min: 0x%lx   Max: 0x%lx", MinVal, MaxVal);
    } else {
      UnicodeSPrint (ValBuf, sizeof (ValBuf), L"%lu", CurVal);
      UnicodeSPrint (RangeBuf, sizeof (RangeBuf), L"Min: %lu   Max: %lu", MinVal, MaxVal);
    }

    ValW = FontMeasureString (ValBuf, 1);
    FontDrawString (&mCanvas, ModalX + (ModalW - ValW) / 2, BtnY + 8, ValBuf, 1, COLOR_TEXT_PRIMARY);

    CanvasFillRect (&mCanvas, SliderX, SliderY, SliderW, SliderH, COLOR_BG_ROW_HOVER);
    if (FillW > 0) {
      CanvasFillRect (&mCanvas, SliderX, SliderY, FillW, SliderH, COLOR_ACCENT);
    }
    CanvasDrawBorder (&mCanvas, SliderX, SliderY, SliderW, SliderH, 1, COLOR_BORDER);
    CanvasFillRect (&mCanvas, SliderX + FillW - 6, SliderY - 6, 12, SliderH + 12, COLOR_TEXT_PRIMARY);
    FontDrawString (&mCanvas, SliderX, SliderY + 22, RangeBuf, 1, COLOR_TEXT_DIM);

    CanvasFillRect (&mCanvas, ApplyX, ActionY, 160, 44, COLOR_ACCENT);
    FontDrawString (&mCanvas, ApplyX + 46, ActionY + 8, L"Apply", 1, COLOR_TEXT_PRIMARY);

    CanvasFillRect (&mCanvas, CancelX, ActionY, 160, 44, COLOR_BG_ROW_HOVER);
    CanvasDrawBorder (&mCanvas, CancelX, ActionY, 160, 44, 1, COLOR_BORDER);
    FontDrawString (&mCanvas, CancelX + 42, ActionY + 8, L"Cancel", 1, COLOR_TEXT_SECONDARY);

    InputGetCursor (&MouseX, &MouseY);
    CanvasDrawCursor (&mCanvas, MouseX, MouseY);
    CanvasPresent (&mCanvas);

    InputWaitEvent (&Event);
    if ((Event.Type == GuiInputLeft) || (Event.Type == GuiInputDown) || (Event.Type == GuiInputWheelDown)) {
      CurVal = (CurVal >= (MinVal + StepVal)) ? (CurVal - StepVal) : MinVal;
    } else if ((Event.Type == GuiInputRight) || (Event.Type == GuiInputUp) || (Event.Type == GuiInputWheelUp)) {
      CurVal = ((CurVal + StepVal) <= MaxVal) ? (CurVal + StepVal) : MaxVal;
    } else if (Event.Type == GuiInputMouseClick) {
      if ((Event.MouseX < ModalX) || (Event.MouseX >= (ModalX + ModalW)) ||
          (Event.MouseY < ModalY) || (Event.MouseY >= (ModalY + ModalH)) ||
          ((Event.MouseX >= CancelX) && (Event.MouseX < (CancelX + 160)) &&
           (Event.MouseY >= ActionY) && (Event.MouseY < (ActionY + 44))))
      {
        if (Title != NULL) {
          FreePool (Title);
        }
        return FALSE;
      } else if ((Event.MouseX >= MinusX) && (Event.MouseX < (MinusX + BtnW)) &&
                 (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + BtnH)))
      {
        CurVal = (CurVal >= (MinVal + StepVal)) ? (CurVal - StepVal) : MinVal;
      } else if ((Event.MouseX >= PlusX) && (Event.MouseX < (PlusX + BtnW)) &&
                 (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + BtnH)))
      {
        CurVal = ((CurVal + StepVal) <= MaxVal) ? (CurVal + StepVal) : MaxVal;
      } else if ((MaxVal > MinVal) &&
                 (Event.MouseX >= SliderX) && (Event.MouseX <= (SliderX + SliderW)) &&
                 (Event.MouseY >= (SliderY - 12)) && (Event.MouseY <= (SliderY + SliderH + 12)))
      {
        UINT64  Span   = MaxVal - MinVal;
        UINT64  RelX   = (UINT64)(Event.MouseX - SliderX);
        UINT64  Target = MinVal + ((RelX * Span) / (UINT64)SliderW);
        if (StepVal > 1) {
          Target = MinVal + (((Target - MinVal) / StepVal) * StepVal);
        }
        CurVal = (Target > MaxVal) ? MaxVal : Target;
      } else if ((Event.MouseX >= ApplyX) && (Event.MouseX < (ApplyX + 160)) &&
                 (Event.MouseY >= ActionY) && (Event.MouseY < (ActionY + 44)))
      {
        CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
        Uint64ToHiiValue (Stmt->CurrentValue.Type, CurVal, &NewValue->Value);
        if (Title != NULL) {
          FreePool (Title);
        }
        return TRUE;
      }
    } else if (Event.Type == GuiInputEnter) {
      CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
      Uint64ToHiiValue (Stmt->CurrentValue.Type, CurVal, &NewValue->Value);
      if (Title != NULL) {
        FreePool (Title);
      }
      return TRUE;
    } else if ((Event.Type == GuiInputEsc) || (Event.Type == GuiInputBack) || (Event.Type == GuiInputMouseRightClick)) {
      if (Title != NULL) {
        FreePool (Title);
      }
      return FALSE;
    }
  }
}


STATIC
VOID
DrawStringEllipsis (
  IN OUT GUI_CANVAS                     *Canvas,
  IN     INTN                           X,
  IN     INTN                           Y,
  IN     CONST CHAR16                   *Str,
  IN     INTN                           MaxWidth,
  IN     INTN                           Scale,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  CHAR16  Buf[256];
  UINTN   Len;

  if ((Str == NULL) || (MaxWidth <= 0)) {
    return;
  }

  if (FontMeasureString (Str, Scale) <= MaxWidth) {
    FontDrawString (Canvas, X, Y, Str, Scale, Color);
    return;
  }

  UnicodeSPrint (Buf, sizeof (Buf), L"%s", Str);
  Len = StrLen (Buf);
  while (Len > 0) {
    if (Len + 3 < 256) {
      Buf[Len]     = L'.';
      Buf[Len + 1] = L'.';
      Buf[Len + 2] = L'.';
      Buf[Len + 3] = L'\0';
      if (FontMeasureString (Buf, Scale) <= MaxWidth) {
        FontDrawString (Canvas, X, Y, Buf, Scale, Color);
        return;
      }
    }
    Len--;
    Buf[Len] = L'\0';
  }
}

STATIC
BOOLEAN
RunOrderedListModal (
  IN  FORM_DISPLAY_ENGINE_FORM       *FormData,
  IN  FORM_DISPLAY_ENGINE_STATEMENT  *Stmt,
  OUT EFI_HII_VALUE                  *NewValue
  )
{
  EFI_IFR_ORDERED_LIST     *OrderList;
  LIST_ENTRY               *Link;
  DISPLAY_QUESTION_OPTION  *FirstOpt;
  UINT8                    ValType;
  UINT64                   OrderedVals[MAX_ONE_OF_OPTIONS];
  DISPLAY_QUESTION_OPTION  *OrderedOpts[MAX_ONE_OF_OPTIONS];
  UINTN                    ItemCount;
  UINTN                    SelIdx;
  UINTN                    Scroll;
  UINTN                    MaxRows;
  EFI_STRING_ID            PromptId;
  EFI_STRING_ID            HelpId;
  EFI_STRING_ID            TextTwoId;
  EFI_STRING               Title;
  INTN                     ModalW;
  INTN                     ModalH;
  INTN                     ModalX;
  INTN                     ModalY;
  INTN                     ListY;
  INTN                     BtnY;
  INTN                     UpX;
  INTN                     DownX;
  INTN                     ApplyX;
  INTN                     CancelX;
  INTN                     BtnW;
  GUI_INPUT_EVENT          Event;
  INTN                     MouseX;
  INTN                     MouseY;

  if ((Stmt->CurrentValue.Buffer == NULL) || (Stmt->CurrentValue.BufferLen == 0) || IsListEmpty (&Stmt->OptionListHead)) {
    return FALSE;
  }

  OrderList = (EFI_IFR_ORDERED_LIST *)Stmt->OpCode;
  FirstOpt  = DISPLAY_QUESTION_OPTION_FROM_LINK (GetFirstNode (&Stmt->OptionListHead));
  ValType   = FirstOpt->OptionOpCode->Type;
  ItemCount = 0;

  for (UINTN Idx = 0; (Idx < OrderList->MaxContainers) && (ItemCount < MAX_ONE_OF_OPTIONS); Idx++) {
    UINT64  Val = GetArrayData (Stmt->CurrentValue.Buffer, ValType, Idx);
    if (Val == 0) {
      break;
    }
    for (Link = GetFirstNode (&Stmt->OptionListHead);
         !IsNull (&Stmt->OptionListHead, Link);
         Link = GetNextNode (&Stmt->OptionListHead, Link))
    {
      DISPLAY_QUESTION_OPTION  *Opt = DISPLAY_QUESTION_OPTION_FROM_LINK (Link);
      if ((Opt->OptionOpCode != NULL) &&
          (HiiValueToUint64 (Opt->OptionOpCode->Type, &Opt->OptionOpCode->Value) == Val))
      {
        OrderedVals[ItemCount] = Val;
        OrderedOpts[ItemCount] = Opt;
        ItemCount++;
        break;
      }
    }
  }

  if (ItemCount == 0) {
    return FALSE;
  }

  SelIdx  = 0;
  Scroll  = 0;
  MaxRows = (ItemCount > 8) ? 8 : ItemCount;
  ModalW  = 780;
  ModalH  = 86 + (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H) + 84;
  ModalX  = ((INTN)mCanvas.Width - ModalW) / 2;
  ModalY  = ((INTN)mCanvas.Height - ModalH) / 2;
  ListY   = ModalY + 78;
  BtnW    = 150;
  BtnY    = ModalY + ModalH - 64;
  UpX     = ModalX + 24;
  DownX   = UpX + BtnW + 14;
  CancelX = ModalX + ModalW - 24 - BtnW;
  ApplyX  = CancelX - 14 - BtnW;

  GetStatementHeader (Stmt, &PromptId, &HelpId, &TextTwoId);
  Title = HiiGetString (FormData->HiiHandle, PromptId, NULL);

  CanvasFillRectAlpha (&mCanvas, 0, 0, (INTN)mCanvas.Width, (INTN)mCanvas.Height, GUI_RGB (0, 0, 0), 160);

  while (TRUE) {
    UINTN  Idx;
    CanvasFillRect (&mCanvas, ModalX, ModalY, ModalW, ModalH, COLOR_BG_MODAL);
    CanvasDrawBorder (&mCanvas, ModalX, ModalY, ModalW, ModalH, LAYOUT_BORDER_W, COLOR_ACCENT);

    FontDrawString (&mCanvas, ModalX + 24, ModalY + 20, (Title != NULL) ? Title : L"Change Boot Order", 1, COLOR_ACCENT);
    CanvasFillRect (&mCanvas, ModalX + 20, ModalY + 64, ModalW - 40, 2, COLOR_BORDER);

    for (Idx = 0; (Idx < MaxRows) && ((Scroll + Idx) < ItemCount); Idx++) {
      UINTN       CurIdx = Scroll + Idx;
      INTN        RowY   = ListY + (INTN)Idx * LAYOUT_ROW_H;
      EFI_STRING  OptStr = HiiGetString (FormData->HiiHandle, OrderedOpts[CurIdx]->OptionOpCode->Option, NULL);
      CHAR16      LineBuf[192];

      if (CurIdx == SelIdx) {
        CanvasFillRect (&mCanvas, ModalX + 12, RowY, ModalW - 28, LAYOUT_ROW_H - 4, COLOR_BG_ROW_HOVER);
        CanvasFillRect (&mCanvas, ModalX + 12, RowY, LAYOUT_ACCENT_BAR_W, LAYOUT_ROW_H - 4, COLOR_ACCENT);
      }

      UnicodeSPrint (LineBuf, sizeof (LineBuf), L"%u. %s", (UINT32)(CurIdx + 1), (OptStr != NULL) ? OptStr : L"Entry");
      DrawStringEllipsis (
        &mCanvas,
        ModalX + 28,
        RowY + (LAYOUT_ROW_H - 4 - FontLineHeight ()) / 2,
        LineBuf,
        ModalW - 68,
        1,
        (CurIdx == SelIdx) ? COLOR_TEXT_PRIMARY : COLOR_TEXT_SECONDARY
        );
      if (OptStr != NULL) {
        FreePool (OptStr);
      }
    }

    if (ItemCount > MaxRows) {
      INTN  TrackX = ModalX + ModalW - 14;
      INTN  TrackH = (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H);
      INTN  ThumbH = (INTN)(((UINTN)TrackH * MaxRows) / ItemCount);
      INTN  ThumbY;
      if (ThumbH < 24) {
        ThumbH = 24;
      }
      ThumbY = ListY + (INTN)(((UINTN)(TrackH - ThumbH) * Scroll) / (ItemCount - MaxRows));
      CanvasFillRect (&mCanvas, TrackX, ListY, 5, TrackH, COLOR_BG_HEADER);
      CanvasFillRect (&mCanvas, TrackX, ThumbY, 5, ThumbH, COLOR_ACCENT);
    }

    {
      CONST CHAR16  *UpLbl    = L"Up (+)";
      CONST CHAR16  *DownLbl  = L"Down (-)";
      CONST CHAR16  *ApplyLbl = L"Apply";
      CONST CHAR16  *CancLbl  = L"Cancel";
      INTN          TextY     = BtnY + (42 - FontLineHeight ()) / 2;

      CanvasFillRect (&mCanvas, UpX, BtnY, BtnW, 42, COLOR_BG_ROW_HOVER);
      CanvasDrawBorder (&mCanvas, UpX, BtnY, BtnW, 42, 1, COLOR_BORDER);
      FontDrawString (&mCanvas, UpX + (BtnW - FontMeasureString (UpLbl, 1)) / 2, TextY, UpLbl, 1, (SelIdx > 0) ? COLOR_TEXT_PRIMARY : COLOR_TEXT_DIM);

      CanvasFillRect (&mCanvas, DownX, BtnY, BtnW, 42, COLOR_BG_ROW_HOVER);
      CanvasDrawBorder (&mCanvas, DownX, BtnY, BtnW, 42, 1, COLOR_BORDER);
      FontDrawString (&mCanvas, DownX + (BtnW - FontMeasureString (DownLbl, 1)) / 2, TextY, DownLbl, 1, ((SelIdx + 1) < ItemCount) ? COLOR_TEXT_PRIMARY : COLOR_TEXT_DIM);

      CanvasFillRect (&mCanvas, ApplyX, BtnY, BtnW, 42, COLOR_ACCENT);
      FontDrawString (&mCanvas, ApplyX + (BtnW - FontMeasureString (ApplyLbl, 1)) / 2, TextY, ApplyLbl, 1, COLOR_TEXT_PRIMARY);

      CanvasFillRect (&mCanvas, CancelX, BtnY, BtnW, 42, COLOR_BG_ROW_HOVER);
      CanvasDrawBorder (&mCanvas, CancelX, BtnY, BtnW, 42, 1, COLOR_BORDER);
      FontDrawString (&mCanvas, CancelX + (BtnW - FontMeasureString (CancLbl, 1)) / 2, TextY, CancLbl, 1, COLOR_TEXT_SECONDARY);
    }

    InputGetCursor (&MouseX, &MouseY);
    CanvasDrawCursor (&mCanvas, MouseX, MouseY);
    CanvasPresent (&mCanvas);

    InputWaitEvent (&Event);
    if (((Event.Type == GuiInputUp) || (Event.Type == GuiInputWheelUp)) && (SelIdx > 0)) {
      SelIdx--;
      if (SelIdx < Scroll) {
        Scroll = SelIdx;
      }
    } else if (((Event.Type == GuiInputDown) || (Event.Type == GuiInputWheelDown)) && ((SelIdx + 1) < ItemCount)) {
      SelIdx++;
      if (SelIdx >= (Scroll + MaxRows)) {
        Scroll = SelIdx - MaxRows + 1;
      }
    } else if ((Event.Type == GuiInputPlus) && (SelIdx > 0)) {
      UINT64                   TmpV = OrderedVals[SelIdx - 1];
      DISPLAY_QUESTION_OPTION  *TmpO = OrderedOpts[SelIdx - 1];
      OrderedVals[SelIdx - 1] = OrderedVals[SelIdx];
      OrderedOpts[SelIdx - 1] = OrderedOpts[SelIdx];
      OrderedVals[SelIdx]     = TmpV;
      OrderedOpts[SelIdx]     = TmpO;
      SelIdx--;
      if (SelIdx < Scroll) {
        Scroll = SelIdx;
      }
    } else if ((Event.Type == GuiInputMinus) && ((SelIdx + 1) < ItemCount)) {
      UINT64                   TmpV = OrderedVals[SelIdx + 1];
      DISPLAY_QUESTION_OPTION  *TmpO = OrderedOpts[SelIdx + 1];
      OrderedVals[SelIdx + 1] = OrderedVals[SelIdx];
      OrderedOpts[SelIdx + 1] = OrderedOpts[SelIdx];
      OrderedVals[SelIdx]     = TmpV;
      OrderedOpts[SelIdx]     = TmpO;
      SelIdx++;
      if (SelIdx >= (Scroll + MaxRows)) {
        Scroll = SelIdx - MaxRows + 1;
      }
    } else if (Event.Type == GuiInputMouseClick) {
      if ((Event.MouseX < ModalX) || (Event.MouseX >= (ModalX + ModalW)) ||
          (Event.MouseY < ModalY) || (Event.MouseY >= (ModalY + ModalH)) ||
          ((Event.MouseX >= CancelX) && (Event.MouseX < (CancelX + BtnW)) &&
           (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + 42))))
      {
        if (Title != NULL) {
          FreePool (Title);
        }
        return FALSE;
      } else if ((Event.MouseY >= ListY) && (Event.MouseY < (ListY + (INTN)(MaxRows * (UINTN)LAYOUT_ROW_H)))) {
        UINTN  Clicked = (UINTN)((Event.MouseY - ListY) / LAYOUT_ROW_H);
        if ((Scroll + Clicked) < ItemCount) {
          SelIdx = Scroll + Clicked;
        }
      } else if ((Event.MouseX >= UpX) && (Event.MouseX < (UpX + BtnW)) &&
                 (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + 42)) && (SelIdx > 0))
      {
        UINT64                   TmpV = OrderedVals[SelIdx - 1];
        DISPLAY_QUESTION_OPTION  *TmpO = OrderedOpts[SelIdx - 1];
        OrderedVals[SelIdx - 1] = OrderedVals[SelIdx];
        OrderedOpts[SelIdx - 1] = OrderedOpts[SelIdx];
        OrderedVals[SelIdx]     = TmpV;
        OrderedOpts[SelIdx]     = TmpO;
        SelIdx--;
        if (SelIdx < Scroll) {
          Scroll = SelIdx;
        }
      } else if ((Event.MouseX >= DownX) && (Event.MouseX < (DownX + BtnW)) &&
                 (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + 42)) && ((SelIdx + 1) < ItemCount))
      {
        UINT64                   TmpV = OrderedVals[SelIdx + 1];
        DISPLAY_QUESTION_OPTION  *TmpO = OrderedOpts[SelIdx + 1];
        OrderedVals[SelIdx + 1] = OrderedVals[SelIdx];
        OrderedOpts[SelIdx + 1] = OrderedOpts[SelIdx];
        OrderedVals[SelIdx]     = TmpV;
        OrderedOpts[SelIdx]     = TmpO;
        SelIdx++;
        if (SelIdx >= (Scroll + MaxRows)) {
          Scroll = SelIdx - MaxRows + 1;
        }
      } else if ((Event.MouseX >= ApplyX) && (Event.MouseX < (ApplyX + BtnW)) &&
                 (Event.MouseY >= BtnY) && (Event.MouseY < (BtnY + 42)))
      {
        UINT8  *OutBuf = AllocateZeroPool (Stmt->CurrentValue.BufferLen);
        if (OutBuf != NULL) {
          for (Idx = 0; Idx < ItemCount; Idx++) {
            SetArrayData (OutBuf, ValType, Idx, OrderedVals[Idx]);
          }
          if (CompareMem (OutBuf, Stmt->CurrentValue.Buffer, Stmt->CurrentValue.BufferLen) == 0) {
            FreePool (OutBuf);
            if (Title != NULL) {
              FreePool (Title);
            }
            return FALSE;
          }
          CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
          NewValue->Type      = EFI_IFR_TYPE_BUFFER;
          NewValue->Buffer    = OutBuf;
          NewValue->BufferLen = Stmt->CurrentValue.BufferLen;
          if (Title != NULL) {
            FreePool (Title);
          }
          return TRUE;
        }
      }
    } else if (Event.Type == GuiInputEnter) {
      UINT8  *OutBuf = AllocateZeroPool (Stmt->CurrentValue.BufferLen);
      if (OutBuf != NULL) {
        for (Idx = 0; Idx < ItemCount; Idx++) {
          SetArrayData (OutBuf, ValType, Idx, OrderedVals[Idx]);
        }
        if (CompareMem (OutBuf, Stmt->CurrentValue.Buffer, Stmt->CurrentValue.BufferLen) == 0) {
          FreePool (OutBuf);
          if (Title != NULL) {
            FreePool (Title);
          }
          return FALSE;
        }
        CopyMem (NewValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
        NewValue->Type      = EFI_IFR_TYPE_BUFFER;
        NewValue->Buffer    = OutBuf;
        NewValue->BufferLen = Stmt->CurrentValue.BufferLen;
        if (Title != NULL) {
          FreePool (Title);
        }
        return TRUE;
      }
    } else if ((Event.Type == GuiInputEsc) || (Event.Type == GuiInputBack) || (Event.Type == GuiInputMouseRightClick)) {
      if (Title != NULL) {
        FreePool (Title);
      }
      return FALSE;
    }
  }
}


STATIC
UINTN
FindNextSelectable (
  IN FORM_DISPLAY_ENGINE_STATEMENT  **Items,
  IN UINTN                          Count,
  IN UINTN                          FromIdx,
  IN INTN                           Dir
  )
{
  INTN  Idx = (INTN)FromIdx + Dir;

  while ((Idx >= 0) && (Idx < (INTN)Count)) {
    if (IsStatementSelectable (Items[Idx])) {
      return (UINTN)Idx;
    }
    Idx += Dir;
  }

  return FromIdx;
}

STATIC
BOOLEAN
ConfirmDiscardAndExit (
  VOID
  )
{
  CONST CHAR16  *Btns[2] = { L"Discard & Exit", L"Cancel" };
  return RunChoiceModal (
           L"EXIT WITHOUT SAVING",
           L"Discard all unsaved changes and exit UEFI Setup?",
           Btns,
           2,
           0,
           1
           ) == 0;
}

STATIC
BOOLEAN
ConfirmSaveAndExit (
  VOID
  )
{
  CONST CHAR16  *Btns[2] = { L"Save & Exit", L"Cancel" };
  return RunChoiceModal (
           L"SAVE & EXIT",
           L"Save configuration changes and exit?",
           Btns,
           2,
           0,
           1
           ) == 0;
}

EFI_STATUS
GuiRenderForm (
  IN  FORM_DISPLAY_ENGINE_FORM  *FormData,
  OUT USER_INPUT                *UserInputData
  )
{
  EFI_STATUS                     Status;
  LIST_ENTRY                     *Link;
  FORM_DISPLAY_ENGINE_STATEMENT  *Items[MAX_VISIBLE_STATEMENTS];
  UINTN                          ItemCount;
  UINTN                          Selected;
  UINTN                          ScrollOffset;
  UINTN                          MaxVisibleRows;
  CHAR16                         HeaderText[128];
  EFI_STRING                     FormTitle;
  BOOLEAN                        IsRootForm;
  INTN                           MainX;
  INTN                           MainY;
  INTN                           MainW;
  INTN                           MainH;
  INTN                           HelpX;
  INTN                           HelpY;
  INTN                           HelpW;
  INTN                           HelpH;
  INTN                           QBtnW;
  INTN                           QBtnH;
  INTN                           QBtnY;
  INTN                           QBackX;
  INTN                           QDiscX;
  INTN                           QSaveX;
  GUI_INPUT_EVENT                Event;
  INTN                           MouseX;
  INTN                           MouseY;
  UINTN                          Idx;

  ZeroMem (UserInputData, sizeof (USER_INPUT));
  Status = EnsureGuiReady ();
  if (EFI_ERROR (Status)) {
    UserInputData->Action = BROWSER_ACTION_FORM_EXIT;
    return Status;
  }

  FormTitle  = (FormData->FormTitle != 0) ? HiiGetString (FormData->HiiHandle, FormData->FormTitle, NULL) : NULL;
  IsRootForm = (FormTitle != NULL) && WideEqualsTrimmedNoCase (FormTitle, L"Front Page");

  ItemCount = 0;
  Selected  = 0;

  for (Link = GetFirstNode (&FormData->StatementListHead);
       !IsNull (&FormData->StatementListHead, Link) && (ItemCount < MAX_VISIBLE_STATEMENTS);
       Link = GetNextNode (&FormData->StatementListHead, Link))
  {
    FORM_DISPLAY_ENGINE_STATEMENT  *Stmt = FORM_DISPLAY_ENGINE_STATEMENT_FROM_LINK (Link);
    EFI_STRING_ID                  PromptId;
    EFI_STRING_ID                  HelpId;
    EFI_STRING_ID                  TextTwoId;
    EFI_STRING                     PromptStr;
    EFI_STRING                     TextTwoStr;
    BOOLEAN                        Keep;

    if ((Stmt->Attribute & HII_DISPLAY_SUPPRESS) != 0) {
      continue;
    }

    GetStatementHeader (Stmt, &PromptId, &HelpId, &TextTwoId);
    PromptStr  = (PromptId != 0) ? HiiGetString (FormData->HiiHandle, PromptId, NULL) : NULL;
    TextTwoStr = (TextTwoId != 0) ? HiiGetString (FormData->HiiHandle, TextTwoId, NULL) : NULL;
    Keep       = (!IsBlankString (PromptStr) || !IsBlankString (TextTwoStr)) && !IsLegacyBackEntry (PromptStr);

    if (PromptStr != NULL) {
      FreePool (PromptStr);
    }
    if (TextTwoStr != NULL) {
      FreePool (TextTwoStr);
    }

    if (!Keep) {
      continue;
    }

    if (Stmt == FormData->HighLightedStatement) {
      Selected = ItemCount;
    }

    Items[ItemCount++] = Stmt;
  }

  if ((ItemCount > 0) && !IsStatementSelectable (Items[Selected])) {
    for (Idx = 0; Idx < ItemCount; Idx++) {
      if (IsStatementSelectable (Items[Idx])) {
        Selected = Idx;
        break;
      }
    }
  }

  MainX          = LAYOUT_PADDING;
  MainY          = LAYOUT_HEADER_H + LAYOUT_PADDING;
  MainW          = ((INTN)mCanvas.Width * LAYOUT_MAIN_SPLIT) / 100 - LAYOUT_PADDING;
  MainH          = (INTN)mCanvas.Height - LAYOUT_HEADER_H - LAYOUT_FOOTER_H - (LAYOUT_PADDING * 2);
  HelpX          = MainX + MainW + LAYOUT_PADDING;
  HelpY          = MainY;
  HelpW          = (INTN)mCanvas.Width - HelpX - LAYOUT_PADDING;
  HelpH          = MainH;
  MaxVisibleRows = (MainH > LAYOUT_ROW_H) ? (UINTN)((MainH - (LAYOUT_CARD_PAD * 2)) / LAYOUT_ROW_H) : 1;
  ScrollOffset   = (Selected >= MaxVisibleRows) ? (Selected - MaxVisibleRows + 1) : 0;

  QBtnH  = 42;
  QBtnW  = (HelpW - 60) / 3;
  QBtnY  = HelpY + HelpH - 64;
  QBackX = HelpX + 20;
  QDiscX = QBackX + QBtnW + 10;
  QSaveX = QDiscX + QBtnW + 10;

  {
    BOOLEAN  NeedFullRedraw = TRUE;

    while (TRUE) {
      INTN  HeaderTextY;
      INTN  TeleW;

      if (NeedFullRedraw) {
        CanvasClear (&mCanvas, COLOR_BG_MAIN);

        // Header Bar
        CanvasFillRect (&mCanvas, 0, 0, (INTN)mCanvas.Width, LAYOUT_HEADER_H, COLOR_BG_HEADER);
        CanvasFillRect (&mCanvas, 0, LAYOUT_HEADER_H - 3, (INTN)mCanvas.Width, 3, COLOR_ACCENT);
        HeaderTextY = (LAYOUT_HEADER_H - FontLineHeight ()) / 2 - 2;

        FontDrawString (
          &mCanvas,
          LAYOUT_PADDING,
          HeaderTextY,
          (FormTitle != NULL) ? FormTitle : L"UEFI Setup",
          LAYOUT_FONT_SCALE,
          COLOR_TEXT_PRIMARY
          );

        TelemetryFormatHeader (HeaderText, sizeof (HeaderText));
        TeleW = FontMeasureString (HeaderText, LAYOUT_FONT_SCALE);
        FontDrawString (&mCanvas, (INTN)mCanvas.Width - LAYOUT_PADDING - TeleW, HeaderTextY, HeaderText, LAYOUT_FONT_SCALE, COLOR_TEXT_SECONDARY);

        // Main Statements Card
        CanvasFillRect (&mCanvas, MainX, MainY, MainW, MainH, COLOR_BG_CARD);
        CanvasDrawBorder (&mCanvas, MainX, MainY, MainW, MainH, LAYOUT_BORDER_W, COLOR_BORDER);

        if (ItemCount == 0) {
          CONST CHAR16  *EmptyMsg = L"No configurable items on this page. Press Backspace or Right-Click to go back.";
          INTN          MsgW      = FontMeasureString (EmptyMsg, LAYOUT_FONT_SCALE);
          FontDrawString (&mCanvas, MainX + (MainW - MsgW) / 2, MainY + MainH / 2 - FontLineHeight () / 2, EmptyMsg, LAYOUT_FONT_SCALE, COLOR_TEXT_DIM);
        }

        for (Idx = 0; (Idx < MaxVisibleRows) && ((ScrollOffset + Idx) < ItemCount); Idx++) {
          UINTN                          CurIdx     = ScrollOffset + Idx;
          INTN                           RowY       = MainY + LAYOUT_CARD_PAD + (INTN)Idx * LAYOUT_ROW_H;
          INTN                           TxtY       = RowY + (LAYOUT_ROW_H - 4 - FontLineHeight ()) / 2;
          EFI_STRING_ID                  PromptId;
          EFI_STRING_ID                  HelpId;
          EFI_STRING_ID                  TextTwoId;
          EFI_STRING                     Prompt;
          CHAR16                         ValBuf[128];
          BOOLEAN                        ValAccent;
          BOOLEAN                        Selectable;
          BOOLEAN                        IsSubtitle;
          EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TxtCol;

          GetStatementHeader (Items[CurIdx], &PromptId, &HelpId, &TextTwoId);
          Prompt     = (PromptId != 0) ? HiiGetString (FormData->HiiHandle, PromptId, NULL) : NULL;
          Selectable = IsStatementSelectable (Items[CurIdx]);
          IsSubtitle = (Items[CurIdx]->OpCode->OpCode == EFI_IFR_SUBTITLE_OP);

          if ((CurIdx == Selected) && Selectable) {
            CanvasFillRect (&mCanvas, MainX + 8, RowY, MainW - 24, LAYOUT_ROW_H - 4, COLOR_BG_ROW_HOVER);
            CanvasFillRect (&mCanvas, MainX + 8, RowY, LAYOUT_ACCENT_BAR_W, LAYOUT_ROW_H - 4, COLOR_ACCENT);
          }

          if ((Items[CurIdx]->Attribute & HII_DISPLAY_GRAYOUT) != 0) {
            TxtCol = COLOR_TEXT_DIM;
          } else if (IsSubtitle) {
            TxtCol = COLOR_ACCENT;
          } else if (!Selectable) {
            TxtCol = COLOR_TEXT_SECONDARY;
          } else {
            TxtCol = COLOR_TEXT_PRIMARY;
          }

          {
            INTN  ValW         = 0;
            INTN  RightReserve = 36;
            INTN  MaxPromptW;

            ValBuf[0] = L'\0';
            ValAccent = FALSE;
            if (Items[CurIdx]->OpCode->OpCode == EFI_IFR_CHECKBOX_OP) {
              RightReserve = 28 + 54 + 20;
            } else {
              FormatStatementValue (FormData, Items[CurIdx], ValBuf, sizeof (ValBuf), &ValAccent);
              if (ValBuf[0] != L'\0') {
                ValW         = FontMeasureString (ValBuf, LAYOUT_FONT_SCALE);
                RightReserve = 28 + ValW + 20;
              }
            }

            MaxPromptW = MainW - 28 - RightReserve;
            if (Prompt != NULL) {
              DrawStringEllipsis (&mCanvas, MainX + 28, TxtY, Prompt, MaxPromptW, LAYOUT_FONT_SCALE, TxtCol);
              FreePool (Prompt);
            }

            if (IsSubtitle) {
              CanvasFillRect (&mCanvas, MainX + 28, RowY + LAYOUT_ROW_H - 8, MainW - 56, 1, COLOR_BORDER);
            }

            if (Items[CurIdx]->OpCode->OpCode == EFI_IFR_CHECKBOX_OP) {
              CanvasDrawToggleSwitch (
                &mCanvas,
                MainX + MainW - 28 - 54,
                RowY + (LAYOUT_ROW_H - 4 - 26) / 2,
                54,
                26,
                (Items[CurIdx]->CurrentValue.Value.b != FALSE)
                );
            } else if (ValBuf[0] != L'\0') {
              FontDrawString (
                &mCanvas,
                MainX + MainW - 28 - ValW,
                TxtY,
                ValBuf,
                LAYOUT_FONT_SCALE,
                ValAccent ? COLOR_ACCENT : COLOR_TEXT_SECONDARY
                );
            }
          }
        }

        // Scrollbar when form exceeds visible rows
        if (ItemCount > MaxVisibleRows) {
          INTN  TrackX = MainX + MainW - 12;
          INTN  TrackY = MainY + LAYOUT_CARD_PAD;
          INTN  TrackH = MainH - (LAYOUT_CARD_PAD * 2);
          INTN  ThumbH = (INTN)(((UINTN)TrackH * MaxVisibleRows) / ItemCount);
          INTN  ThumbY;
          if (ThumbH < 28) {
            ThumbH = 28;
          }
          ThumbY = TrackY + (INTN)(((UINTN)(TrackH - ThumbH) * ScrollOffset) / (ItemCount - MaxVisibleRows));
          CanvasFillRect (&mCanvas, TrackX, TrackY, 6, TrackH, COLOR_BG_HEADER);
          CanvasFillRect (&mCanvas, TrackX, ThumbY, 6, ThumbH, COLOR_ACCENT);
        }

        // Right Help & Quick Actions Panel
        CanvasFillRect (&mCanvas, HelpX, HelpY, HelpW, HelpH, COLOR_BG_CARD);
        CanvasDrawBorder (&mCanvas, HelpX, HelpY, HelpW, HelpH, LAYOUT_BORDER_W, COLOR_BORDER);
        FontDrawString (&mCanvas, HelpX + 20, HelpY + 18, L"HELP / INFO", LAYOUT_FONT_SCALE, COLOR_ACCENT);
        CanvasFillRect (&mCanvas, HelpX + 20, HelpY + 56, HelpW - 40, 2, COLOR_BORDER);

        if (ItemCount > 0) {
          EFI_STRING_ID  SelPromptId;
          EFI_STRING_ID  SelHelpId;
          EFI_STRING_ID  SelTextTwoId;
          GetStatementHeader (Items[Selected], &SelPromptId, &SelHelpId, &SelTextTwoId);
          if (SelHelpId != 0) {
            EFI_STRING  HelpStr = HiiGetString (FormData->HiiHandle, SelHelpId, NULL);
            if (HelpStr != NULL) {
              FontDrawStringWrapped (&mCanvas, HelpX + 20, HelpY + 76, HelpW - 40, HelpStr, LAYOUT_FONT_SCALE, COLOR_TEXT_SECONDARY);
              FreePool (HelpStr);
            }
          }
        }

        CanvasFillRect (&mCanvas, HelpX + 20, QBtnY - 18, HelpW - 40, 1, COLOR_BORDER);

        // Quick Action Buttons in Right Panel
        {
          CONST CHAR16  *BackLbl = L"Back (Bksp)";
          CONST CHAR16  *DiscLbl = L"Discard (Esc)";
          CONST CHAR16  *SaveLbl = L"Save (F10)";
          INTN          BackW    = FontMeasureString (BackLbl, 1);
          INTN          DiscW    = FontMeasureString (DiscLbl, 1);
          INTN          SaveW    = FontMeasureString (SaveLbl, 1);

          CanvasFillRect (&mCanvas, QBackX, QBtnY, QBtnW, QBtnH, COLOR_BG_ROW_HOVER);
          CanvasDrawBorder (&mCanvas, QBackX, QBtnY, QBtnW, QBtnH, 1, COLOR_BORDER);
          FontDrawString (&mCanvas, QBackX + (QBtnW - BackW) / 2, QBtnY + (QBtnH - FontLineHeight ()) / 2, BackLbl, 1, IsRootForm ? COLOR_TEXT_DIM : COLOR_TEXT_PRIMARY);

          CanvasFillRect (&mCanvas, QDiscX, QBtnY, QBtnW, QBtnH, COLOR_BG_ROW_HOVER);
          CanvasDrawBorder (&mCanvas, QDiscX, QBtnY, QBtnW, QBtnH, 1, COLOR_BORDER);
          FontDrawString (&mCanvas, QDiscX + (QBtnW - DiscW) / 2, QBtnY + (QBtnH - FontLineHeight ()) / 2, DiscLbl, 1, COLOR_TEXT_PRIMARY);

          CanvasFillRect (&mCanvas, QSaveX, QBtnY, QBtnW, QBtnH, COLOR_ACCENT);
          FontDrawString (&mCanvas, QSaveX + (QBtnW - SaveW) / 2, QBtnY + (QBtnH - FontLineHeight ()) / 2, SaveLbl, 1, COLOR_TEXT_PRIMARY);
        }

        // Footer Keybind Bar
        CanvasFillRect (&mCanvas, 0, (INTN)mCanvas.Height - LAYOUT_FOOTER_H, (INTN)mCanvas.Width, LAYOUT_FOOTER_H, COLOR_BG_FOOTER);
        CanvasFillRect (&mCanvas, 0, (INTN)mCanvas.Height - LAYOUT_FOOTER_H, (INTN)mCanvas.Width, 2, COLOR_BORDER);
        FontDrawString (
          &mCanvas,
          LAYOUT_PADDING,
          (INTN)mCanvas.Height - LAYOUT_FOOTER_H + (LAYOUT_FOOTER_H - FontLineHeight ()) / 2 - 2,
          L"Up/Down: Navigate   Enter/Click: Open/Edit   Bksp/Right-Click: Back   Esc: Discard & Exit   F10: Save & Exit",
          LAYOUT_FONT_SCALE,
          COLOR_TEXT_SECONDARY
          );

        InputGetCursor (&MouseX, &MouseY);
        CanvasDrawCursor (&mCanvas, MouseX, MouseY);
        CanvasPresent (&mCanvas);
        NeedFullRedraw = FALSE;
      }

      InputWaitEvent (&Event);
      if ((Event.Type == GuiInputUp) || (Event.Type == GuiInputWheelUp)) {
        UINTN  NewSel = FindNextSelectable (Items, ItemCount, Selected, -1);
        if (NewSel != Selected) {
          Selected = NewSel;
          if (Selected < ScrollOffset) {
            ScrollOffset = Selected;
          }
          NeedFullRedraw = TRUE;
        }
      } else if ((Event.Type == GuiInputDown) || (Event.Type == GuiInputWheelDown)) {
        UINTN  NewSel = FindNextSelectable (Items, ItemCount, Selected, 1);
        if (NewSel != Selected) {
          Selected = NewSel;
          if (Selected >= (ScrollOffset + MaxVisibleRows)) {
            ScrollOffset = Selected - MaxVisibleRows + 1;
          }
          NeedFullRedraw = TRUE;
        }
      } else if (Event.Type == GuiInputPageUp) {
        UINTN  Target = (Selected >= MaxVisibleRows) ? (Selected - MaxVisibleRows) : 0;
        while ((Target < Selected) && !IsStatementSelectable (Items[Target])) {
          Target++;
        }
        if ((Target != Selected) && IsStatementSelectable (Items[Target])) {
          Selected = Target;
          if (Selected < ScrollOffset) {
            ScrollOffset = Selected;
          }
          NeedFullRedraw = TRUE;
        }
      } else if (Event.Type == GuiInputPageDown) {
        UINTN  Target = ((Selected + MaxVisibleRows) < ItemCount) ? (Selected + MaxVisibleRows) : (ItemCount > 0 ? ItemCount - 1 : 0);
        while ((Target > Selected) && !IsStatementSelectable (Items[Target])) {
          Target--;
        }
        if ((Target != Selected) && IsStatementSelectable (Items[Target])) {
          Selected = Target;
          if (Selected >= (ScrollOffset + MaxVisibleRows)) {
            ScrollOffset = Selected - MaxVisibleRows + 1;
          }
          NeedFullRedraw = TRUE;
        }
      } else if (Event.Type == GuiInputMouseMove) {
        UINTN  NewSel = Selected;
        if ((Event.MouseX >= MainX) && (Event.MouseX < (MainX + MainW)) &&
            (Event.MouseY >= (MainY + LAYOUT_CARD_PAD)) &&
            (Event.MouseY < (MainY + LAYOUT_CARD_PAD + (INTN)(MaxVisibleRows * (UINTN)LAYOUT_ROW_H))))
        {
          UINTN  HoverRow = (UINTN)((Event.MouseY - (MainY + LAYOUT_CARD_PAD)) / LAYOUT_ROW_H);
          if (((ScrollOffset + HoverRow) < ItemCount) && IsStatementSelectable (Items[ScrollOffset + HoverRow])) {
            NewSel = ScrollOffset + HoverRow;
          }
        }

        if (NewSel != Selected) {
          Selected       = NewSel;
          NeedFullRedraw = TRUE;
        } else {
          CanvasDrawCursorFast (&mCanvas, Event.MouseX, Event.MouseY);
        }
      } else if ((Event.Type == GuiInputEnter) || (Event.Type == GuiInputMouseClick)) {
        if (Event.Type == GuiInputMouseClick) {
          // Check Right-Panel Quick Action Buttons first
          if ((Event.MouseY >= QBtnY) && (Event.MouseY < (QBtnY + QBtnH))) {
            if (!IsRootForm && (Event.MouseX >= QBackX) && (Event.MouseX < (QBackX + QBtnW))) {
              if (FormTitle != NULL) {
                FreePool (FormTitle);
              }
              UserInputData->Action = BROWSER_ACTION_FORM_EXIT;
              return EFI_SUCCESS;
            }
            if ((Event.MouseX >= QDiscX) && (Event.MouseX < (QDiscX + QBtnW))) {
              if (ConfirmDiscardAndExit ()) {
                if (FormTitle != NULL) {
                  FreePool (FormTitle);
                }
                UserInputData->Action = BROWSER_ACTION_EXIT;
                return EFI_SUCCESS;
              }
              NeedFullRedraw = TRUE;
              continue;
            }
            if ((Event.MouseX >= QSaveX) && (Event.MouseX < (QSaveX + QBtnW))) {
              if (ConfirmSaveAndExit ()) {
                if (FormTitle != NULL) {
                  FreePool (FormTitle);
                }
                UserInputData->Action = BROWSER_ACTION_SUBMIT | BROWSER_ACTION_EXIT;
                return EFI_SUCCESS;
              }
              NeedFullRedraw = TRUE;
              continue;
            }
          }

          if ((Event.MouseX < MainX) || (Event.MouseX >= (MainX + MainW)) ||
              (Event.MouseY < (MainY + LAYOUT_CARD_PAD)) ||
              (Event.MouseY >= (MainY + LAYOUT_CARD_PAD + (INTN)(MaxVisibleRows * (UINTN)LAYOUT_ROW_H))))
          {
            continue;
          }

          {
            UINTN  ClickRow = (UINTN)((Event.MouseY - (MainY + LAYOUT_CARD_PAD)) / LAYOUT_ROW_H);
            if (((ScrollOffset + ClickRow) >= ItemCount) || !IsStatementSelectable (Items[ScrollOffset + ClickRow])) {
              continue;
            }
            Selected = ScrollOffset + ClickRow;
          }
        }

        if ((ItemCount > 0) && IsStatementSelectable (Items[Selected])) {
          FORM_DISPLAY_ENGINE_STATEMENT  *Stmt = Items[Selected];
          UINT8                          Op    = Stmt->OpCode->OpCode;

          if ((Stmt->Attribute & (HII_DISPLAY_GRAYOUT | HII_DISPLAY_READONLY | HII_DISPLAY_LOCK)) != 0) {
            continue;
          }

          if (Op == EFI_IFR_CHECKBOX_OP) {
            if (FormTitle != NULL) {
              FreePool (FormTitle);
            }
            UserInputData->SelectedStatement = Stmt;
            CopyMem (&UserInputData->InputValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
            UserInputData->InputValue.Value.b = !Stmt->CurrentValue.Value.b;
            return EFI_SUCCESS;
          }

          if (Op == EFI_IFR_ONE_OF_OP) {
            EFI_HII_VALUE  Chosen;
            if (RunOneOfModal (FormData, Stmt, &Chosen)) {
              if (FormTitle != NULL) {
                FreePool (FormTitle);
              }
              UserInputData->SelectedStatement = Stmt;
              CopyMem (&UserInputData->InputValue, &Chosen, sizeof (EFI_HII_VALUE));
              return EFI_SUCCESS;
            }
            NeedFullRedraw = TRUE;
            continue;
          }

          if (Op == EFI_IFR_ORDERED_LIST_OP) {
            EFI_HII_VALUE  Chosen;
            if (RunOrderedListModal (FormData, Stmt, &Chosen)) {
              if (FormTitle != NULL) {
                FreePool (FormTitle);
              }
              UserInputData->SelectedStatement = Stmt;
              CopyMem (&UserInputData->InputValue, &Chosen, sizeof (EFI_HII_VALUE));
              return EFI_SUCCESS;
            }
            NeedFullRedraw = TRUE;
            continue;
          }

          if (Op == EFI_IFR_NUMERIC_OP) {
            EFI_HII_VALUE  Chosen;
            if (RunNumericModal (FormData, Stmt, &Chosen)) {
              if (FormTitle != NULL) {
                FreePool (FormTitle);
              }
              UserInputData->SelectedStatement = Stmt;
              CopyMem (&UserInputData->InputValue, &Chosen, sizeof (EFI_HII_VALUE));
              return EFI_SUCCESS;
            }
            NeedFullRedraw = TRUE;
            continue;
          }

          if (FormTitle != NULL) {
            FreePool (FormTitle);
          }
          UserInputData->SelectedStatement = Stmt;
          CopyMem (&UserInputData->InputValue, &Stmt->CurrentValue, sizeof (EFI_HII_VALUE));
          return EFI_SUCCESS;
        }
      } else if ((Event.Type == GuiInputBack) || (Event.Type == GuiInputMouseRightClick)) {
        if (!IsRootForm) {
          if (FormTitle != NULL) {
            FreePool (FormTitle);
          }
          UserInputData->Action = BROWSER_ACTION_FORM_EXIT;
          return EFI_SUCCESS;
        }
      } else if (Event.Type == GuiInputEsc) {
        if (ConfirmDiscardAndExit ()) {
          if (FormTitle != NULL) {
            FreePool (FormTitle);
          }
          UserInputData->Action = BROWSER_ACTION_EXIT;
          return EFI_SUCCESS;
        }
        NeedFullRedraw = TRUE;
      } else if (Event.Type == GuiInputF10) {
        if (ConfirmSaveAndExit ()) {
          if (FormTitle != NULL) {
            FreePool (FormTitle);
          }
          UserInputData->Action = BROWSER_ACTION_SUBMIT | BROWSER_ACTION_EXIT;
          return EFI_SUCCESS;
        }
        NeedFullRedraw = TRUE;
      }
    }
  }
}

VOID
GuiExitDisplay (
  VOID
  )
{
  if (mCanvasReady) {
    CanvasClear (&mCanvas, GUI_RGB (0, 0, 0));
    CanvasPresent (&mCanvas);
    CanvasFree (&mCanvas);
    mCanvasReady = FALSE;
  }
}

UINTN
GuiConfirmDataChange (
  VOID
  )
{
  CONST CHAR16  *Btns[3] = { L"Save", L"Discard", L"Cancel" };
  UINTN         Choice;

  if (EFI_ERROR (EnsureGuiReady ())) {
    return BROWSER_ACTION_SUBMIT;
  }

  Choice = RunChoiceModal (
             L"UNSAVED CHANGES",
             L"Configuration has changed. Save changes before leaving this menu?",
             Btns,
             3,
             0,
             2
             );
  if (Choice == 0) {
    return BROWSER_ACTION_SUBMIT;
  }
  if (Choice == 1) {
    return BROWSER_ACTION_DISCARD;
  }

  return BROWSER_ACTION_NONE;
}

EFI_STATUS
GuiCreatePopup (
  IN  EFI_HII_POPUP_STYLE      PopupStyle,
  IN  EFI_HII_POPUP_TYPE       PopupType,
  IN  EFI_HII_HANDLE           HiiHandle,
  IN  EFI_STRING_ID            Message,
  OUT EFI_HII_POPUP_SELECTION  *UserSelection OPTIONAL
  )
{
  EFI_STRING    MsgStr;
  CONST CHAR16  *OkBtns[1]  = { L"OK" };
  CONST CHAR16  *YnBtns[2]  = { L"Yes", L"No" };
  UINTN         Choice;

  (VOID)PopupStyle;
  if (EFI_ERROR (EnsureGuiReady ())) {
    if (UserSelection != NULL) {
      *UserSelection = EfiHiiPopupSelectionYes;
    }
    return EFI_SUCCESS;
  }

  MsgStr = (Message != 0) ? HiiGetString (HiiHandle, Message, NULL) : NULL;

  if (PopupType == EfiHiiPopupTypeOk) {
    RunChoiceModal (L"NOTICE", MsgStr, OkBtns, 1, 0, 0);
    if (UserSelection != NULL) {
      *UserSelection = EfiHiiPopupSelectionOk;
    }
  } else {
    Choice = RunChoiceModal (L"CONFIRMATION", MsgStr, YnBtns, 2, 0, 1);
    if (UserSelection != NULL) {
      *UserSelection = (Choice == 0) ? EfiHiiPopupSelectionYes : EfiHiiPopupSelectionNo;
    }
  }

  if (MsgStr != NULL) {
    FreePool (MsgStr);
  }

  return EFI_SUCCESS;
}
