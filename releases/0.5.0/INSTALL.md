# MiniDAW 0.5.0

Cross-platform release with **Arch / CachyOS x86_64** (`minidaw`) and **Windows x64** (`MiniDAW-0.5.0-windows-x64.zip`) builds.

## Highlights
- **Modular SOLID / OOP C++20 Architecture**: Refactored the codebase into clean layered modules (`core`, `platform`, `engine`, `ui/theme`, `ui/editors`, `ui/panels`, `app`, `testing`).
- **PipeWire ALSA Memory Fix (-646 MiB RSS)**: Disabled unused 30s per-input retrospective record buffers and capped default ALSA input channels to 2 (~52.9 MiB warm RSS).
- **Interactive Timeline Loop In/Out Active Region**: Drag to draw loop regions in the ruler, drag In/Out handles, slide active region, double-click to toggle, right-click ruler menu, and `I` / `O` / `L` shortcuts.
- **Multi-Clip Editing & Shortcuts**: Preserves multi-selection on right-click, applies context menu actions to all selected clips, and adds `Shift+drag` / `Ctrl+D` duplicate, `Ctrl+C` / `Ctrl+V` copy/paste, and `Ctrl+A` select all in both Playlist and Piano Roll.

## Linux (Arch / CachyOS)
```bash
sudo pacman -U minidaw-0.5.0-1-x86_64.pkg.tar.zst
```
Or update an existing installation with `minidaw-update`.

## Windows (x64)
Extract `MiniDAW-0.5.0-windows-x64.zip` and run `bin\MiniDAW.exe`.
