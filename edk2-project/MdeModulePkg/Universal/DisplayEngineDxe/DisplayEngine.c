/** @file
  EDK2 Entry Point & Protocol Binding for Modular GUI Display Engine.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "FormRenderer.h"
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>

STATIC EFI_HANDLE  mDriverHandle = NULL;

STATIC
EFI_STATUS
EFIAPI
ProtocolFormDisplay (
  IN  FORM_DISPLAY_ENGINE_FORM  *FormData,
  OUT USER_INPUT                *UserInputData
  )
{
  return GuiRenderForm (FormData, UserInputData);
}

STATIC
VOID
EFIAPI
ProtocolExitDisplay (
  VOID
  )
{
  GuiExitDisplay ();
}

STATIC
UINTN
EFIAPI
ProtocolConfirmDataChange (
  VOID
  )
{
  return GuiConfirmDataChange ();
}

STATIC
EFI_STATUS
EFIAPI
ProtocolCreatePopup (
  IN  EFI_HII_POPUP_PROTOCOL   *This,
  IN  EFI_HII_POPUP_STYLE      PopupStyle,
  IN  EFI_HII_POPUP_TYPE       PopupType,
  IN  EFI_HII_HANDLE           HiiHandle,
  IN  EFI_STRING_ID            Message,
  OUT EFI_HII_POPUP_SELECTION  *UserSelection OPTIONAL
  )
{
  (VOID)This;
  return GuiCreatePopup (PopupStyle, PopupType, HiiHandle, Message, UserSelection);
}

STATIC EDKII_FORM_DISPLAY_ENGINE_PROTOCOL  mFormDisplayEngine = {
  ProtocolFormDisplay,
  ProtocolExitDisplay,
  ProtocolConfirmDataChange
};

STATIC EFI_HII_POPUP_PROTOCOL  mHiiPopup = {
  EFI_HII_POPUP_PROTOCOL_REVISION,
  ProtocolCreatePopup
};

EFI_STATUS
EFIAPI
InitializeDisplayEngine (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  (VOID)SystemTable;
  mDriverHandle = ImageHandle;

  return gBS->InstallMultipleProtocolInterfaces (
                &mDriverHandle,
                &gEdkiiFormDisplayEngineProtocolGuid,
                &mFormDisplayEngine,
                &gEfiHiiPopupProtocolGuid,
                &mHiiPopup,
                NULL
                );
}

EFI_STATUS
EFIAPI
UnloadDisplayEngine (
  IN EFI_HANDLE  ImageHandle
  )
{
  GuiExitDisplay ();
  return gBS->UninstallMultipleProtocolInterfaces (
                ImageHandle,
                &gEdkiiFormDisplayEngineProtocolGuid,
                &mFormDisplayEngine,
                &gEfiHiiPopupProtocolGuid,
                &mHiiPopup,
                NULL
                );
}
