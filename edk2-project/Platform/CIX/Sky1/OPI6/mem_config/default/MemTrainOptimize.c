#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_TRAIN_OPTIMIZE MemTrainOptimize = {
  .Header = {
    .Signature     = MEM_CONFIG_TRAIN_OPTIMIZE_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 32,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .TrnOpt = {
    { 2400, 3, 0x0F, 1, 0, 0, 0x00 },
    { 3200, 3, 0x0F, 1, 104, 0, 0x00 },
  },
};
