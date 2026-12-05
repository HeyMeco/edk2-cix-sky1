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
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 3, .Byte3 = 2, .DataSlice = {
        { { 2, 5, 6, 1, 7, 0, 4, 3 }, 8 },
        { { 0, 1, 3, 2, 7, 5, 6, 4 }, 8 },
        { { 6, 7, 2, 0, 3, 4, 5, 1 }, 8 },
        { { 7, 1, 4, 0, 2, 3, 6, 5 }, 8 },
      } },
    { .Byte0 = 1, .Byte1 = 0, .Byte2 = 3, .Byte3 = 2, .DataSlice = {
        { { 5, 6, 2, 1, 0, 3, 7, 4 }, 8 },
        { { 0, 2, 7, 4, 6, 5, 1, 3 }, 8 },
        { { 5, 4, 7, 6, 0, 2, 1, 3 }, 8 },
        { { 0, 7, 6, 5, 4, 2, 3, 1 }, 8 },
      } },
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 2, .Byte3 = 3, .DataSlice = {
        { { 6, 5, 3, 4, 2, 1, 7, 0 }, 8 },
        { { 0, 2, 7, 6, 4, 5, 1, 3 }, 8 },
        { { 0, 4, 7, 5, 2, 3, 1, 6 }, 8 },
        { { 7, 5, 6, 4, 3, 0, 2, 1 }, 8 },
      } },
    { .Byte0 = 0, .Byte1 = 1, .Byte2 = 2, .Byte3 = 3, .DataSlice = {
        { { 3, 6, 5, 7, 4, 1, 2, 0 }, 8 },
        { { 1, 3, 6, 0, 5, 4, 7, 2 }, 8 },
        { { 4, 7, 2, 0, 5, 6, 3, 1 }, 8 },
        { { 6, 5, 3, 2, 0, 1, 7, 4 }, 8 },
      } },
  },
};
