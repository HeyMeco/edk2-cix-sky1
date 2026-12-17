#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
IMAGE="${EDK2CIX_IMAGE:-edk2-cix-build}"
TAG="$(sha256sum "$ROOT/docker/Dockerfile" | cut -c1-12)"

REC_MODE="portal"
REC_OUT="${HOME}/Videos/uefi-ui-$(date +%Y%m%d-%H%M%S).mp4"
for arg in "$@"; do
  case "$arg" in
    --no-record)             REC_MODE="" ;;
    --reset-vars)            rm -f /tmp/opi6-qemu-vars.fd /tmp/opi6-qemu-esp/.seeded ;;
    --record)                REC_MODE="portal" ;;
    --screen|--record-screen) REC_MODE="screen" ;;
    --out=*)                 REC_OUT="${arg#*=}" ;;
    --help|-h)
      echo "Usage: $0 [--screen | --no-record] [--out=/path/to/video.mp4]"
      echo "  (default)        Record QEMU window via gpu-screen-recorder (AV1 -> ~/Videos/)"
      echo "  --screen         Record primary monitor via gpu-screen-recorder (AV1, no picker)"
      echo "  --no-record      Launch QEMU without recording"
      exit 0
      ;;
    *) echo "Unknown option: $arg" >&2; exit 1 ;;
  esac
done

# 1. Regenerate Theme.h + FontAtlas.h from tools/ui/theme.yaml
python3 "$ROOT/tools/ui/build_theme.py"

# 2. Generate Build/ArmVirtUiTest.{dsc,fdf,FvMain.fdf.inc} without NetworkPkg
mkdir -p "$ROOT/Build"
python3 - "$ROOT" <<'PY'
import sys
from pathlib import Path
root = Path(sys.argv[1])

fvmain = (root / "edk2/ArmVirtPkg/ArmVirtQemuFvMain.fdf.inc").read_text()
fvmain = fvmain.replace("!include NetworkPkg/Network.fdf.inc", "# skipped Network.fdf.inc")
fvmain = fvmain.replace(
    "  INF MdeModulePkg/Bus/Usb/UsbKbDxe/UsbKbDxe.inf\n",
    "  INF MdeModulePkg/Bus/Usb/UsbKbDxe/UsbKbDxe.inf\n"
    "  INF MdeModulePkg/Bus/Usb/UsbMouseDxe/UsbMouseDxe.inf\n"
    "  INF MdeModulePkg/Bus/Usb/UsbMouseAbsolutePointerDxe/UsbMouseAbsolutePointerDxe.inf\n",
)
fvmain = fvmain.replace("  INF MdeModulePkg/Bus/Pci/NvmExpressDxe/NvmExpressDxe.inf\n", "")
(root / "Build/ArmVirtUiTestFvMain.fdf.inc").write_text(fvmain)

fdf = (root / "edk2/ArmVirtPkg/ArmVirtQemu.fdf").read_text()
fdf = fdf.replace("!include VarStore.fdf.inc", "!include edk2/ArmVirtPkg/VarStore.fdf.inc")
fdf = fdf.replace("!include ArmVirtQemuFvMain.fdf.inc", "!include Build/ArmVirtUiTestFvMain.fdf.inc")
fdf = fdf.replace("!include ArmVirtRules.fdf.inc", "!include edk2/ArmVirtPkg/ArmVirtRules.fdf.inc")
(root / "Build/ArmVirtUiTest.fdf").write_text(fdf)

dsc = (root / "edk2/ArmVirtPkg/ArmVirtQemu.dsc").read_text()
dsc = dsc.replace("FLASH_DEFINITION               = ArmVirtPkg/ArmVirtQemu.fdf",
                  "FLASH_DEFINITION               = Build/ArmVirtUiTest.fdf")
dsc = dsc.replace("!include NetworkPkg/NetworkComponents.dsc.inc", "# skipped NetworkComponents.dsc.inc")
dsc = dsc.replace(
    "  MdeModulePkg/Bus/Usb/UsbKbDxe/UsbKbDxe.inf\n",
    "  MdeModulePkg/Bus/Usb/UsbKbDxe/UsbKbDxe.inf\n"
    "  MdeModulePkg/Bus/Usb/UsbMouseDxe/UsbMouseDxe.inf\n"
    "  MdeModulePkg/Bus/Usb/UsbMouseAbsolutePointerDxe/UsbMouseAbsolutePointerDxe.inf\n",
)
dsc = dsc.replace(
    "  NetworkPkg/UefiPxeBcDxe/UefiPxeBcDxe.inf {\n"
    "    <LibraryClasses>\n"
    "      NULL|OvmfPkg/Library/PxeBcPcdProducerLib/PxeBcPcdProducerLib.inf\n"
    "  }",
    "# skipped UefiPxeBcDxe",
)
dsc = dsc.replace("  MdeModulePkg/Bus/Pci/NvmExpressDxe/NvmExpressDxe.inf\n", "")
(root / "Build/ArmVirtUiTest.dsc").write_text(dsc)
PY

