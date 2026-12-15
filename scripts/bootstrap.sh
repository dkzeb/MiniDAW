#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
while read -r name url revision; do
    destination="third_party/tracktion_engine"
    if [[ "$name" == JUCE ]]; then destination="$destination/modules/juce"; fi
    if [[ ! -d "$destination/.git" ]]; then
        mkdir -p "$destination"
        git -C "$destination" init
        git -C "$destination" remote add origin "$url"
        git -C "$destination" fetch --depth 1 origin "$revision"
        git -C "$destination" checkout --detach FETCH_HEAD
    fi
    [[ "$(git -C "$destination" rev-parse HEAD)" == "$revision" ]] || { echo "Wrong revision: $destination" >&2; exit 1; }
done < dependencies.lock
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "${BUILD_JOBS:-2}"
