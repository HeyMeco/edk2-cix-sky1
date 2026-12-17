/** @file
  Unified keyboard + SimplePointer + AbsolutePointer input layer.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef GUI_INPUT_H_
#define GUI_INPUT_H_

#include <Uefi.h>

typedef enum {
  GuiInputNone = 0,
  GuiInputUp,
  GuiInputDown,
  GuiInputLeft,
  GuiInputRight,
  GuiInputPageUp,
  GuiInputPageDown,
  GuiInputEnter,
  GuiInputBack,
  GuiInputEsc,
  GuiInputF10,
  GuiInputMouseMove,
  GuiInputMouseClick,
  GuiInputMouseRightClick,
  GuiInputWheelUp,
  GuiInputWheelDown,
  GuiInputPlus,
  GuiInputMinus
} GUI_INPUT_TYPE;

typedef struct {
  GUI_INPUT_TYPE  Type;
  INTN            MouseX;
  INTN            MouseY;
} GUI_INPUT_EVENT;

VOID
InputInit (
  IN UINTN  ScreenWidth,
  IN UINTN  ScreenHeight
  );

VOID
InputGetCursor (
  OUT INTN  *MouseX,
  OUT INTN  *MouseY
  );

VOID
InputWaitEvent (
  OUT GUI_INPUT_EVENT  *Event
  );

#endif