# 3. Build ArmVirtQemu (AArch64) with edk2-project/DisplayEngineDxe override
docker run --rm \
  --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -e WORKSPACE=/work \
  -e EDK_TOOLS_PATH=/work/edk2/BaseTools \
  -e PACKAGES_PATH=/work/edk2-project:/work/edk2 \
  -e CONF_PATH=/work/Conf \
  -e PATH=/work/edk2/BaseTools/BinWrappers/PosixLike:/work/edk2/BaseTools/Source/C/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
  -v "$ROOT:/work" -w /work \
  "$IMAGE:$TAG" \
  /work/edk2/BaseTools/BinWrappers/PosixLike/build \
    -a AARCH64 -t GCC5 -b RELEASE -n "$(nproc)" \
    -p Build/ArmVirtUiTest.dsc \
    --pcd gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution=1920 \
    --pcd gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution=1080 \
    --pcd gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution=1920 \
    --pcd gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution=1080

# 4. Prepare 64 MiB pflash images (code + persistent vars)
FD="$ROOT/Build/ArmVirtQemu-AARCH64/RELEASE_GCC5/FV/QEMU_EFI.fd"
CODE="/tmp/opi6-qemu-code.fd"
VARS="/tmp/opi6-qemu-vars.fd"

cp "$FD" "$CODE"
truncate -s 64M "$CODE"
if [[ ! -f "$VARS" ]]; then
  truncate -s 64M "$VARS"
fi

# Auto-exit UEFI Shell straight into Setup (and seed fake OS boot entries once per fresh VARS)
ESP="/tmp/opi6-qemu-esp"
mkdir -p "$ESP/EFI/systemd" "$ESP/EFI/ubuntu" "$ESP/EFI/cachyos" "$ESP/EFI/debian" "$ESP/EFI/Microsoft/Boot" "$ESP/EFI/fedora"
DUMMY_EFI="$(find "$ROOT/Build/ArmVirtQemu-AARCH64" -name "Shell.efi" 2>/dev/null | head -n 1)"
if [[ -n "$DUMMY_EFI" ]]; then
  cp -f "$DUMMY_EFI" "$ESP/EFI/systemd/systemd-bootaa64.efi"
  cp -f "$DUMMY_EFI" "$ESP/EFI/ubuntu/grubaa64.efi"
  cp -f "$DUMMY_EFI" "$ESP/EFI/cachyos/grubaa64.efi"
  cp -f "$DUMMY_EFI" "$ESP/EFI/debian/grubaa64.efi"
  cp -f "$DUMMY_EFI" "$ESP/EFI/Microsoft/Boot/bootmgfw.efi"
  cp -f "$DUMMY_EFI" "$ESP/EFI/fedora/shimaa64.efi"
fi
cat <<'NSH' | sed 's/$/\r/' > "$ESP/startup.nsh"
@echo -off
if not exist fs0:\.seeded then
  echo seeded > fs0:\.seeded
  bcfg boot add 0 fs0:\EFI\systemd\systemd-bootaa64.efi "Linux Boot Manager (NVMe SSD)"
  bcfg boot add 1 fs0:\EFI\ubuntu\grubaa64.efi "Ubuntu 26.04.1 LTS (Home Assistant)"
  bcfg boot add 2 fs0:\EFI\cachyos\grubaa64.efi "CachyOS Linux"
  bcfg boot add 3 fs0:\EFI\debian\grubaa64.efi "Debian GNU/Linux"
  bcfg boot add 4 fs0:\EFI\Microsoft\Boot\bootmgfw.efi "Windows Boot Manager"
  bcfg boot add 5 fs0:\EFI\fedora\shimaa64.efi "Fedora Workstation 43"
endif
exit
NSH

QEMU_ARGS=(
  -M virt -cpu cortex-a72 -smp 4 -m 1024
  -drive "if=pflash,format=raw,readonly=on,file=$CODE"
  -drive "if=pflash,format=raw,file=$VARS"
  -drive "format=raw,file=fat:rw:$ESP"
  -device virtio-gpu-pci,xres=1920,yres=1080
  -device qemu-xhci
  -device usb-kbd
  -device usb-mouse
  -device usb-tablet
  -nic none
  -serial stdio
  -display gtk,zoom-to-fit=on
)

if [[ -z "$REC_MODE" ]]; then
  echo ">>> Launching QEMU (auto-entering UEFI Setup...) <<<"
  exec qemu-system-aarch64 "${QEMU_ARGS[@]}"
fi

if ! command -v gpu-screen-recorder >/dev/null 2>&1; then
  echo "Error: gpu-screen-recorder not found in PATH." >&2
  exit 1
fi

GSR_PID=""
cleanup() {
  if [[ -n "$GSR_PID" ]] && kill -0 "$GSR_PID" 2>/dev/null; then
    echo ">>> Finalizing AV1 recording -> $REC_OUT <<<"
    kill -INT "$GSR_PID" 2>/dev/null || true
    wait "$GSR_PID" 2>/dev/null || true
    echo ">>> Saved recording: $REC_OUT <<<"
  fi
}
trap cleanup EXIT INT TERM

mkdir -p "$(dirname "$REC_OUT")"
echo ">>> Launching QEMU + gpu-screen-recorder (AV1 -> $REC_OUT) <<<"
qemu-system-aarch64 "${QEMU_ARGS[@]}" &
QEMU_PID=$!
sleep 2
gpu-screen-recorder -w "$REC_MODE" -k av1 -f 60 -c mp4 -q ultra -o "$REC_OUT" &
GSR_PID=$!
wait "$QEMU_PID" || true
