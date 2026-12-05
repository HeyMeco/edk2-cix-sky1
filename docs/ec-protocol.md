# Orange Pi 6 Plus — ITE IT5570 Embedded Controller (EC) I2C6 Protocol

- **Controller:** ITE IT5570 (8051 core, 128 KiB internal flash)
- **Firmware Version:** `EC V1.13` (built `Sep 15 2025 16:19:35`, SHA-256 `07a81289f4d15b143a2cd44fa8d9d44e7081de24d6124670bba8e8a2dddff68f`)
- **Transport:** SoC `I2C6` (`0x04070000`) at 50–100 kHz, 7-bit slave address **`0x76`** (`0xEC` write / `0xED` read)
- **Host Interrupt:** SoC `GPIO4` pin `6` (`\_SB.GPI4._L06`, active-low level-triggered)
- **Concurrency:** Shared between OS ACPI (`\_SB.EC0`, `CIXHA015`) and UEFI Runtime Services (`Ite5570EcRuntimeLib`) via hardware mutex `0x48` (`\_SB.I2C6.MXID`)

---

## 1. Wire Framing (`EC_COMMAND_PROTOCOL_3` over I2C)

Adapted from ChromeOS EC Host Command Protocol v3. Every transaction is a write-then-read sequence (`I2C_WR_THEN_RD_OP_COUNT = 2`) with a ~1–20 ms turnaround delay.

### Host-to-EC Request (`EC_HOST_REQUEST_I2C`, 9-byte header + `DataLen` payload)

| Offset | Size | Field | Endian | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0x00` | 1 | `CommandProtocol` | — | Fixed `0xDA` (`EC_COMMAND_PROTOCOL_3`) |
| `0x01` | 1 | `StructVersion` | — | Fixed `0x03` (`EC_HOST_REQUEST_VERSION`) |
| `0x02` | 1 | `Checksum` | — | 8-bit two's-complement sum over bytes `0x01 .. (0x08 + DataLen)` such that `sum(bytes) & 0xFF == 0` |
| `0x03..0x04` | 2 | `Command` | **BE16** | 16-bit command opcode (transmitted big-endian on wire) |
| `0x05` | 1 | `CommandVersion` | — | Command version (`0x00`) |
| `0x06` | 1 | `Reserved` | — | `0x00` |
| `0x07..0x08` | 2 | `DataLen` | **BE16** | Request payload length in bytes (`N`) |
| `0x09..` | `N` | `Data` | — | Command-specific request payload |

### EC-to-Host Response (`EC_HOST_RESPONSE_I2C`, 10-byte header + `DataLen` payload)

| Offset | Size | Field | Endian | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0x00` | 1 | `Result` | — | Transport status (`0xDA` in ACPI `TRAS`, or `0x00` in UEFI) |
| `0x01` | 1 | `PacketLength` | — | Total response byte count (`10 + DataLen`) |
| `0x02` | 1 | `StructVersion` | — | `0x03` (`0x01` on legacy 11-byte XDATA replies) |
| `0x03` | 1 | `Checksum` | — | 8-bit two's-complement sum over `0x02 .. (0x09 + DataLen)` |
| `0x04..0x05` | 2 | `Result` | **BE16** | `0` (`EC_RES_SUCCESS`), `1` (`INVALID_COMMAND`), `2` (`ERROR`), `3` (`INVALID_PARAM`), `7` (`INVALID_CHECKSUM`), `16` (`BUSY`) |
| `0x06..0x07` | 2 | `DataLen` | **BE16** | Response payload length in bytes (`M`) |
| `0x08..0x09` | 2 | `Reserved` | — | `0x0000` |
| `0x0A..` | `M` | `Data` | — | Command-specific response payload |

---

## 2. Command Opcode Reference

### Thermal, Fan & Backlight (`0x0020`–`0x0052`)

