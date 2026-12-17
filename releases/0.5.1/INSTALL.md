# MiniDAW 0.5.1

Cross-platform release with **Arch / CachyOS x86_64** (`minidaw`) and **Windows x64** (`MiniDAW-0.5.1-windows-x64.zip`) builds.

## Highlights
- **Dockable Right-Side Generic Object Inspector Sidebar**: Replaced the fixed bottom Track Inspector with a scrollable, dockable (right/left/floating) and hideable sidebar that adapts dynamically to the selected object:
  - **Audio Clips**: rename, time/length readout, clip gain, pitch transpose, fade in/out, time-stretch mode, mute/normalize/reverse, Wave Editor, route, and loop.
  - **MIDI Clips**: rename, note count & duration, mute, loop, Piano Roll, and MIDI note tools.
  - **Automation Clips**: parameter target & point count, stepped/mute toggles, curve editor, retarget, and loop.
  - **Multi-Clip Selections**: breakdown count and batch actions (Duplicate, Copy, Loop Region, Route All, Short Fades, Delete All).
  - **Playlist Lanes & Tracks**: lane rename/mute/solo plus full Track / Channel strip controls (source, input, arm/monitor/mute/solo, gain/pan, Quick FX, and insert rack).
- **More Vertical Playlist Space**: Moving the Inspector to a dockable right sidebar gives the Playlist full vertical workspace height.

## Linux (Arch / CachyOS)
```bash
sudo pacman -U minidaw-0.5.1-1-x86_64.pkg.tar.zst
```
Or update an existing installation with `minidaw-update`.

## Windows (x64)
Extract `MiniDAW-0.5.1-windows-x64.zip` and run `bin\MiniDAW.exe`.
