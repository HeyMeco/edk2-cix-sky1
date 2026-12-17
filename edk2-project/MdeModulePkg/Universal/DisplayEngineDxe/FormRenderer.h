/** @file
  HII Form Renderer using Canvas, Font, Input, and Telemetry modules.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef GUI_FORM_RENDERER_H_
#define GUI_FORM_RENDERER_H_

#include <Uefi.h>
#include <Protocol/DisplayProtocol.h>
#include <Protocol/HiiPopup.h>

EFI_STATUS
GuiRenderForm (
  IN  FORM_DISPLAY_ENGINE_FORM  *FormData,
  OUT USER_INPUT                *UserInputData
  );

VOID
GuiExitDisplay (
  VOID
  );

UINTN
GuiConfirmDataChange (
  VOID
  );

EFI_STATUS
GuiCreatePopup (
  IN  EFI_HII_POPUP_STYLE      PopupStyle,
  IN  EFI_HII_POPUP_TYPE       PopupType,
  IN  EFI_HII_HANDLE           HiiHandle,
  IN  EFI_STRING_ID            Message,
  OUT EFI_HII_POPUP_SELECTION  *UserSelection OPTIONAL
  );

#endif
