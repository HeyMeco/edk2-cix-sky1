#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_BLOCK_CONFIG GlobalConfigBlock_Id0 = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_CONFIG_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 24,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0x0001,
    .Reserved2     = 0x0000,
  },
  .MaxFreq       = 3000,
  .ChMask        = 0x0F,
  .DdrType       = 1,
  .DeviceDensity = 0xFF,
  .DeviceWidth   = 0xFF,
  .RankNum       = 0xFF,
  .rsvd          = 0x00,
};

MEM_CONFIG_BLOCK_CONFIG GlobalConfigBlock_Id1 = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_CONFIG_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 24,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0x0002,
    .Reserved2     = 0x0000,
  },
  .MaxFreq       = 3000,
  .ChMask        = 0x0F,
  .DdrType       = 1,
  .DeviceDensity = 0xFF,
  .DeviceWidth   = 0xFF,
  .RankNum       = 0xFF,
  .rsvd          = 0x00,
};

MEM_CONFIG_BLOCK_CONFIG GlobalConfigBlock_Id15 = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_CONFIG_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 24,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0x8000,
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

MEM_CONFIG_BLOCK_CONFIG GlobalConfigBlock_Id2 = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_CONFIG_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 24,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0x0004,
    .Reserved2     = 0x0000,
  },
  .MaxFreq       = 3000,
  .ChMask        = 0x0F,
  .DdrType       = 1,
  .DeviceDensity = 0xFF,
  .DeviceWidth   = 0xFF,
  .RankNum       = 0xFF,
  .rsvd          = 0x00,
};
