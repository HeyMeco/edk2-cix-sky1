# How the open FlashUpdate differs from CIX's

This document lists every way the open shell tool (this directory) differs
from CIX's `FlashUpdate.efi` that a user, the flash or the board could
observe. Two of CIX's builds are compared:

* **v1.05** (Aug 7 2026): `edk2-non-osi/Platform/CIX/Sky1/FlashTool`,
  434 176 bytes.
* **v1.04** (Jan 23 2025): the build the vendors ship on their USB flash
  kits (Orange Pi's `bios_flash/FlashUpdate.efi`, 434 176 bytes).

Both are closed and have no symbols. Their backtraces name CIX's build
`Platform/CIX/Sky1UnitTest/FlashUpdate`. What they do was read from their
code (AArch64; offsets below are file offsets, equal to RVAs) and then run.

## Status

The evidence is `sky1emu fu-test`
([emu/src/fu](../../../../../../emu/src/fu),
[emu/README.md](../../../../../../emu/README.md#flashupdate-qemu)).

* **What runs.** QEMU's AArch64 UEFI boots once per scenario. The shell
  loads an 8 MiB Sky1 NOR flash in RAM
  ([Test/MockNorFlashDxe](Test/MockNorFlashDxe)), which has the device
  path, DiskIo and block I/O of `NorFlashStmmRuntimeDxe`, and can make a
  write fail or flip a bit on request. It then loads **CIX's real update
  driver**, `FwUpdateProtocolDxe` from `edk2-platforms`, built RELEASE as
  on every board.
* **What is compared.** After its commands, each scenario saves the flash
  with the open tool's `-dump`, then checks every command's output and
  exit status and the flash, byte for byte. The flash images are the
  boards' builds from `dist/`: `opi6` and `opi6plus` (chain B) and
  `orion-o6` (chain A).
* **Coverage.** 27 scenarios run the open tool. Eight run each CIX build
  on the same inputs. A scenario is named below in *italics*; `cix0` is
  v1.05 and `cix1` is v1.04.
* **One change to CIX's code.** Under QEMU, CIX's tools hang before they
  print anything: their first routine programs the board's UART (see
  [Faults of the vendor's tool](#faults-of-the-vendors-tool-that-the-open-one-does-not-have)).
  The test makes that one routine (v1.05 at 0x158c8, v1.04 at 0x1dbf0)
  return at once, and leaves the rest of CIX's code as it is.

Result: 43 of 43 scenarios pass (the commit that adds this file). Where
CIX's tool writes the flash at all, it writes the same bytes as the open
one: *cix0-full-same-chain*, and *-single-bl3* and *-mem* for both CIX
builds. The faults listed below are the differences.

**Nothing here has run on a board**, and the NOR flash is a model. What
that leaves open is listed under
[Known limits and open points](#known-limits-and-open-points).

## What is the same

* **Options.** `-f image`, `-f image -n`, `-s image type`, `-mem file`,
  `-pm file`, `-r type` and `-?` work as in CIX's help. The vendors'
  `flash_bios.nsh` (`FlashUpdate.efi -f bios_v1.0.bin`) runs unchanged.
  `-?` is the shell's help, read from a man page in the image's HII
  section, as in CIX's.
* **Driver calls.** The writes go to the same functions of
  `CIX_FW_UPDATE_PROTOCOL` with the same arguments:
  `FirmwarePackageProgram(image, size, callback)`,
  `FirmwareSingleProgram((UINT8)type, image, size, callback)`, and
  `FirmwareRawEntryUpdate(type, buffer, 4096, ENTRY_WRITE, callback)` with
  type 3 for `-mem` and 4 for `-pm`. The flash ends up holding what CIX's
  tool writes (see [Status](#status)).
* **Reset.** After `-f` the tool resets with `EfiResetPlatformSpecific`
  and no data, as CIX's does. CIX's reset library turns that into a power
  cycle through the EC, or PSCI where there is none. `-n` skips the reset.
  CIX's tool does not reset after `-s`, `-mem` or `-pm`, and neither does
  this one.
* **Progress.** The line is `\r[mm.ss] [pp%] Processing...`, printed by a
  one-second timer at TPL_CALLBACK, in yellow, then in red after two
  minutes (v1.05's form; v1.04 has no percentage).
* **`-r` file names.** BootLoader1.bin, BootLoader2.bin, MemConfig.bin,
  CsuPm.bin and Nvram.bin.
* **Messages.** These are kept as CIX prints them: `Flash update
  success.`, `Single firmware type %d update success.`, `Raw entry type
  %d update success.`, `Read Firmware Type:%d ... to file %s Status:%r`,
  `Firmware update protocol is not installed.` and `System will be
  reset...`.

## What is not the vendor's code

All of it. The tool is C written in this directory from what CIX's builds
were seen to do, about 1 300 lines, with a SHA-256 of its own
([Sha256.c](Sha256.c)) to name keys. It links only `ShellLib` and the
usual UEFI libraries, and is about 135 KB in a board's RELEASE build. CIX's builds also
carry the shell's `acpiview`, `smbiosview`, `dmem`, `bcfg` and
`pci`/`comp`/`hexedit` help texts, none of which the tool uses. The protocol
header ([CixFwUpdateProtocol.h](../../../../../../edk2-platforms/Platform/CIX/Sky1/Include/Protocol/CixFwUpdateProtocol.h),
BSD) and the driver are CIX's open code.

## Differences kept on purpose

* **Checks before anything is written** ([README.md](README.md#what-it-checks)):
  * The header must be at 0x100000, or at 0 with the OTA flag. It must
    list 1 to 10 entries, each 4 KiB aligned and inside the file
    (*refuse-not-an-image*, *-too-many-entries*, *-no-entries*,
    *-misaligned*, *-past-end*, *-header-at-0*).
  * Each entry must start the way its type does (*refuse-bad-bl1*,
    *-bad-bl3*).
  * The image must fit the flash (*refuse-larger-than-flash*).
  * The image's bootloader1 keys must match the flash's
    (*full-other-chain*, *single-bl1-other-chain*). `-force` writes
    anyway (*full-other-chain-force*).
  * The entries of an OTA package or of `-s` must be where the flash has
    them (*ota-layout*).
  * `-mem` and `-pm` need the entry in the flash's header
    (*mem-no-entry*) and a file of at most 4 KiB, no longer than the
    header's entry (*mem-pm*).
  * `-s` takes types 1, 2, 3, 4 and 7 only (*single-refused-types*).
* **Read-back after the write.** Once the driver reports success, the tool
  compares the flash with the image through the NOR flash driver. CIX's
  driver compares each 128 KiB section it writes; this read-back also
  catches a write that went to another device.
* **A failure is a failure.** The exit status is an EFI error, the driver's
  status is decoded into words ("status 0x0014, type 0: flash write
  failed"), and there is no reset. After a failed write the tool says the
  flash may hold a partly written image (*write-fails*, *verify-fails*).
* **Reads work in RELEASE firmware.** `-r` and `-dump` read through the
  NOR flash driver's DiskIo. The protocol's `FirmwareRead` exists only in
  the driver's DEBUG builds and is the fallback (*read*). `-r` reads any
  type the flash's header lists, and takes an optional file name.
  `-r 5` reads type 100, because CIX's help calls type 5 "Nvram"
  ([below](#faults-of-the-vendors-tool-that-the-open-one-does-not-have)).
* **New options.** `-dump file` saves the whole flash. (`-b` would have
  been the obvious name, but the shell library reserves it for page
  break.) `-i` shows the flash's entries, whether each starts the way its
  type does, the bootloader1 keys and chain, the FIP serials, and the
  running UEFI's version and the flash's (*info*, *info-chain-a*).
  `-force` is described above.
* **One action per call.** CIX's tool runs `-f`, `-s`, `-mem`, `-pm` and
  `-r` one after the other in a single call when several are given. This
  one refuses that (*help*).
* **`-n` is a flag.** CIX declares it as an option that takes a value,
  which only works because it is always last.
* **The progress callback** takes values up to 100 as a percentage and
  ignores anything else ([below](#faults-of-the-vendors-tool-that-the-open-one-does-not-have)).
* **Versions.** The tool prints "Running UEFI: … / Image UEFI: …" where
  CIX's printed "Old Verison / New Verison". The image's version is found
  the same way, by searching the file for `$UEFI_FIRMWARE$`; the running
  one comes from `CIX_FW_VERSION_PROTOCOL`.
* **Reset delay.** The tool waits 0.5 s before the reset so the last line
  reaches the serial console.
* **Banner** text and version (v2.00).

## Left out

* **The UART set-up** of CIX's builds (see the faults below). The open
  tool touches no hardware; the console is the firmware's.
* **`FirmwareGetVersion`.** v1.04 calls it to get the flash's header
  offset, and the bootloader versions it returns are never shown. v1.05
  dropped it. This tool reads the header itself.
* **The FIRMWARE_PROGRAM_STATUS bytes** v1.04 expected through the
  callback. The 2026Q3 driver never sends them; its calls are commented
  out (`//DoCallBack`).
* **The shell commands linked into CIX's builds** (see above).

## Faults of the vendor's tool that the open one does not have

Each is shown in a scenario unless marked *read*, which means read from
CIX's code or the driver's source.

* **v1.04 crashes in the middle of `-f`** on firmware with the 2026Q3
  driver, which includes every board's firmware built here.
  * Its progress callback (0x24ec) reads the driver's argument as a
    pointer to two status bytes. The driver passes the percentage instead
    (`ProgressFunc(ProgramPercent)` in `SplitAndWriteFirmware`), so the
    callback reads from addresses 0 to 100.
  * Under QEMU that is a Synchronous Exception at 0x2510 on the first
    callback. The driver has written the first 128 KiB section by then,
    and then everything stops (*cix1-full-same-chain*,
    *cix1-full-other-chain*, *cix1-write-fails*).
  * On a board the result depends on whether those addresses are mapped:
    either the same exception, or garbage status bytes that turn into a
    false "fail" or a false "success".
  * This is the build on the vendors' USB kits. Updating a board that
    already runs this tree's firmware with it is the case that crashes.
* **v1.05 says "Flash update success." after a failed write**, and without
  `-n` it then resets into a half-written flash. It prints the driver's
  status (`Status:14`, a write error) and then the success line
  unconditionally (*cix0-write-fails*). v1.04 decides by the status bytes
  above instead of by the driver's return value (*read*).
* **No signing-chain check.** Both builds write a chain-A image onto a
  chain-B board, which then stays silent until it is rewritten with an
  SPI programmer (*cix0-full-other-chain*; v1.04 crashes first).
* **Few image checks.**
  * v1.05 accepts any file that contains `$UEFI_FIRMWARE$` somewhere.
    v1.04 requires only the header signature at the flash's header offset.
    Neither checks the entry count, alignment, size or contents (*read*).
  * The driver itself carries on with a pointer it never set when the
    image has no usable header (no header, or a header at 0 without the
    OTA flag), and overruns its ten-entry array when the header lists
    more (*read*, `CixFirmwareUpdateInitialize`).
* **v1.04 cannot write OTA packages.** It looks for the header at
  0x100000 of the package and prints "This image not proper!"
  (*cix1-ota*). v1.05 writes them (*cix0-ota*). Neither checks the
  layout first. The driver gives up at the first entry the flash has
  elsewhere and keeps the entries it already wrote (*read*).
* **`-s` always reports type 0.** Both builds print "Single firmware type
  0 update success": v1.05 prints the line with 0 every time, and v1.04
  prints a status byte the driver never sets (*cix0-single-bl3*,
  *cix1-single-bl3*). v1.05 prints it even when the driver refused, for
  example a downgrade (*read*).
* **`-r` never works on the boards' firmware.** It reads through the
  protocol's `FirmwareRead`, which is `FirmwareReadNull` outside DEBUG
  builds: "Read Firmware Header fail" (*cix0-read*, *cix1-read*). It also
  reads the header at 0x100000 only.
* **Type 5 is not "Nvram".** CIX's help lists `5: Nvram` for `-s` and
  `-r`, but type 5 is SECURE_DEBUG in the driver, and the NVRAM entry is
  type 100. `-s … 5` is always refused and `-r 5` never finds anything
  (*read*).
* **`-s` with type 100** (the driver's NVRAM type) is refused by the
  driver every time: `IfNeedToUpdate` has no case for it and reports a
  downgrade (*read*).
* **`-mem` and `-pm` with no such entry on the flash.** The driver writes
  4 KiB to an address it never set (`EntryOnboardAddress` in
  `CixFirmwareRawEntryUpdate`), and CIX's tool does not check (*read*).
  They also take only exactly 4 KiB files.
* **The tool programs the board's UART.** The first thing both builds run
  is a PL011 set-up on 0x040d0000, CIX's console UART: it waits for the
  transmitter to drain, then writes the control, baud-rate and line
  registers. This happens underneath the firmware's own serial driver,
  from a shell application. A console set to another rate stops working
  until the next reset (*read*; under QEMU this is what hangs both builds).
* **Exit status.** After the failed write of *cix0-write-fails*, v1.05
  prints "Flash update success." and exits with 0x14, the driver's status
  byte taken as an EFI status, which is not an EFI code. After `-s` the
  status is 0 whatever the driver returned (*cix0-single-bl3*, *read*).
  A script cannot rely on either.

## Vendor quirks kept

* The reset type (`EfiResetPlatformSpecific`, no data) and when the tool
  resets: only after `-f`.
* `-mem` and `-pm` write one 4 KiB sector at the entry's address and leave
  the header's length unchanged. A shorter file is padded with zeros (the
  packer's fill), so the sector is the same as with CIX's 4 KiB files
  (*cix0-mem*, *cix1-mem*, *mem-pm*).
* Everything the driver does:
  * A full image is written from offset 0, the regions before the header
    and the UEFI variable store included, in 128 KiB sections, each
    compared after it is written.
  * `-s` refuses a bootloader1 or bootloader2 older than the flash's
    (*single-bl2-downgrade*).
  * An OTA package's entries must sit where the flash has them.
* `-?` goes through the shell's help, from the man page in the image.

## Faults found in the open tool by these tests

These were found and fixed:

* `-b` (for "backup") never got its file name, because the shell library
  takes `-b` for page break. The option is now `-dump`.
* The key names came out in upper case, since PrintLib's `%x` is upper
  case. The chain names were then never matched, and every image showed
  "unknown chain".
* The bootloader1 header's CBFF version was printed in decimal.

The test harness had one problem of its own: QEMU's directory-backed FAT
(`fat:rw:`) lost the last 40 KiB of the 8 MiB files the guest wrote, so
the disks are now FAT16 images built and read by the test
([emu/src/fu/fat.rs](../../../../../../emu/src/fu/fat.rs)).

## Known limits and open points

* **Not run on a board.** The NOR flash is a model:
  * writes simply overwrite; no erase or sector granularity is modelled;
  * its timing is a tenth of the part's;
  * the real driver's partial-sector handling is not exercised.
* **Whether v1.04 crashes on the boards themselves.** That depends on
  whether UEFI maps addresses 0 to 100 on Sky1. Not checked.
* **The vendors' own firmware.** Their update drivers may call the
  callback differently: v1.04 was presumably written against a driver
  that passed status bytes. Only this tree's 2026Q3 driver was run.
* **Board identity.** Two chain-A boards (Orion O6 and O6N) take each
  other's images without a warning; the keys are the same. A check by
  board would need an identity in the image, and the images carry none
  that is not compressed.
* **The bootloader2 root key** (the FIP's trusted key certificate) is not
  compared, only bootloader1's keys. On every known board the two chains
  go together ([docs/open-firmware.md](../../../../../../docs/open-firmware.md#which-boards)).
* **The test changes CIX's code once**: the UART routine is made a no-op
  ([Status](#status)). Nothing that routine does reaches the flash or the
  update driver.

## What no test reaches

There is no coverage measurement for a UEFI application under QEMU. By
reading, these paths are not run:

* reading through the protocol's `FirmwareRead` (needs a DEBUG driver);
* a NOR flash without block I/O (the media id from the device path);
* a flash header at 0x200000;
* a file of size 0 or over 4 GiB, and a failure to replace an output file;
* `-dump` without the NOR flash driver;
* an image without a UEFI version string ("N/A");
* a flash without a bootloader1 to compare keys with;
* firmware without `CIX_FW_VERSION_PROTOCOL`;
* `-mem` or `-pm` with a file of exactly 4 KiB, and with `-force`;
* `-s` with `-force` on an entry that does not start the way its type
  does;
* the progress line's red colour after two minutes.

## Checking it yourself

On the host, with a Rust toolchain, `qemu-system-aarch64` and its
`edk2-aarch64-code.fd` (Homebrew's `qemu`, or a distribution's `qemu-efi`),
and the build container for `--build`. The boards' images come from
`dist/` (`./build.sh opi6 opi6plus orion-o6`).

```sh
cargo build --release --manifest-path emu/Cargo.toml
emu/target/release/sky1emu fu-test --build          # builds Test/FlashUpdateTest.dsc in the container
emu/target/release/sky1emu fu-test --vendor /path/to/v1.04/FlashUpdate.efi   # adds another CIX build
emu/target/release/sky1emu fu-test --only cix -v     # a subset; -v names the patched UART routine
```

Each scenario's serial log, `startup.nsh` and final flash are in
`out/emu/flashupdate/<scenario>/`.
