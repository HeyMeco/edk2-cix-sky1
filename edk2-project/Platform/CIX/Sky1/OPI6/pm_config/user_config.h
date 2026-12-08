/*
 * Copyright 2024 - Cix Technology Group Co., Ltd. All Rights Reserved.
 */
#ifndef __USER_CONFIG_H__
#define __USER_CONFIG_H__

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "pm_export_config.h"

#ifndef PM_PVT_SENSOR_CONFIG
#define PM_PVT_SENSOR_CONFIG 0
#endif
#if PM_PVT_SENSOR_CONFIG
static pm_config_pvt_t pvt_config = {
    .thermal_trip_soc = {
        .fields = {
            .valid    = PM_CONFIG_INVALID,
            .raw_data = 105,
        }
    },
    .weight_valid = PM_CONFIG_INVALID,
    .board_sensor1 = {
        .sensor_valid ={
            .fields = {
                .valid          = PM_CONFIG_VALID,
                .raw_data       = 1,    // 0:connect to EC   1:connect to soc i2c;
            }
        },
        .i2c_ctrl    = 3,               // valid ctrl are 0/1/2/3
        .i2c_addr    = 0x4d,
        .sensor_type = 0,
        .reg_addr    = 0,
    },
    .board_sensor2 = {
        .sensor_valid ={
            .fields = {
                .valid          = PM_CONFIG_VALID,
                .raw_data       = 1,    // 0:connect to EC   1:connect to soc i2c;
            }
        },
        .i2c_ctrl    = 3,               // valid ctrl are 0/1/2/3
        .i2c_addr    = 0x4d,
        .sensor_type = 0,
        .reg_addr    = 1,
    }
};
#endif

#ifndef PM_PMIC_CONFIG
#define PM_PMIC_CONFIG 1
#endif
#if PM_PMIC_CONFIG
static pm_config_pmic_t pmic_config = {
	.pmic_scheme = {
		.fields = {
            .valid    = PM_CONFIG_VALID,
            .raw_data = CONFIG_EDP_CFG_CUSTOM,
        },
	},
    /*
     * .opp_max and .edp_cfg can take effect only if pmic_scheme is valud and set to CONFIG_EDP_CFG_CUSTOM
     */
       /* Fmax of         lit,          gm0,          gm1,          gb0,          gb1,          dsu */
    .opp_max = { OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT,
                 /*       g_t,          g_c,           ci,           mm,          vpu,          npu,          mem (not taking effect)  */
                 OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT, OPP_NO_LIMIT },
    .edp_cfg = {
        /*
         * vr_type can be one of the following:
         *   0 - FIXED
         *   1 - MP5475 (PMIC)
         *   2 - MP2845 (SVI, VR)
         *
         * pwr_cap is in mW, set to 0 to disable the domain (DSU, GPU, SOC cannot be disabled)
         *
         * i2c_port, i2c_addr, i2c_buck are used to identify the power rail, need to be set properly by following the HW design
         *
         * delta_mV is the power rail guard band, +/- Max. 500mV, which will be applied against the built OPP table
         */
        [DPM_EDP_CPU_LIT] = { .vr_type = VR_FIXED  , .pwr_cap =  2500, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 0, .vboot_mV = 815, .delta_mV = 25 },
        [DPM_EDP_CPU_GM0] = { .vr_type = VR_MP2845, .pwr_cap =  6500, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 2, .vboot_mV = 790, .delta_mV = 30 },
        [DPM_EDP_CPU_GM1] = { .vr_type = VR_MP2845, .pwr_cap =  6500, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 2, .vboot_mV = 790, .delta_mV = 30 },
        [DPM_EDP_CPU_GB0] = { .vr_type = VR_MP2845, .pwr_cap =  8000, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 3, .vboot_mV = 790, .delta_mV = 30 },
        [DPM_EDP_CPU_GB1] = { .vr_type = VR_MP2845, .pwr_cap =  8000, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 3, .vboot_mV = 790, .delta_mV = 30 },
        [DPM_EDP_DSU]     = { .vr_type = VR_FIXED  , .pwr_cap =  5500, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 0, .vboot_mV = 815, .delta_mV = 15 },
        [DPM_EDP_GPU]     = { .vr_type = VR_MP2845, .pwr_cap = 12000, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 1, .vboot_mV = 790, .delta_mV = 20 },
        [DPM_EDP_SOC]     = { .vr_type = VR_MP2845, .pwr_cap =  9000, .i2c_port = 0, .i2c_addr = 0x45, .i2c_buck = 0, .vboot_mV = 790, .delta_mV = 15 },
    },
};

#define PMIC_CONFIG_SIZE    sizeof(pmic_config)
#endif

#ifndef PM_FAN_TABLE_CONFIG
#define PM_FAN_TABLE_CONFIG 1
#endif

#if PM_FAN_TABLE_CONFIG
/*
 * Fans 1 and 2 are marked invalid (their fan_valid flag is set) but still
 * carry the table data of the vendor image, so every field is written.
 */
