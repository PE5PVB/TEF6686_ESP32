#!/usr/bin/env bash
# Flash the DP-666 screen reader firmware (macOS / Linux).
# Usage:  ./flash-macos-linux.sh [serial port]     e.g. ./flash-macos-linux.sh /dev/ttyUSB0
# Writes only the bootloader, partition table and program: the radio's settings and memories are kept.
set -euo pipefail
cd "$(dirname "$0")"
ESPTOOL_VERSION=v5.4.0

for f in bootloader.bin partitions.bin firmware.bin; do
  [ -f "$f" ] || { echo "Missing $f - keep this script next to the .bin files."; exit 1; }
done

find_esptool() {
  if command -v esptool >/dev/null 2>&1; then echo "esptool"; return; fi
  if command -v esptool.py >/dev/null 2>&1; then echo "esptool.py"; return; fi
  if command -v python3 >/dev/null 2>&1 && python3 -c "import esptool" >/dev/null 2>&1; then echo "python3 -m esptool"; return; fi
  if [ -x ./esptool-bin/esptool ]; then echo "./esptool-bin/esptool"; return; fi
  echo ""
}

ESPTOOL=$(find_esptool)
if [ -z "$ESPTOOL" ]; then
  case "$(uname -s)-$(uname -m)" in
    Darwin-arm64)            PKG=macos-arm64 ;;
    Darwin-x86_64)           PKG=macos-amd64 ;;
    Linux-x86_64)            PKG=linux-amd64 ;;
    Linux-aarch64|Linux-arm64) PKG=linux-aarch64 ;;
    Linux-armv7l)            PKG=linux-armv7 ;;
    *) echo "Unknown system. Install esptool (pip install esptool) and run again."; exit 1 ;;
  esac
  echo "Downloading esptool $ESPTOOL_VERSION ($PKG) from github.com/espressif/esptool ..."
  curl -fL -o esptool.tar.gz "https://github.com/espressif/esptool/releases/download/$ESPTOOL_VERSION/esptool-$ESPTOOL_VERSION-$PKG.tar.gz"
  mkdir -p esptool-bin
  tar xzf esptool.tar.gz -C esptool-bin --strip-components=1
  rm -f esptool.tar.gz
  chmod +x esptool-bin/esptool
  [ "$(uname -s)" = Darwin ] && xattr -dr com.apple.quarantine esptool-bin 2>/dev/null || true
  ESPTOOL="./esptool-bin/esptool"
fi

PORT_ARGS=()
[ $# -ge 1 ] && PORT_ARGS=(--port "$1")

echo
echo "1. Turn the radio off and connect it to this computer with USB."
echo "2. Hold the BOOT button and turn the radio on, then let go."
read -r -p "3. Press Enter to start flashing... " _

$ESPTOOL --chip esp32 "${PORT_ARGS[@]}" --baud 115200 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x1000 bootloader.bin 0x8000 partitions.bin 0x10000 firmware.bin

echo
echo "Done. The radio restarts and starts talking."
