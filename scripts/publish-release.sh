#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

version="${1:-}"
if [[ -z "$version" ]]; then
    version=$(sed -nE 's/^project\(MiniDAW VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' CMakeLists.txt | head -n1)
fi
if [[ -z "$version" ]]; then
    printf 'Could not determine MiniDAW version from CMakeLists.txt\n' >&2
    exit 1
fi

tag="v${version}"
rel_dir="releases/${version}"
pkg="${rel_dir}/minidaw-playlist-${version}-1-x86_64.pkg.tar.zst"
sums="${rel_dir}/SHA256SUMS"
notes="${rel_dir}/INSTALL.md"
verify="${rel_dir}/VERIFICATION.txt"

for required in "$pkg" "$sums" "$notes" "$verify"; do
    if [[ ! -f "$required" ]]; then
        printf 'Missing release artifact: %s\n' "$required" >&2
        exit 1
    fi
done

(cd "$rel_dir" && sha256sum -c SHA256SUMS)

if gh release view "$tag" >/dev/null 2>&1; then
    printf 'Updating existing GitHub release %s...\n' "$tag"
    gh release upload "$tag" "$pkg" "$sums" "$verify" --clobber
    gh release edit "$tag" --notes-file "$notes" --title "MiniDAW ${version}"
else
    printf 'Creating GitHub release %s...\n' "$tag"
    gh release create "$tag" "$pkg" "$sums" "$verify" \
        --title "MiniDAW ${version}" \
        --notes-file "$notes"
fi
