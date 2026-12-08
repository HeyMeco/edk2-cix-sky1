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
    { { 500, 500, 500, 500 }, { 85, 120, 26, 41 } },
    { { 500, 500, 500, 500 }, { 65, 28, 60, 59 } },
    { { 500, 500, 500, 500 }, { 57, 28, 43, 33 } },
    { { 500, 500, 500, 500 }, { 110, 90, 34, 42 } },
  },
};
