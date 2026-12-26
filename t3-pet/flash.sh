#!/bin/bash
# Build the pet's firmware, put it on the board over USB, then show its log (Ctrl+] to leave).
# Usage: ./flash.sh [serial port]
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"

if [ ! -f "$HERE/firmware/main/pet_config.h" ]; then
  echo "Run setup first:  node $HERE/bridge/pet-bridge.mjs setup"
  exit 1
fi
PORT="${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)}"
if [ -z "$PORT" ]; then
  echo "No board found. Plug in the USB-C cable."
  echo "Still nothing? Unplug, hold the BOOT button, plug in again, then let go."
  exit 1
fi

source "$HERE/../env.sh"
cd "$HERE/firmware"
idf.py -p "$PORT" flash monitor