| Opcode | Name | Caller | TX Payload | RX Payload | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x0020` | `EC_CMD_PWM_GET_FAN_TARGET_RPM` | UEFI | none | `BE32 Rpm` (4 B) | Read current/target fan speed in RPM |
| `0x0021` | `EC_CMD_PWM_SET_FAN_TARGET_RPM` | UEFI | `BE32 Rpm`, `U8 FanIdx` (5 B) | none | Set closed-loop PID target RPM |
| `0x0022` | `EC_CMD_GET_KB_BACKLIGHT` | ACPI (`GKBL`) | none | `U8 Level`, `U8 Enable` (2 B) | Read keyboard backlight brightness and state |
| `0x0023` | `EC_CMD_SET_KB_BACKLIGHT` | ACPI (`SKBL`) | `U8 Level` (1 B) | `U8 Status` (1 B) | Set keyboard backlight brightness |
| `0x0025` | `EC_CMD_PWM_SET_DUTY` | UEFI | `BE16 Duty`, `U8 PwmType`, `U8 Index` (4 B) | none | Set raw PWM duty cycle (`0xFFFF` = 100%) |
| `0x0026` | `EC_CMD_PWM_GET_DUTY` | UEFI | `U8 PwmType`, `U8 Index` (2 B) | `BE16 Duty` (2 B) | Read raw PWM duty cycle |
| `0x0032` | `EC_CMD_GET_LID_ALS_STATE` | ACPI (`GLSS`) | none | `U8 Status`, `BE32 Value` (5 B) | Read lid switch and ambient light sensor value |
| `0x0052` | `EC_CMD_THERMAL_AUTO_FAN_CTRL` | UEFI / ACPI (`SFAT`/`SFMT`/`SFPF`) | `U8 FanAutoFlg` (1 B) | `U8 Status` (1 B) | Set thermal profile: `0x01` = Auto/Normal, `0x02` = Mute, `0x04` = Performance |

### Host Events & EC GPIOs (`0x0055`–`0x0093`)

| Opcode | Name | Caller | TX Payload | RX Payload | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x0055` | `EC_CMD_INT_GET_INFO` | UEFI / ACPI (`EVNT`) | none | `U8 Type`, `BE32 Event` (5 B) | Pop pending SCI/GPE event mask (`0x02` = power button, `0x0C` = AC/BAT status, `0x4000` = BAT info) |
| `0x0092` | `EC_CMD_INT_WRITE_GPIO` | UEFI / ACPI (`WRGP`) | `U8 GpioNum`, `U8 GpioVal` (2 B) | `U8 Status` (1 B) | Drive EC GPIO output pin (`0` = low, `1` = high) |
| `0x0093` | `EC_CMD_INT_READ_GPIO` | UEFI / ACPI (`RDGP`) | `U8 GpioNum` (1 B) | `U8 GpioVal` (1 B) | Sample EC GPIO input level |

### Smart Battery & AC Adapter (`0x0600`–`0x0601`)

