# MiniDAW 0.4.0

Arch / CachyOS x86_64 package (`minidaw`, replacing `minidaw-playlist`).

## Highlights
- **Channel Rack / Sequence Pattern (`Step` / `F8`)**: FL-style step sequencer with sample bank, `+ New` & `Clone` pattern variations, 16/32 steps, and Piano Roll handoff.
- **Wave Editor & Warp Markers**: Double-click any audio clip for waveform view, draggable warp markers, transient detection, pitch transpose, and stretch controls.
- **Time-stretch engines**: SoundTouch, Rubber Band (Melodic / Percussive), and Signalsmith Stretch (Default / Cheaper).
- **Graphical 4-Band Track EQ**: Interactive logarithmic frequency-response curve with draggable band nodes and mouse-wheel Q.
- **Recovery & packaging**: Skips autosave recovery modal on `Untitled` sessions; package renamed to `minidaw` with `/usr/bin/minidaw-update`.

## Install
```bash
sudo pacman -U minidaw-0.4.0-1-x86_64.pkg.tar.zst
```
