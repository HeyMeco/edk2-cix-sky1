#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_TRACE_LEN_DIFF MemTraceLenDiffCfg = {
  .Header = {
    .Signature     = MEM_CONFIG_TRACE_LEN_DIFF_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 80,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .Channel = {
    { { 500, 500, 500, 500 }, { 20, 83, 105, 50 } },
    { { 500, 500, 500, 500 }, { 105, 144, 115, 35 } },
    { { 500, 500, 500, 500 }, { 101, 145, 114, 37 } },
    { { 500, 500, 500, 500 }, { 84, 39, 65, 107 } },
  },
};
