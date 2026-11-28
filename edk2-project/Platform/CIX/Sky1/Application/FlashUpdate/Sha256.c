/** @file
  SHA-256 (FIPS 180-4), only to name the bootloader1 keys the way
  docs/open-firmware.md does (the first bytes of SHA-256 over the 384-byte
  modulus).  Small enough not to pull BaseCryptLib into a shell tool.

  Copyright (c) 2026, edk2-cix contributors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include "Sha256.h"

STATIC CONST UINT32  mK[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n)  (((x) >> (n)) | ((x) << (32 - (n))))

STATIC
VOID
Sha256Block (
  IN OUT UINT32       H[8],
  IN     CONST UINT8  *Block
  )
{
  UINT32  W[64];
  UINT32  A, B, C, D, E, F, G, Hh, T1, T2;
  UINTN   I;

  for (I = 0; I < 16; I++) {
    W[I] = ((UINT32)Block[4 * I] << 24) | ((UINT32)Block[4 * I + 1] << 16) |
           ((UINT32)Block[4 * I + 2] << 8) | Block[4 * I + 3];
  }

  for (I = 16; I < 64; I++) {
    W[I] = (ROR (W[I - 2], 17) ^ ROR (W[I - 2], 19) ^ (W[I - 2] >> 10)) + W[I - 7] +
           (ROR (W[I - 15], 7) ^ ROR (W[I - 15], 18) ^ (W[I - 15] >> 3)) + W[I - 16];
  }

  A  = H[0];
  B  = H[1];
  C  = H[2];
  D  = H[3];
  E  = H[4];
  F  = H[5];
  G  = H[6];
  Hh = H[7];
  for (I = 0; I < 64; I++) {
    T1 = Hh + (ROR (E, 6) ^ ROR (E, 11) ^ ROR (E, 25)) + ((E & F) ^ (~E & G)) + mK[I] + W[I];
    T2 = (ROR (A, 2) ^ ROR (A, 13) ^ ROR (A, 22)) + ((A & B) ^ (A & C) ^ (B & C));
    Hh = G;
    G  = F;
    F  = E;
    E  = D + T1;
    D  = C;
    C  = B;
    B  = A;
    A  = T1 + T2;
  }

  H[0] += A;
  H[1] += B;
  H[2] += C;
  H[3] += D;
  H[4] += E;
  H[5] += F;
  H[6] += G;
  H[7] += Hh;
}

VOID
FuSha256 (
  IN  CONST VOID  *Data,
  IN  UINTN       Size,
  OUT UINT8       Digest[32]
  )
{
  UINT32       H[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
  };
  CONST UINT8  *P = Data;
  UINT8        Tail[128];
  UINTN        Rest;
  UINTN        TailSize;
  UINT64       Bits;
  UINTN        I;

  for (Rest = Size; Rest >= 64; Rest -= 64, P += 64) {
    Sha256Block (H, P);
  }

  ZeroMem (Tail, sizeof (Tail));
  CopyMem (Tail, P, Rest);
  Tail[Rest] = 0x80;
  TailSize   = (Rest < 56) ? 64 : 128;
  Bits       = (UINT64)Size * 8;
  for (I = 0; I < 8; I++) {
    Tail[TailSize - 1 - I] = (UINT8)(Bits >> (8 * I));
  }

  Sha256Block (H, Tail);
  if (TailSize == 128) {
    Sha256Block (H, Tail + 64);
  }

  for (I = 0; I < 8; I++) {
    Digest[4 * I]     = (UINT8)(H[I] >> 24);
    Digest[4 * I + 1] = (UINT8)(H[I] >> 16);
    Digest[4 * I + 2] = (UINT8)(H[I] >> 8);
    Digest[4 * I + 3] = (UINT8)H[I];
  }
}
