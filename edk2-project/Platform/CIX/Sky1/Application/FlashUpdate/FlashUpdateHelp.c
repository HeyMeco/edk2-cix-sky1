/** @file
  FlashUpdate: keeps the man page string (FlashUpdate.uni) in the image's
  HII resource section, where the shell's help finds it.

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

GLOBAL_REMOVE_IF_UNREFERENCED EFI_STRING_ID  mFlashUpdateHelpTokenId = STRING_TOKEN (STR_GET_HELP_FLASHUPDATE);