static pm_config_fan_t fan_config[MAX_FAN_NUM] = {
    [0] = {
        .fan_valid = { .fields = { .valid = PM_CONFIG_VALID } },
        .rpm_table_valid = { PM_CONFIG_VALID, PM_CONFIG_VALID, PM_CONFIG_VALID },
        .rpm_table_items = { 6, 4, 4 },
        .rpm_table[FAN_MODE_NORMAL] = {
                { 0, 0, 1 },
                { 2900, 40, 25 },
                { 3400, 50, 46 },
                { 3800, 60, 56 },
                { 4000, 72, 67 },
                { 5200, 92, 76 },
            },
        .rpm_table[FAN_MODE_PERFORMANCE] = {
                { 0, 0, 2 },
                { 4600, 25, 20 },
                { 4900, 50, 40 },
                { 5200, 72, 67 },
            },
        .rpm_table[FAN_MODE_QUIET] = {
                { 0, 0, 2 },
                { 2900, 60, 56 },
                { 3400, 72, 67 },
                { 3600, 80, 76 },
            },
        .fan_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 1 } },
        .sensor_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 255 } },
        .fan_polarity = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 2 } },
        .scaleup_margin = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 500 } },
        .pwm_freq = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 25000 } },
    },
    [1] = {
        .fan_valid = { .fields = { .valid = PM_CONFIG_INVALID } },
        .rpm_table_valid = { PM_CONFIG_VALID, PM_CONFIG_INVALID, PM_CONFIG_INVALID },
        .rpm_table_items = { 2, 4, 4 },
        .rpm_table[FAN_MODE_NORMAL] = {
                { 2600, 0, -5 },
                { 3600, 70, 65 },
            },
        .fan_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 1 } },
        .sensor_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 13 } },
        .fan_polarity = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 2 } },
        .scaleup_margin = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 500 } },
        .pwm_freq = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 25000 } },
    },
    [2] = {
        .fan_valid = { .fields = { .valid = PM_CONFIG_INVALID } },
        .rpm_table_valid = { PM_CONFIG_VALID, PM_CONFIG_INVALID, PM_CONFIG_INVALID },
        .rpm_table_items = { 2, 4, 4 },
        .rpm_table[FAN_MODE_NORMAL] = {
                { 2600, 0, -5 },
                { 3600, 70, 65 },
            },
        .fan_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 0 } },
        .sensor_id = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 14 } },
        .fan_polarity = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 2 } },
        .scaleup_margin = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 500 } },
        .pwm_freq = { .fields = { .valid = PM_CONFIG_VALID, .raw_data = 25000 } },
    },
};
#define FAN_CONFIG_SIZE    sizeof(fan_config)
#endif

#ifndef PM_LOG_CONFIG
#define PM_LOG_CONFIG 0
#endif
#if PM_LOG_CONFIG
static pm_config_log_t log_config = {
    .log_enable = {
        .fields = {
            .valid    = PM_CONFIG_INVALID,
        }
    },
    .uart_baudrate = {
        .fields = {
            .valid    = PM_CONFIG_VALID,
            .raw_data = 115200,
        }
    }
};
#endif

#ifndef PM_VMIN_CONFIG
#define PM_VMIN_CONFIG 0
#endif
#if PM_VMIN_CONFIG
static pm_config_vmin_t vmin_config = {
    .vmin_disable = {
        .fields = {
            .valid    = PM_CONFIG_INVALID,
        }
    },
    .vmin_profile = {
        .fields = {
            .valid    = PM_CONFIG_INVALID,
        }
    },
};
#endif

#ifndef PM_NOC_IDLE_CONFIG
#define PM_NOC_IDLE_CONFIG 1
#endif
#if PM_NOC_IDLE_CONFIG
static pm_config_noc_idle_t noc_idle_config = {
    .noc_idle_enable = {
        .fields = {
            .valid    = PM_CONFIG_VALID,
            .raw_data = 2,  // BIT0: ddr-dfs/ci/mm dfs; BIT1: dsu dfs
        }
    },
    /* default threshold are loaded if not specificed below */
    .noc_idle_amu1_thro0 = {
        .fields = { .valid = PM_CONFIG_INVALID }
    },
    .noc_idle_amu1_thro1 = {
        .fields = { .valid = PM_CONFIG_INVALID }
    },
    .noc_idle_ddr_dym_pwr_thro = {
        .fields = { .valid = PM_CONFIG_INVALID }
    },
    .noc_idle_hysteresis = {
        .fields = { .valid = PM_CONFIG_INVALID }
    },
};
#endif

#ifndef PM_SPT_CONFIG
#define PM_SPT_CONFIG 0
#endif
#if PM_SPT_CONFIG
static pm_config_spt_t spt_config = {
    .spt_enable_mask = {
        .fields = {
            .valid    = PM_CONFIG_VALID,
            .raw_data = (1 << SPT_CTRL_DIE_T),
        }
    },
    .spt_setpoints = {
        [SPT_CTRL_FAST] = {
            .fields = {
                .valid    = PM_CONFIG_VALID,
                .raw_data = 32000,  // in mW
            }
        },
        [SPT_CTRL_SLOW] = {
            .fields = {
                .valid    = PM_CONFIG_VALID,
                .raw_data = 28000,  // in mW
            }
        },
        [SPT_CTRL_CHASSIS_T] = {
            .fields = {
                .valid    = PM_CONFIG_VALID,
                .raw_data = 25,     // in degree C
            }
        },
        [SPT_CTRL_DIE_T] = {
            .fields = {
                .valid    = PM_CONFIG_VALID,
                .raw_data = 90,     // in degree C
            }
        },
    },
    .spt_skin_margin = {
        .fields = {
            .valid    = PM_CONFIG_INVALID,
            .raw_data = 5000,       // in mW
        }
    },
};
#endif

#ifndef PM_WDT_CONFIG
#define PM_WDT_CONFIG 1
#endif
#if PM_WDT_CONFIG
static config_data_t wdt_timeout = {
    .fields = {
        .valid    = PM_CONFIG_VALID,
        .raw_data = 5000000,
    }
};
#endif

#endif // end of __USER_CONFIG_H__
