#!/usr/bin/env bash
set -euo pipefail

REPO="${MINIDAW_REPO:-dkzeb/MiniDAW}"
CHECK_ONLY=0
FORCE=0
TARGET_TAG=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --check) CHECK_ONLY=1; shift ;;
        --force) FORCE=1; shift ;;
        --repo) REPO="${2:?Missing repo argument}"; shift 2 ;;
        --version) TARGET_TAG="${2:?Missing version argument}"; shift 2 ;;
        -h|--help)
            cat <<'EOF'
Usage: update-minidaw.sh [--check] [--force] [--version vX.Y.Z] [--repo owner/name]

Fetches the latest MiniDAW Arch/CachyOS package from GitHub Releases,
verifies SHA256SUMS, and installs it with pacman.
EOF
            exit 0
            ;;
        *)
            printf 'Unknown option: %s\n' "$1" >&2
            exit 2
            ;;
    esac
done

if [[ -n "$TARGET_TAG" && "$TARGET_TAG" != v* ]]; then
    TARGET_TAG="v${TARGET_TAG}"
fi

installed=""
if command -v pacman >/dev/null 2>&1; then
    installed=$(pacman -Q minidaw 2>/dev/null | awk '{print $2}' || true)
    if [[ -z "$installed" ]]; then
        installed=$(pacman -Q minidaw-playlist 2>/dev/null | awk '{print $2}' || true)
    fi
fi

resolve_latest_tag() {
    if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
        gh release view --repo "$REPO" --json tagName -q '.tagName'
        return
    fi
    local auth_header=()
    if [[ -n "${GITHUB_TOKEN:-}" ]]; then
        auth_header=(-H "Authorization: Bearer ${GITHUB_TOKEN}")
    fi
    curl -fsSL "${auth_header[@]}" "https://api.github.com/repos/${REPO}/releases/latest" \
        | sed -nE 's/.*"tag_name"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/p' | head -n1
}

tag="${TARGET_TAG:-$(resolve_latest_tag)}"
if [[ -z "$tag" ]]; then
    printf 'Unable to determine release tag from %s (if private, log in with gh auth login or set GITHUB_TOKEN)\n' "$REPO" >&2
    exit 1
fi

latest_ver="${tag#v}"
printf 'Installed: %s\n' "${installed:-none}"
printf 'Target release: %s (%s)\n' "$tag" "$REPO"

if [[ "$CHECK_ONLY" -eq 1 ]]; then
    exit 0
fi

if [[ "$FORCE" -eq 0 && -n "$installed" && "$installed" == "${latest_ver}-1" ]]; then
    printf 'Already on latest package (%s).\n' "$installed"
    exit 0
fi

tmpdir="$(mktemp -d)"
trap 'rm -rf "$tmpdir"' EXIT

if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
    gh release download "$tag" --repo "$REPO" --dir "$tmpdir" \
        --pattern 'minidaw-[0-9]*.pkg.tar.zst' --pattern 'SHA256SUMS'
else
    base_url="https://github.com/${REPO}/releases/download/${tag}"
    pkg_name="minidaw-${latest_ver}-1-x86_64.pkg.tar.zst"
    auth_header=()
    if [[ -n "${GITHUB_TOKEN:-}" ]]; then
        auth_header=(-H "Authorization: Bearer ${GITHUB_TOKEN}")
    fi
    curl -fsSL "${auth_header[@]}" "${base_url}/SHA256SUMS" -o "${tmpdir}/SHA256SUMS"
    curl -fsSL "${auth_header[@]}" "${base_url}/${pkg_name}" -o "${tmpdir}/${pkg_name}"
fi

(cd "$tmpdir" && sha256sum -c SHA256SUMS)
pkg_file=$(find "$tmpdir" -maxdepth 1 -name 'minidaw-[0-9]*.pkg.tar.zst' | head -n1)
if [[ -z "$pkg_file" ]]; then
    printf 'Downloaded package file not found in %s\n' "$tmpdir" >&2
    exit 1
fi

sudo pacman -U "$pkg_file"
