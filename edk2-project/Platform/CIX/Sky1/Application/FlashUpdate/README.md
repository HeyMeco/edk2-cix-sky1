# FlashUpdate (open)

A UEFI shell tool that writes and reads the SPI NOR flash of the CIX Sky1
boards. It replaces CIX's closed `FlashUpdate.efi`
(`edk2-non-osi/Platform/CIX/Sky1/FlashTool`, v1.05, and the v1.04 the
vendors ship on their USB flash kits). It takes CIX's options and writes
through the same driver, CIX's `CIX_FW_UPDATE_PROTOCOL`
([FwUpdateProtocolDxe](../../../../../../edk2-platforms/Platform/CIX/Sky1/Drivers/FirmwareUpdateDxe/FwUpdateProtocolDxe.c),
in every board's firmware here). The bytes that end up on the flash are
the ones CIX's tool would write. Before it writes, it checks what CIX's
tool does not: whether the board could still boot the image, and whether
CIX's driver can take it at all. After it writes, it reads the flash back.
A failure is reported as a failure.

Every board build puts it next to the image: `output/<board>/<target>/FlashUpdate.efi`,
`dist/FlashUpdate.efi`, and the `--extras` zip. The same source serves
every board.

## Use

```
FlashUpdate -f <image> [-n] [-force]    write a full flash image or an OTA package, then reset
FlashUpdate -s <image> <type> [-force]  write one entry of an image (type 1, 2, 3, 4 or 7)
FlashUpdate -mem <file> [-force]        write the memory configuration (at most 4 KiB)
FlashUpdate -pm <file> [-force]         write the CSU_PM configuration (at most 4 KiB)
FlashUpdate -r <type> [<file>]          save one entry of the flash to a file
FlashUpdate -dump <file>                save the whole flash to a file
FlashUpdate -i                          show the flash's entries, versions and signing chain
FlashUpdate -?                          the shell's help (the man page in the image)
FlashUpdate -h                          the tool's own help (also with no options)
```

The usual update:

```
FS0:\> FlashUpdate -dump backup.bin
FS0:\> FlashUpdate -f orion-o6_2026Q3.bin
```

The vendors' `flash_bios.nsh` (`FlashUpdate.efi -f bios.bin`) works
unchanged.

### General rules

* **One action per call.** An action is one of `-f`, `-s`, `-mem`, `-pm`,
  `-r`, `-dump` or `-i`. With two or more, the tool refuses and writes
  nothing. CIX's tool would run them one after the other.
* **Modifiers.** `-n` only matters with `-f`. `-force` only matters with
  the writing actions (`-f`, `-s`, `-mem`, `-pm`).
* **Unexpected input.** An unknown option, an option missing its value, or
  an extra argument is an error, and nothing is written. After an unknown
  option the tool also prints its help.
* **Types.** A type is written in decimal, or in hexadecimal with `0x`
  (`7`, `100`, `0x64`). Anything above 255 is refused.
* **Output.** Every call starts with a banner (version, build date).
  Errors are printed in red, and a successful write ends with a green
  line.
* **`-b` is the shell's.** The shell library reserves `-b` on every command
  for "one screen at a time". That is why the whole-flash backup is
  `-dump`.

### `-f <image>`: a full image or an OTA package

This writes a whole flash image (header at 0x100000) or an OTA package
(header at 0, bit 31 of ControlFlag set, entries back to back after it)
through `FirmwarePackageProgram`, then resets the system.

1. **The image is listed.** Each entry is shown with its type, its address
   on the flash, its length, and whether it starts the way its type does
   (`ok`, `BAD`, or `-` when the type has no known start).
2. **The image is checked** as described under
   [What it checks](#what-it-checks): header, entries, size, layout and
   signing chain. A full image may be shorter than the flash; the rest of
   the flash keeps what it holds.
3. **Versions are shown.** "Running UEFI" is the running firmware's version
   (`CIX_FW_VERSION_PROTOCOL`). "Image UEFI" is the `$UEFI_FIRMWARE$`
   string found in the file, or N/A.
4. **The image is written.** A progress line `[mm.ss] [pp%] Processing...`
   is updated once a second, yellow for the first two minutes and red
   after.
5. **The flash is read back** and compared with the image: from offset 0
   for a full image, entry by entry for an OTA package.
6. **The system resets** with "System will be reset..." after half a
   second. With `-n` it does not, and the new firmware runs from the next
   reset.

A full image rewrites everything it covers, including the regions before
the header and the UEFI variable store, so UEFI's settings go back to
their defaults. If the write fails, the tool does not reset. It says that
the flash may hold a partly written image: run `-f` again, or write back
the backup.

### `-s <image> <type>`: one entry of an image

This writes the entry of the given type from a full image or OTA package
through `FirmwareSingleProgram`. The rest of the flash is not touched.

* **Types.** Only 1 (bootloader1), 2 (bootloader2), 3 (memory_config),
  4 (pm_config) and 7 (bootloader3, UEFI) are taken. The driver refuses
  the others, and 100 every time.
* **Checks.**
  * The image must have the entry, and the entry must start the way its
    type does (`-force` overrides this).
  * The flash must have the entry at the same address.
  * For type 1, the bootloader1 keys must match the flash's (`-force`
    overrides this).
* **Downgrades.** The driver itself refuses a bootloader1 or bootloader2
  older than the flash's: "older than the version on the flash".
* **After the write** the entry is read back. There is no reset: the new
  entry runs from the next one.

Example, UEFI only: `FlashUpdate -s orion-o6_2026Q3.bin 7`.

### `-mem <file>` and `-pm <file>`: a configuration sector

These write the memory configuration (type 3, the DDR settings the SE
reads) or the CSU_PM configuration (type 4) as one 4 KiB sector at the
entry's address, through `FirmwareRawEntryUpdate`. The flash's header is
not changed.

* **The flash must list the entry.** Without it, CIX's driver would write
  to an address it never set. `-force` does not override this.
* **The file can be at most 4 KiB.** A shorter file is padded with zeros
  (the packer's fill) and may not be longer than the entry's length in the
  header, because readers stop at that length.
* **The file must start like one:** `CDCB` at 0x20 for memory_config,
  `PMCF` at 0xC for pm_config. `-force` overrides this.
* **After the write** the sector is read back. There is no reset: the new
  configuration is used from the next one.

To get a file to start from, use `-r 3` or `-r 4`.

### `-r <type> [<file>]`: one entry of the flash

This saves an entry of the flash, with the length its header gives, to a
file. Any type the flash's header lists can be read; `-i` shows which ones
there are.

* **Default file names** are CIX's: BootLoader1.bin, BootLoader2.bin,
  MemConfig.bin, CsuPm.bin and Nvram.bin. The tool adds SeConfig.bin,
  BootLoader3.bin, SfhFw.bin and TzConfig.bin, and TypeN.bin for any
  other type.
* **An existing file** of the same name is replaced.
* **`-r 5` reads type 100**, because CIX's help lists type 5 as "Nvram".
* **Reading** goes through the NOR flash driver, which works in RELEASE
  firmware. CIX's tool reads through the update driver, which can read
  only in DEBUG builds; this tool falls back to that.

### `-dump <file>`: the whole flash

This saves the whole SPI NOR, at the size the NOR flash driver reports
(8 MiB on the boards), to a file, in 1 MiB reads with a running count.
Take one before every `-f`: it can be written back with `-f`. It needs
the NOR flash driver.

### `-i`: what is on the flash

This shows, and writes nothing:

* **Drivers.** The update driver and its version, or "not installed". The
  NOR flash's media id and size.
* **UEFI versions.** The running UEFI's version, and the version of the
  UEFI in the flash (bootloader3).
* **The flash's header** (at 0x100000, or 0x200000) with every entry:
  type, address, length, whether it starts the way its type does, and its
  name.
  * For bootloader1: its CBFF version and its two keys, by name and chain
    (chain A `c6d0e93f/5672dfd9`, chain B `fb3f60e4/fb3f60e4`).
  * For bootloader2 and 3: the FIP serial (the version the driver's
    downgrade check compares).

### `-n` and `-force`

* **`-n`**, with `-f`: write and read back, but do not reset.
* **`-force`**: write even when the image's bootloader1 is signed with
  other keys than the flash's, or an entry or file does not start the way
  its type does. The check is still printed, followed by "-force: writing
  it anyway". `-force` does not override the checks that keep CIX's driver
  from going wrong: header, entry count, alignment, size, layout, and the
  `-mem`/`-pm` entry.

### `-?` and `-h`

* **`-?`** is turned by the shell into `help FlashUpdate`, which shows the
  man page stored in the image's HII section (as with CIX's tool).
* **`-h`**, or no option at all, prints the tool's own short help.

### Types

| Type | Entry | `-s` | `-r` default name |
|---|---|---|---|
| 1 | bootloader1 (`CIXBTFF!` container) | yes | BootLoader1.bin |
| 2 | bootloader2 (FIP) | yes | BootLoader2.bin |
| 3 | memory_config | yes (or `-mem`) | MemConfig.bin |
| 4 | pm_config | yes (or `-pm`) | CsuPm.bin |
| 6 | se_config | no | SeConfig.bin |
| 7 | bootloader3 (UEFI; FIP) | yes | BootLoader3.bin |
| 8 | sfh_fw | no | SfhFw.bin |
| 9 | trustzone_config | no | TzConfig.bin |
| 100 | reserved (NVRAM); `-r 5` reads it too | no | Nvram.bin |

### Exit status

The shell's `%lasterror%` after the call:

| Status | When |
|---|---|
| `SUCCESS` (0) | the action ran; a write was read back and matched |
| `INVALID_PARAMETER` (2) | bad options or type; an image without a usable header (none, no entries, more than 10, not aligned, past the end of the file) |
| `UNSUPPORTED` (3) | a header at 0 without the OTA flag; a type `-s` does not take; the driver lacks the function |
| `BAD_BUFFER_SIZE` (4) | the image is larger than the flash; a `-mem`/`-pm` file is too long; a file of size 0 or over 4 GiB |
| `DEVICE_ERROR` (7) | the driver failed to write, read or verify (status 20, 21, 22) |
| `VOLUME_CORRUPTED` (0xA) | an entry or file does not start the way its type does; the read-back after a write differs |
| `NOT_FOUND` (0xE) | no update driver; no NOR flash driver (`-dump`); the type is not on the flash; the flash has no header; a file cannot be opened |
| `OUT_OF_RESOURCES` (9) | not enough memory for the image or a read buffer |
| `ABORTED` (0x15) | the driver refused for another reason (a downgrade, a changed layout, its own checks) |
| `INCOMPATIBLE_VERSION` (0x19) | an OTA or `-s` entry is not where the flash has it |
| `SECURITY_VIOLATION` (0x1A) | the image's bootloader1 keys differ from the flash's (no `-force`) |

When the driver fails, the tool prints its status as well, for example
"status 0x0206, type 2: older than the version on the flash". The status
is the entry type times 256 plus one of CIX's FIRMWARE_RETURN_VALUE codes.

## What it checks

Before handing anything to CIX's driver:

* **The image's header.** A full image has its header at 0x100000. An OTA
  package has it at 0 with bit 31 of ControlFlag set. The header must list
  1 to 10 entries, because the driver has room for ten and overruns its
  array with more. Every entry must be 4 KiB aligned and lie inside the
  file. The driver has no case for an image without a header, or with a
  header at 0 but no OTA flag; it carries on with a pointer it never set.
* **Each entry's start.** bootloader1 must start with `CIXBTFF!`,
  bootloader2 and 3 with the FIP TOC, memory_config with `CDCB` at 0x20,
  and pm_config with `PMCF` at 0xC. An image for another kind of board, or
  a damaged file, is refused. `-force` overrides this check.
* **The signing chain.** It compares the image's bootloader1 keys with the
  ones on the flash and prints both by name (chain A: `c6d0e93f/5672dfd9`,
  chain B: `fb3f60e4/fb3f60e4`,
  [docs/open-firmware.md](../../../../../../docs/open-firmware.md#which-boards)).
  If they differ, the image is refused, because a chip that only takes its
  own keys stays silent until an SPI programmer rewrites it (the MS-R1 with
  a chain-A bootloader1). `-force` overrides this check.
* **Size and layout.** A full image must fit the flash. Every entry of an
  OTA package or of `-s` must be on the flash at the same address. The
  driver writes an OTA package one entry at a time and stops at the first
  entry that does not match, leaving the entries it already wrote.
* **`-mem` and `-pm`.** The flash's header must have the entry, because
  without it the driver writes 4 KiB to an address it never set. The file
  can be at most 4 KiB. A shorter file is padded with zeros, as the packer
  fills, and may not be longer than the entry's length in the header.

After the driver reports success, the tool reads the written range back
through the NOR flash driver and compares it with the image. On a failed
write it says that the flash may hold a partly written image.

## How

* Writing goes through `FirmwarePackageProgram` (`-f`),
  `FirmwareSingleProgram` (`-s`) and `FirmwareRawEntryUpdate` (`-mem`,
  `-pm`), exactly as CIX's tool calls them. The driver's status (a UINT16:
  type << 8 | code) is decoded into words.
* Reading goes through the DiskIo of the NOR flash driver, on the first
  handle whose device path carries `gCixNorFlashDevicePathGuid`. That is
  the same device CIX's driver writes. The protocol's own `FirmwareRead`
  exists in its DEBUG builds only, and the tool falls back to it.
* The progress line `[mm.ss] [pp%] Processing...` uses the percentage the
  driver passes to the callback.
* After `-f` the tool resets with `EfiResetPlatformSpecific`, as CIX's
  tool does. CIX's reset library turns that into a power cycle through the
  EC, or a PSCI reset on boards without one.

## Tested

`sky1emu fu-test` ([emu/src/fu](../../../../../../emu/src/fu),
[emu/README.md](../../../../../../emu/README.md#flashupdate-qemu))
runs it under QEMU's AArch64 UEFI on top of CIX's real driver (built
RELEASE, as on the boards) and a NOR flash in RAM
([Test/](Test/)): 43 scenarios, all passing. Write failures and read-back differences can be
injected. CIX's tool runs through the same scenarios. How the two differ
is in [differences.md](differences.md).
