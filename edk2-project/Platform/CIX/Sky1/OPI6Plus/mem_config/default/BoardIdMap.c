#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_BLOCK_BOARDID_MAP BoardIdMapBlock = {
  .Header = {
    .Signature     = MEM_CONFIG_BLOCK_BOARDID_MAP_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 46,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .BoardIdMap = {
    { .PcbId = 0x008C, .Mask = 0x0000, .BoardId = 0, .rsvd = 0x00 },
    { .PcbId = 0x0094, .Mask = 0x0000, .BoardId = 1, .rsvd = 0x00 },
    { .PcbId = 0x009C, .Mask = 0x0000, .BoardId = 2, .rsvd = 0x00 },
    { .PcbId = 0x00A4, .Mask = 0x0000, .BoardId = 3, .rsvd = 0x00 },
    { .PcbId = 0x00AC, .Mask = 0xFF00, .BoardId = 4, .rsvd = 0x00 },
  },
};
