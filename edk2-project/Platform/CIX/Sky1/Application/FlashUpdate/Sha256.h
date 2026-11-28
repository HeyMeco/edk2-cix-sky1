/** @file
  SHA-256 for FlashUpdate (key names only).

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef FLASH_UPDATE_SHA256_H_
#define FLASH_UPDATE_SHA256_H_

VOID
FuSha256 (
  IN  CONST VOID  *Data,
  IN  UINTN       Size,
  OUT UINT8       Digest[32]
  );

#endif
