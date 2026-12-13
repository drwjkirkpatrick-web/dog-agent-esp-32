#!/usr/bin/env bash
# scripts/build_firmware.sh — compile the collar for the target boards.
# Uses only the esp32 Arduino core (no external libraries).
#
#   ./scripts/build_firmware.sh            # build all targets
#   ./scripts/build_firmware.sh esp32s3    # build one target
#
# Targets (the four most advanced ESP32s with on-chip WiFi + Bluetooth,
# plus the classic chip as a legacy build):
#   esp32s3  ESP32-S3   dual-core LX7 240 MHz, WiFi 4 + BLE 5   (flagship)
#   esp32c5  ESP32-C5   RISC-V 240 MHz, dual-band WiFi 6 + BLE  (newest radio)
#   esp32c6  ESP32-C6   RISC-V 160 MHz, WiFi 6 + BLE 5.3        (Matter/Thread)
#   esp32c3  ESP32-C3   RISC-V 160 MHz, WiFi 4 + BLE 5           (reflex build)
#   esp32    classic    dual-core, BT Classic + BLE               (legacy)
set -u

ARDUINO="${ARDUINO:-$HOME/tools/arduino-cli/arduino-cli}"
URL="https://espressif.github.io/arduino-esp32/package_esp32_index.json"
SKETCH="firmware/dog_agent_esp32"
OUT=".firmware-build"

TARGETS="${1:-esp32s3 esp32c5 esp32c6 esp32c3 esp32}"

for t in $TARGETS; do
  echo ""
  echo "=== building target: $t ==="
  # PartitionScheme=no_fs: two 2 MB OTA app slots, no filesystem — WiFi+BLE+OTA
  # don't fit the default 1.2 MB app partition, and a collar keeps its config
  # in NVS, never in SPIFFS.
  "$ARDUINO" compile \
    --fqbn "esp32:esp32:$t:PartitionScheme=no_fs" \
    --additional-urls "$URL" \
    --build-path "$OUT/$t" \
    --warnings default \
    "$SKETCH" || { echo "BUILD FAILED: $t"; exit 1; }
done

echo ""
echo "all targets built:"
for t in $TARGETS; do
  bin=$(ls "$OUT/$t"/*.bin 2>/dev/null | head -1)
  if [ -n "$bin" ]; then
    size=$(stat -c%s "$bin")
    printf "  %-9s %-42s %8d bytes\n" "$t" "$(basename "$bin")" "$size"
  fi
done
