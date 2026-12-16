#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_QUICK_CONFIG QuickConfigBlock = {
  .BoardIdGettingMethod = 0xFF,
  .BoardId              = 0xFF,
  .BoardIdChanged       = 0xFF,
  .BootEnv              = 0xFF,
  .LogFilter            = 0xFFFFFFFF,
  .vol_major_ver        = 0x0F,
  .dfs_dvfs             = 0x02,
  .vol_sub_ver          = 0x00,
  .Reserved_0           = 0x00,
  .FeatHash             = 0xEED9A204,
  .gpu_opp_patch        = 0x00,
  .BoardRevId           = 0xFF,
  .BoardRevIdChanged    = 0xFF,
  .Reserved_1           = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
};
