/** @file
  Unified keyboard + SimplePointer + AbsolutePointer polling loop.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Input.h"
#include <Protocol/SimplePointer.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/UsbIo.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>

STATIC EFI_SIMPLE_POINTER_PROTOCOL    *mSimplePtr    = NULL;
STATIC EFI_ABSOLUTE_POINTER_PROTOCOL  *mAbsPtr       = NULL;
STATIC INTN                           mMouseX        = 0;
STATIC INTN                           mMouseY        = 0;
STATIC INTN                           mScreenW       = 1920;
STATIC INTN                           mScreenH       = 1080;
STATIC INT64                          mAccX          = 0;
STATIC INT64                          mAccY          = 0;
STATIC BOOLEAN                        mPrevLeftBtn   = FALSE;
STATIC BOOLEAN                        mPrevRightBtn  = FALSE;
STATIC BOOLEAN                        mPrevAbsTouch  = FALSE;
STATIC BOOLEAN                        mPrevAbsAlt    = FALSE;
STATIC UINTN                          mProbeCounter  = 0;

STATIC
VOID
ProbePointers (
  VOID
  )
{
  UINTN       HandleCount;
  EFI_HANDLE  *HandleBuffer;
  EFI_STATUS  Status;

  HandleCount  = 0;
  HandleBuffer = NULL;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &HandleCount, &HandleBuffer);
  if (!EFI_ERROR (Status) && (HandleBuffer != NULL)) {
    for (UINTN Idx = 0; Idx < HandleCount; Idx++) {
      gBS->ConnectController (HandleBuffer[Idx], NULL, NULL, TRUE);
    }
    FreePool (HandleBuffer);
  }

  if (mSimplePtr == NULL) {
    if (gST->ConsoleInHandle != NULL) {
      gBS->HandleProtocol (gST->ConsoleInHandle, &gEfiSimplePointerProtocolGuid, (VOID **)&mSimplePtr);
    }
    if (mSimplePtr == NULL) {
      gBS->LocateProtocol (&gEfiSimplePointerProtocolGuid, NULL, (VOID **)&mSimplePtr);
    }
  }

  if (mAbsPtr == NULL) {
    if (gST->ConsoleInHandle != NULL) {
      gBS->HandleProtocol (gST->ConsoleInHandle, &gEfiAbsolutePointerProtocolGuid, (VOID **)&mAbsPtr);
    }
    if (mAbsPtr == NULL) {
      gBS->LocateProtocol (&gEfiAbsolutePointerProtocolGuid, NULL, (VOID **)&mAbsPtr);
    }
  }
}

STATIC
VOID
ClampCursor (
  VOID
  )
{
  if (mMouseX < 0) {
    mMouseX = 0;
  }
  if (mMouseY < 0) {
    mMouseY = 0;
  }
  if (mMouseX >= mScreenW) {
    mMouseX = mScreenW - 1;
  }
  if (mMouseY >= mScreenH) {
    mMouseY = mScreenH - 1;
  }
}

VOID
InputInit (
  IN UINTN  ScreenWidth,
  IN UINTN  ScreenHeight
  )
{
  mScreenW   = (INTN)ScreenWidth;
  mScreenH   = (INTN)ScreenHeight;
  mMouseX    = mScreenW / 2;
  mMouseY    = mScreenH / 2;
  mAccX      = 0;
  mAccY      = 0;
  mSimplePtr = NULL;
  mAbsPtr    = NULL;
  ProbePointers ();
}

VOID
InputGetCursor (
  OUT INTN  *MouseX,
  OUT INTN  *MouseY
  )
{
  *MouseX = mMouseX;
  *MouseY = mMouseY;
}

VOID
InputWaitEvent (
  OUT GUI_INPUT_EVENT  *Event
  )
{
  EFI_INPUT_KEY               Key;
  EFI_SIMPLE_POINTER_STATE    PtrState;
  EFI_ABSOLUTE_POINTER_STATE  AbsState;
  EFI_STATUS                  Status;

  Event->Type   = GuiInputNone;
  Event->MouseX = mMouseX;
  Event->MouseY = mMouseY;

  while (TRUE) {
    if (gST->ConIn != NULL) {
      Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
      if (!EFI_ERROR (Status)) {
        if (Key.ScanCode == SCAN_UP) {
          Event->Type = GuiInputUp;
          return;
        } else if (Key.ScanCode == SCAN_DOWN) {
          Event->Type = GuiInputDown;
          return;
        } else if (Key.ScanCode == SCAN_LEFT) {
          Event->Type = GuiInputLeft;
          return;
        } else if (Key.ScanCode == SCAN_RIGHT) {
          Event->Type = GuiInputRight;
          return;
        } else if (Key.ScanCode == SCAN_PAGE_UP) {
          Event->Type = GuiInputPageUp;
          return;
        } else if (Key.ScanCode == SCAN_PAGE_DOWN) {
          Event->Type = GuiInputPageDown;
          return;
        } else if (Key.ScanCode == SCAN_ESC) {
          Event->Type = GuiInputEsc;
          return;
        } else if (Key.ScanCode == SCAN_F10) {
          Event->Type = GuiInputF10;
          return;
        } else if ((Key.UnicodeChar == CHAR_BACKSPACE) || (Key.UnicodeChar == 0x007F)) {
          Event->Type = GuiInputBack;
          return;
        } else if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.UnicodeChar == L' ')) {
          Event->Type = GuiInputEnter;
          return;
        } else if ((Key.UnicodeChar == L'+') || (Key.UnicodeChar == L'=')) {
          Event->Type = GuiInputPlus;
          return;
        } else if ((Key.UnicodeChar == L'-') || (Key.UnicodeChar == L'_')) {
          Event->Type = GuiInputMinus;
          return;
        }
      }
    }

    if ((mSimplePtr == NULL) || (mAbsPtr == NULL)) {
      mProbeCounter++;
      if (mProbeCounter >= 100) {
        mProbeCounter = 0;
        ProbePointers ();
      }
    }

    if (mSimplePtr != NULL) {
      Status = mSimplePtr->GetState (mSimplePtr, &PtrState);
      if (!EFI_ERROR (Status)) {
        INT64    ResX;
        INT64    ResY;
        INTN     Dx;
        INTN     Dy;
        BOOLEAN  Moved;
        BOOLEAN  LeftClick;
        BOOLEAN  RightClick;

        ResX = ((mSimplePtr->Mode != NULL) && (mSimplePtr->Mode->ResolutionX > 0))
               ? (INT64)mSimplePtr->Mode->ResolutionX
               : 4;
        ResY = ((mSimplePtr->Mode != NULL) && (mSimplePtr->Mode->ResolutionY > 0))
               ? (INT64)mSimplePtr->Mode->ResolutionY
               : 4;

        mAccX += (INT64)PtrState.RelativeMovementX * 16;
        mAccY += (INT64)PtrState.RelativeMovementY * 16;
        Dx     = (INTN)(mAccX / ResX);
        Dy     = (INTN)(mAccY / ResY);
        mAccX %= ResX;
        mAccY %= ResY;

        Moved = (Dx != 0) || (Dy != 0);
        mMouseX += Dx;
        mMouseY += Dy;
        ClampCursor ();

        Event->MouseX = mMouseX;
        Event->MouseY = mMouseY;

        LeftClick  = PtrState.LeftButton && !mPrevLeftBtn;
        RightClick = PtrState.RightButton && !mPrevRightBtn;
        mPrevLeftBtn  = PtrState.LeftButton;
        mPrevRightBtn = PtrState.RightButton;

        if (LeftClick) {
          Event->Type = GuiInputMouseClick;
          return;
        }
        if (RightClick) {
          Event->Type = GuiInputMouseRightClick;
          return;
        }
        if (PtrState.RelativeMovementZ > 0) {
          Event->Type = GuiInputWheelUp;
          return;
        }
        if (PtrState.RelativeMovementZ < 0) {
          Event->Type = GuiInputWheelDown;
          return;
        }
        if (Moved) {
          Event->Type = GuiInputMouseMove;
          return;
        }
      }
    }

    if (mAbsPtr != NULL) {
      Status = mAbsPtr->GetState (mAbsPtr, &AbsState);
      if (!EFI_ERROR (Status) && (mAbsPtr->Mode != NULL)) {
        UINT64   SpanX = mAbsPtr->Mode->AbsoluteMaxX - mAbsPtr->Mode->AbsoluteMinX;
        UINT64   SpanY = mAbsPtr->Mode->AbsoluteMaxY - mAbsPtr->Mode->AbsoluteMinY;
        BOOLEAN  Touch = (AbsState.ActiveButtons & EFI_ABSP_TouchActive) != 0;
        BOOLEAN  Alt   = (AbsState.ActiveButtons & 0x02) != 0;
        BOOLEAN  Moved = FALSE;

        if ((SpanX > 0) && (SpanY > 0)) {
          INTN  NewX = (INTN)(((AbsState.CurrentX - mAbsPtr->Mode->AbsoluteMinX) * (UINT64)(mScreenW - 1)) / SpanX);
          INTN  NewY = (INTN)(((AbsState.CurrentY - mAbsPtr->Mode->AbsoluteMinY) * (UINT64)(mScreenH - 1)) / SpanY);
          if ((NewX != mMouseX) || (NewY != mMouseY)) {
            mMouseX = NewX;
            mMouseY = NewY;
            ClampCursor ();
            Moved = TRUE;
          }
        }

        Event->MouseX = mMouseX;
        Event->MouseY = mMouseY;

        if (Touch && !mPrevAbsTouch) {
          mPrevAbsTouch = TRUE;
          Event->Type   = GuiInputMouseClick;
          return;
        }
        if (Alt && !mPrevAbsAlt) {
          mPrevAbsAlt = TRUE;
          Event->Type = GuiInputMouseRightClick;
          return;
        }

        mPrevAbsTouch = Touch;
        mPrevAbsAlt   = Alt;
        if (Moved) {
          Event->Type = GuiInputMouseMove;
          return;
        }
      }
    }

    gBS->Stall (10000);
  }
}
