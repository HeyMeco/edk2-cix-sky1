<img src="assets/icon.svg" width="64" height="64" alt="">

# edk2-cix-sky1

UEFI firmware (EDK2) for CIX P1 / Sky1 (CD8180) boards, built from one tree
on top of the CIX 2026Q3 BSP and booting operating systems through **ACPI**.

| Board | ID | Board package | Board support from |
|---|---|---|---|
| Radxa Orion O6 | `orion-o6` | `edk2-project/Platform/Radxa/Orion/O6` | Radxa `cix_p1_dev_2026q2` |
| Radxa Orion O6N | `orion-o6n` | `edk2-project/Platform/Radxa/Orion/O6N` | Radxa `cix_p1_dev_2026q2` |
| Minisforum MS-R1 | `ms-r1` | `edk2-project/Platform/CIX/Sky1/MGP1WSB` | Minisforum `cix_p1_mg_mp_dev`, rebased onto 2026Q3 |
| Orange Pi 6 Plus | `opi6plus` | `edk2-project/Platform/CIX/Sky1/OPI6Plus` | reconstructed from the Orange Pi firmware |
| Orange Pi 6 | `opi6` | `edk2-project/Platform/CIX/Sky1/OPI6` | reconstructed from the Orange Pi firmware |

> **Status:** every board builds and packages, and the images are checked
> statically (flash layout, vendor regions, ACPI). **Boot-tested on hardware so
> far: Orange Pi 6 Plus, Orange Pi 6, Radxa Orion O6N and Minisforum MS-R1.**
> Keep a way to recover (SPI programmer or the vendor's recovery method) before
> flashing. See [docs/validation.md](docs/validation.md).

## What is in here

* **CIX 2026Q3** `edk2`, `edk2-platforms` and `edk2-non-osi` as pinned
  submodules ([manifests/pins.json](manifests/pins.json)).
* **Board packages** in `edk2-project/`, which takes precedence over
  `edk2-platforms` in `PACKAGES_PATH`.
* **A patch queue** for CIX code in [patches/2026Q3/edk2-platforms](patches/2026Q3/edk2-platforms)
  (and two for EDK2 core in [patches/2026Q3/edk2](patches/2026Q3/edk2), for
  the MS-R1 Secure Boot defaults and the TPM on the Secure Boot page):
  DSDT board-configuration guards used by the Orange Pi boards, plus fixes
  that apply to every board, most of them from
  [Neol00/edk2-cix-unlocked](https://github.com/Neol00/edk2-cix-unlocked):
  * setup-variable stack overrun after a firmware downgrade
  * setup variable left by the vendor firmware (different layout) reset to
    the defaults instead of being read at the wrong offsets
  * unassigned USB-PD alert pins (0xFF) registered as GPIO interrupts
  * boot watchdog raised from 20 s to 90 s (no false resets on slow boots)
  * SCMI shared memory `reg-io-width` (SCMI/DVFS/GPU on Linux ≥ 6.13)
  * PCIe x4 `bus-range` matching `_CRS`
  * SMMU HTTU (hardware access/dirty) advertised in IORT
  * root bridges without an I/O aperture keep a placeholder I/O window above
    the legacy ISA range, so no I/O BAR lands at CPU physical address 0 while
    endpoints that expose one (Realtek NICs) still enumerate
  * Linux efi-pstore crash dumps swept before they fill the variable store
  * **PCIe 64-bit window** setup option (Auto / 16 / 32 / 64 / 128 GB) for
    Port0 (the x8 slot on the O6 and MS-R1), so GPUs with 16 GB or 24 GB of
    VRAM can use Resizable BAR; Auto sizes it from the installed card
  * **manual ASPM selection** per root port, as in Minisforum's firmware
    (ASPM Max Support: Disable / L0s / L1 / L0sL1)
  * Port0 shown as x4 (no X8 width option) on the O6N and the Orange Pi
    boards, where the x8 root port drives an x4 M.2 slot
* **PXE boot over Realtek PCIe LAN**: `edk2-project/Platform/CIX/Sky1/Drivers/Realtek/RtkUndiDxe.efi`
  is Realtek's current UEFI UNDI (2.081, RTL8126 support); patch 0015 embeds it
  instead of the older copy in the pinned CIX tree, so the NIC is driven and
  PXE boot options appear. Patch 0009 keeps the root bridge enumerable when a
  device exposes an I/O BAR (see [architecture](docs/architecture.md#pcie-io-window-patch-0009)).
* **MS-R1 Secure Boot and TPM** (tested with Windows 11; Linux untested):
  Microsoft's PK/KEK/db as the Secure Boot defaults
  ([SecureBootKeys](edk2-project/Platform/CIX/Sky1/SecureBootKeys)), and TPM
  2.0 measured boot with a discrete TPM on the dTPM header (ASUS TPM-SPI,
  Nuvoton NPCT750), shown on the Secure Boot Configuration page and published
  to the OS as a CRB TPM driven from AML, so Windows' inbox driver uses it
* **Signed UEFI capsules** (`.cap`) for the boards whose firmware supports
  capsule updates (MS-R1, Orange Pi 6, Orange Pi 6 Plus).
* **Scripts** that fetch and verify vendor binaries, build, sign, package and
  check the images ([scripts/](scripts)).

Vendor binaries come from three places, all verified against the SHA-256
hashes in [manifests/blobs](manifests/blobs):

* Radxa BL1/BL2, Radxa and Minisforum TrustZone/se_config and EC firmware are
  downloaded at build time from the vendors' public git trees and releases.
* The Orange Pi BL1/BL2, EC firmware and memory/PM configuration
  are not published anywhere except inside Orange Pi's firmware images; the
  pieces needed for the build were extracted once and are stored in
  [vendor/orangepi](vendor/orangepi) (see [provenance](docs/provenance/orangepi.md)).
* The MS-R1 BL1/BL2 are taken the same way from Minisforum's retail firmware
  and stored in [vendor/minisforum](vendor/minisforum): the ones in
  Minisforum's public `edk2-non-osi` tree are signed with a different root key
  and do not boot retail boards.

## Fork Additions (`feat/gui-display-engine`)

This fork extends upstream `HeyMeco/edk2-cix-sky1` with a modular 1080p UEFI Setup GUI, fast QEMU UI iteration, and Orange Pi 6 Plus hardware telemetry/tuning:

<p align="center">
  <img src="assets/setup-gui-1080p.png" alt="Orange Pi 6 Plus 1080p Adwaita UEFI Setup GUI" width="900">
</p>

* **Modular 1080p Adwaita UEFI Setup GUI** ([DisplayEngineDxe](edk2-project/MdeModulePkg/Universal/DisplayEngineDxe)): zero-patch `PACKAGES_PATH` drop-in replacement for upstream `DisplayEngineDxe` (no core `edk2` modifications) featuring anti-aliased bitmap typography, dirty-rect 60 FPS USB mouse/tablet cursor tracking, pill toggle switches, and modal dropdown/numeric steppers.
* **Declarative Theme Compiler & ~4s QEMU Dev Loop** ([tools/ui/](tools/ui)): `theme.yaml` -> `build_theme.py` compiles colors, layout metrics, and TTF glyphs into `Theme.h` + `FontAtlas.h`; `./tools/ui/run-qemu.sh` builds `ArmVirtQemu` (AArch64) incrementally inside the container and boots straight into the 1920x1080 Setup GUI in ~4 seconds.
* **Orange Pi 6 Plus Telemetry, Fan Curve & PMCF Tuner** ([OPI6Plus](edk2-project/Platform/CIX/Sky1/OPI6Plus), [SetupManagerDxe](edk2-project/Platform/CIX/Sky1/Drivers/SetupManagerDxe)):
  * Native ACPI 4.0+ fine-grain fan control (`\_SB.FAN0`, 25% quiet floor, 5-zone thermal stepping) and live EC temperature/fan duty readout in the Setup header.
  * Unlocked hidden Platform/Voltage Setup menus and a live SPI NOR `csu_pm_config.bin` (`0x3FC000`) tuner for 100 MHz DVFS steps, Vmin margin, NoC idle gating, SPT TDP limits, and SoC thermal trip with bit-exact CRC readback verification and factory stock restore *(Orange Pi 6 Plus flash layout only)*.
* **Headless One-Shot Flasher** ([tools/flash-opi6.sh](tools/flash-opi6.sh)): stages `opi6plus_2026Q3.bin` and `FlashUpdate.efi` onto a `systemd-boot` ESP, verifies SHA-256 digests, arms a one-shot UEFI Shell `startup.nsh` that restores `loader.conf` and flashes SPI NOR, and reboots automatically.

See [tools/ui/README.md](tools/ui/README.md) for UI customization, QEMU preview, and headless flashing usage.

## Building locally

Requirements: git, Docker (Docker Desktop, Colima, or Docker on Linux), on an
arm64 or x86_64 host. The build runs inside a Debian 12 container with the Arm
GNU toolchain 10.2-2020.11 and ACPICA R2024_12_12 ([docker/Dockerfile](docker/Dockerfile)).

```sh
git clone --recurse-submodules https://github.com/HeyMeco/edk2-cix-sky1.git
cd edk2-cix-sky1

./build.sh --list                    # boards
./build.sh orion-o6 ms-r1            # one or more boards
./build.sh --all                     # every board
./build.sh --flash-tool              # only FlashUpdate.efi
```

The result is one file per board:

```
dist/<board>_<version>.bin     e.g. dist/orion-o6_2026Q3.bin
```

the complete SPI flash image, padded with 0xFF to exactly 8 MiB. The version
defaults to the CIX BSP release (`bios_version` in
[manifests/pins.json](manifests/pins.json), currently `2026Q3`) and is also the
firmware version string shown in setup. Every build also writes
`dist/FlashUpdate.efi`, the flash tool, one binary for every board.

`--extras` additionally writes `dist/extras/<board>_<version>_extras.zip` with
the unpadded image, the BL33-only OTA image, the signed UEFI capsules (MS-R1,
Orange Pi), the raw FD, `FlashUpdate.efi` and `manifest.json`. Intermediate files and the build
log stay in `output/<board>/RELEASE/`.

Options: `--target DEBUG`, `--version 2026Q3-2`, `--extras`, `--jobs N`. On Apple Silicon
the container runs natively (arm64) and takes about two minutes per board.

### Orange Pi vendor images

The files in `vendor/orangepi/` were cut from these Orange Pi images. To
regenerate them (e.g. for a newer vendor release, after updating the hashes in
`manifests/`):

```sh
python3 scripts/fetch-blobs.py opi6plus opi6 --from-vendor \
    --image opi6plus=OPI6PLUS_BIOS_1.4_General.bin \
    --image opi6=opi6_bios_image_20261019.img     # run inside the container (needs mtools)
```

| Key | File | SHA-256 |
|---|---|---|
| `opi6plus` | `OPI6PLUS_BIOS_1.4_General.bin` | `acf957ac8af7c391e0ee6296dd748504dde3d6b36254210ca60c93c2c16c649a` |
| `opi6` | `opi6_bios_image_20261019.img` (contains `bios_v1.0.bin`) | `bfbffe87c842bcf81c11c2384b0334eb175994e91dfbea84ec1c7b8f183280a7` |

## Releases (GitHub Actions)

* **CI** ([.github/workflows/ci.yml](.github/workflows/ci.yml)) builds the
  boards on every push and pull request.
* **Release** ([.github/workflows/release.yml](.github/workflows/release.yml))
  is started by hand from the *Actions* tab ("Run workflow"). It builds every
  board (or a chosen subset), attaches `<board>_<version>.bin` for each board
  plus `SHA256SUMS` to a new GitHub release, and tags it with the version you
  enter (default `2026Q3`; use e.g. `2026Q3-2` for a rebuild).

No secrets or extra inputs are needed.

Builds run on GitHub's `ubuntu-24.04-arm` runners (free for public
repositories). For a private repository choose `ubuntu-24.04` in the release
form; the container then uses the x86_64 toolchain and CIX tools.

## Flashing

`<board>_<version>.bin` is the whole 8 MiB flash. Writing it resets the UEFI
settings (the firmware re-initialises its variable store on first boot).

* From a UEFI shell, with the open `FlashUpdate.efi` (one build for every
  board, in `dist/`, in each CI run's artifacts and in each release; [edk2-project/Platform/CIX/Sky1/Application/FlashUpdate](edk2-project/Platform/CIX/Sky1/Application/FlashUpdate/README.md)):
  `FlashUpdate.efi -dump backup.bin`, then `FlashUpdate.efi -f orion-o6_2026Q3.bin`.
  It takes the options of CIX's tool, writes through the same driver, and
  refuses an image signed for another chain (which would not boot). CIX's
  v1.04, the one on the vendors' USB kits, crashes in the middle of `-f` on
  firmware built here ([differences](edk2-project/Platform/CIX/Sky1/Application/FlashUpdate/differences.md#faults-of-the-vendors-tool-that-the-open-one-does-not-have));
  with the vendors' own firmware it was not tried.
* With an SPI programmer: the flash is 1.8 V; write the file at offset 0
  (e.g. `flashrom -p ch341a_spi -w orion-o6_2026Q3.bin`).

For updates without touching the rest of the flash, `--extras` provides the
BL33-only `cix_flash_ota.bin` and, on MS-R1 and the Orange Pi boards, signed
UEFI capsules (`*.cap`, e.g. for `CapsuleApp.efi`).

All images are signed with the default CIX OEM key, like the vendor firmware.

## Repository layout

```
boards/*.yaml                board registry (DSC, package, flash layout, blobs)
docker/Dockerfile            build container
edk2, edk2-platforms,        CIX 2026Q3 submodules
edk2-non-osi
edk2-project/Platform/       board packages
edk2-project/.../FlashUpdate the open flash tool (UEFI shell); ./build.sh --flash-tool
manifests/                   pins, vendor image and blob hashes, import provenance
vendor/orangepi/             Orange Pi blobs extracted from the vendor images
patches/<release>/            patch queues per CIX release, applied by scripts/prepare.py
scripts/build.py             build + sign + package + check
scripts/prepare.py           submodule pins, sparse checkout, patches
scripts/fetch-blobs.py       vendor binaries
scripts/imports.py           provenance of the Radxa / Minisforum imports
scripts/extract/             vendor image tooling (FV parser, pin tables, HII)
scripts/acpi/                ACPI device-level comparison
docs/                        architecture, provenance, closed firmware, validation
```

More detail: [docs/architecture.md](docs/architecture.md),
[docs/provenance/orangepi.md](docs/provenance/orangepi.md),
[docs/closed-firmware.md](docs/closed-firmware.md),
[docs/validation.md](docs/validation.md).

## Licensing

First-party code and the board packages are BSD-2-Clause-Patent (see
[LICENSE](LICENSE) and the SPDX headers). The submodules keep their own
licenses. Vendor binaries remain under their vendors' terms: Radxa,
Minisforum and CIX binaries are fetched from the vendors' public repositories
at build time; the Orange Pi binaries in `vendor/orangepi/` and the MS-R1
BL1/BL2 in `vendor/minisforum/` were extracted from the vendors' firmware
images, for which no explicit redistribution license was found. Release archives contain these binaries as
part of the flash images, as the vendor firmware does.
