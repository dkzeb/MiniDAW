#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p test-output
output="$(mktemp -d "$(pwd)/test-output/$(date +%Y%m%d-%H%M%S)-XXXXXX")"
mkdir -p "$output/lv2/gain.lv2" "$output/config"
binary="${MINIDAW_BINARY:-build/MiniDAW_artefacts/Release/MiniDAW}"
cp tests/gain.lv2/*.ttl "$output/lv2/gain.lv2/"
cc -shared -fPIC -O2 -Ithird_party/tracktion_engine/modules/juce/modules/juce_audio_processors_headless/format_types/LV2_SDK/lv2 tests/gain.c -o "$output/lv2/gain.lv2/gain.so"
MINIDAW_STATE_DIR="$output/config" LV2_PATH="$output/lv2" timeout 120 "$binary" --self-test "$output" | tee "$output/results.log"
printf 'Test artifacts: %s\n' "$output"
