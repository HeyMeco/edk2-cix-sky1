#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_DQ_SWAP DqDmMapBlock = {
  .Header = {
    .Signature     = MEM_CONFIG_DQ_SWAP_SIGNATURE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 164,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .Channel = {
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 2, .Byte3 = 3, .DataSlice = {
        { { 4, 1, 2, 0, 5, 6, 3, 7 }, 8 },
        { { 2, 7, 0, 6, 1, 4, 5, 3 }, 8 },
        { { 3, 2, 6, 7, 1, 4, 5, 0 }, 8 },
        { { 3, 0, 2, 1, 5, 4, 7, 6 }, 8 },
      } },
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 2, .Byte3 = 3, .DataSlice = {
        { { 4, 0, 5, 1, 6, 3, 7, 2 }, 8 },
        { { 6, 7, 3, 2, 5, 0, 4, 1 }, 8 },
        { { 3, 2, 0, 7, 6, 4, 1, 5 }, 8 },
        { { 0, 2, 1, 3, 6, 7, 5, 4 }, 8 },
      } },
    { .Byte0 = 1, .Byte1 = 0, .Byte2 = 3, .Byte3 = 2, .DataSlice = {
        { { 2, 1, 4, 0, 5, 6, 3, 7 }, 8 },
        { { 7, 6, 2, 3, 5, 0, 4, 1 }, 8 },
        { { 1, 2, 3, 7, 0, 6, 4, 5 }, 8 },
        { { 0, 1, 2, 5, 4, 7, 3, 6 }, 8 },
      } },
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 2, .Byte3 = 3, .DataSlice = {
        { { 3, 5, 4, 6, 1, 2, 0, 7 }, 8 },
        { { 2, 7, 6, 3, 0, 4, 5, 1 }, 8 },
        { { 4, 5, 6, 7, 1, 2, 3, 0 }, 8 },
        { { 5, 6, 4, 7, 2, 3, 0, 1 }, 8 },
      } },
  },
};
