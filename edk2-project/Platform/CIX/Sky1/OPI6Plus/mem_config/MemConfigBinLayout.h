#ifndef _MEM_CONFIG_BIN_LAYOUT_H_
#define _MEM_CONFIG_BIN_LAYOUT_H_

extern MEM_QUICK_CONFIG             QuickConfigBlock;
extern MEM_CONFIG_BIOS_SETUP        MemBiosSetup;
extern MEM_CONFIG_BLOCK_BOARDID_MAP BoardIdMapBlock;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock;
extern MEM_CONFIG_BLOCK_FEATURE     MemFeatureBlock;
extern MEM_CONFIG_BUSCFG_LP5        MemLpddr5BusCfg;
extern MEM_CONFIG_PHYPADCFG         MemPhyPadCfg;
extern MEM_CONFIG_DQ_SWAP           DqDmMapBlock;
extern MEM_CONFIG_TRAIN_OPTIMIZE    MemTrainOptimize;
extern MEM_CONFIG_TRACE_LEN_DIFF    MemTraceLenDiffCfg;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock_Id0;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock_Id1;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock_Id2;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock_Id3;
extern MEM_CONFIG_BLOCK_CONFIG      GlobalConfigBlock_Id4;

#define CDCB_BLOCK_LIST \
  CDCB_BLOCK(MemBiosSetup), \
  CDCB_BLOCK(BoardIdMapBlock), \
  CDCB_BLOCK(GlobalConfigBlock), \
  CDCB_BLOCK(MemFeatureBlock), \
  CDCB_BLOCK(MemLpddr5BusCfg), \
  CDCB_BLOCK(MemPhyPadCfg), \
  CDCB_BLOCK(DqDmMapBlock), \
  CDCB_BLOCK(MemTrainOptimize), \
  CDCB_BLOCK(MemTraceLenDiffCfg), \
  CDCB_BLOCK(GlobalConfigBlock_Id0), \
  CDCB_BLOCK(GlobalConfigBlock_Id1), \
  CDCB_BLOCK(GlobalConfigBlock_Id2), \
  CDCB_BLOCK(GlobalConfigBlock_Id3), \
  CDCB_BLOCK(GlobalConfigBlock_Id4), \

#endif
