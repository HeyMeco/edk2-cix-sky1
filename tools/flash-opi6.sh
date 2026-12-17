#!/usr/bin/env bash
set -euo pipefail

TARGET="${1:-opi6}"
FW_BIN="dist/opi6plus_2026Q3.bin"
FLASH_EFI="dist/FlashUpdate.efi"
SHA_FILE="/tmp/opi6-fw.sha256"

if [[ ! -f "$FW_BIN" || ! -f "$FLASH_EFI" ]]; then
  echo "Error: Missing $FW_BIN or $FLASH_EFI. Run ./build.sh opi6plus first." >&2
  exit 1
fi

sha256sum "$FW_BIN" "$FLASH_EFI" | sed 's|dist/||' > "$SHA_FILE"
cat "$SHA_FILE"

scp "$FW_BIN" "$FLASH_EFI" "$SHA_FILE" "${TARGET}:/tmp/"

ssh "$TARGET" 'bash -s' <<'REMOTE'
set -euo pipefail
cd /tmp
sha256sum -c opi6-fw.sha256

sudo mkdir -p /boot/efi/bios-update
if [[ ! -f /boot/efi/bios-update/Shell.efi ]]; then
  echo "Error: /boot/efi/bios-update/Shell.efi not found on target ESP." >&2
  exit 1
fi

sudo cp --no-preserve=ownership /tmp/opi6plus_2026Q3.bin /tmp/FlashUpdate.efi /boot/efi/bios-update/
(cd /boot/efi/bios-update && sha256sum -c /tmp/opi6-fw.sha256)

if ! sudo grep -q "flash-bios.conf" /boot/efi/loader/loader.conf; then
  sudo cp --no-preserve=ownership /boot/efi/loader/loader.conf /boot/efi/loader/loader.conf.bak
fi

sudo tee /boot/efi/loader/entries/flash-bios.conf >/dev/null <<'ENTRY'
title Flash Orange Pi 6 Plus UEFI
efi /bios-update/Shell.efi
ENTRY

sudo tee /boot/efi/startup.nsh >/dev/null <<'NSH'
@echo -off
fs0:
cp -q \loader\loader.conf.bak \loader\loader.conf
rm -q \loader\entries\flash-bios.conf
\bios-update\FlashUpdate.efi -f \bios-update\opi6plus_2026Q3.bin
reset
NSH
sudo sed -i 's/\r$//; s/$/\r/' /boot/efi/startup.nsh

sudo sed -i 's/^default .*/default flash-bios.conf/' /boot/efi/loader/loader.conf
sudo sync
echo "One-shot flash armed. Rebooting in 3 seconds..."
sleep 3
sudo reboot
REMOTE
