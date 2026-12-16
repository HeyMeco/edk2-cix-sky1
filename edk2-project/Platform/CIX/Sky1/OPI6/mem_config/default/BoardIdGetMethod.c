#include "MemConfigBinTool.h"
#include "MemConfigurationTable.h"

MEM_CONFIG_BDID_GET_METHOD BoardIdGetMethod = {
  .Header = {
    .Signature     = MEM_CONFIG_BDID_GET_METHOD_SIGNAUTE,
    .Reserved0     = 0x00000000,
    .BlockSize     = 25,
    .BlockChecksum = 0,
    .CompBit       = 0x00,
    .BoardMask     = 0xFFFF,
    .Reserved2     = 0x0000,
  },
  .GetMethod = 0,
  .buf       = { 88, 89, 86, 87, 255, 255, 255, 255 },
};