| Opcode | Name | Caller | TX Payload | RX Payload | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x0600` | `EC_CMD_BATTERY_GET_STATIC` | UEFI / ACPI (`_BIX`) | `U8 Index` (1 B) | 40 B struct | `BE16 DesignCap`, `BE16 DesignVolt`, `CHAR[8] Mfg`, `CHAR[8] Model`, `CHAR[8] Serial`, `CHAR[8] Type`, `BE32 Cycles` |
| `0x0601` | `EC_CMD_BATTERY_GET_DYNAMIC` | UEFI / ACPI (`_STA`/`_BST`/`_PSR`) | `U8 Index` (1 B) | 14 B struct | `BE16 Volt`, `BE16 Curr`, `BE16 RemCap`, `BE16 FullCap`, `BE16 Flags`, `BE16 DesVolt`, `BE16 DesCurr` |

`Flags` bitmask (`0x0601`): `0x01` = AC present, `0x02` = Battery present, `0x04` = Discharging, `0x08` = Charging, `0x10` = Critical, `0x20` = Invalid data.

### Platform Telemetry, Power Control & PD Flashing (`0x3E01`–`0x3FFF`)

| Opcode | Name | Caller | TX Payload | RX Payload | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x3E01` | `EC_CMD_GET_BOARD_ID` | UEFI | none | `BE16 Value` (2 B) | Bits `[2:0]` = `Sku`, `[5:3]` = `Memory`, `[6]` = `SkuExt`, `[7]` = `MemExt`, `[9:8]` = `Rev` |
| `0x3E02` | `EC_CMD_GET_CHARGER_INFO` | UEFI | none | 11 B struct | `CHAR[7] Name` (`SC8886`), `CHAR[3] Type` (`PD`), `U8 Online` |
| `0x3E03` | `EC_CMD_GET_PMIC_VERSION` | UEFI | none | `U8 Pmic1`, `U8 Pmic2`, `U8 Pmic3` (3 B) | Versions of internal I2C PMICs (`PMIC1_GPU`, `PMIC2_CSU`, `PMIC3_B0`) |
| `0x3E06` | `EC_CMD_GET_GREENPAK_VERSION` | UEFI | none | `U8 GreenpakVer` (1 B) | GreenPAK NVM power-sequencer revision |
| `0x3E07` | `EC_CMD_GET_PD_VERSION` | UEFI | none | `U16 Pd1Ver`, `U16 Pd2Ver` (4 B) | Firmware versions of USB-C PD00 and PD01 |
| `0x3E09` | `EC_CMD_GET_PWROFFRSN` | UEFI | none | `U8 Reason` (1 B) | Last recorded shutdown cause |
| `0x3E0A` | `EC_CMD_GET_FRAM_ID` | UEFI | none | `U8 Id` (1 B) | FRAM identifier |
| `0x3E0B` | `EC_CMD_EC_AUTO_POWER_ON` | UEFI | `U8 EcAutoPowerOnFlg` (1 B) | none | Configure auto power-on after AC restore |
| `0x3E0C` | `EC_CMD_GET_PVT_TEMP` | UEFI | none | `U8 PvtTempH`, `U8 PvtTempL` (2 B) | Read SoC PVT temperature sensor via EC |
| `0x3E0D` | `EC_CMD_SET_PD_UPDATE_INFO` | UEFI | `BE32 Addr`, `BE32 Size`, `U8 Index`, `U8 TriggerFlag` (10 B) | none | Initiate USB-C PD controller ISP flash update |
| `0x3E0E` | `EC_CMD_GET_PD_UPDATE_STATE` | UEFI | `U8 Index` (1 B) | `U8 PdUpdateState` (1 B) | `0` = Idle, `1` = In Progress, `2` = Done, `3` = Fail |
| `0x3E10` | `EC_CMD_TRANS_PD_FW_BIN` | UEFI | `U8 CmdCode`, `U8 PktLen`, `U16 StartAddr`, `U8 DataLen`, `U8[<=29] Data` | none | Stream PD firmware binary in 29-byte chunks across 64 KiB banks (`CmdCode` = `0x04`, `0x06`, `0x13`, `0x14`; bit 15 of `StartAddr` set while more data remains) |
| `0x3E19` | `EC_CMD_FORCE_EC_RESET` | UEFI Runtime | `U8 Reserved` (1 B) | none | Trigger warm EC/board reset |
| `0x3E21` | `EC_CMD_SET_AUTO_ALS_CTRL` | UEFI | `U8 Mode` (1 B) | none | ALS ownership (`0` = EC, `1` = AP) |
| `0x3E23` | `EC_CMD_GET_4S_FORCE_SHD_EVT` | UEFI | none | `U8 ForceShutdown4S` (1 B) | Query 4-second power-button forced shutdown flag |
| `0x3FFF` | `EC_CMD_GET_EC_VERSION` | UEFI | none | `CHAR[20] Version` | Null-terminated firmware string (`EC V1.13-0123456789AB`) |