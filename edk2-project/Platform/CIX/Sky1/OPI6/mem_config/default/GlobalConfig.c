#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_BLOCK_CONFIG GlobalConfigBlock = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_CONFIG_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 24,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .MaxFreq       = 2750,
  .ChMask        = 0x0F,
  .DdrType       = 1,
  .DeviceDensity = 0xFF,
  .DeviceWidth   = 0xFF,
  .RankNum       = 0xFF,
  .rsvd          = 0x00,
};
