# MiniDAW

A lightweight, native Linux DAW written in C++20 for **CachyOS** and low-power or legacy hardware — built directly on **JUCE** and **Tracktion Engine** with no Electron or browser runtime.

MiniDAW focuses on reliable recording, bounded memory usage, and meeting audio callback deadlines rather than heavy visual effects.

**Status: development alpha (`v0.5.1`).** Native Arch/CachyOS packages (`minidaw`) and Windows x64 portable builds (`MiniDAW-windows-x64.zip`) are published via GitHub Releases with a built-in Linux updater (`minidaw-update`). Audio/UI acceptance has been verified on a second CachyOS machine, while physical MIDI hardware testing and extended legacy-hardware benchmarks remain open.

## Installation & Updates (Arch / CachyOS)

Download the latest `.pkg.tar.zst` from [GitHub Releases](https://github.com/dkzeb/MiniDAW/releases), or update an existing installation with:

```bash
minidaw-update
```

Build from source (requires CMake, Ninja, Python, `rubberband`, `alsa-lib`, `freetype2`, `fontconfig`, and X11 development libraries):

```bash
./scripts/bootstrap.sh
./scripts/test.sh
./build/MiniDAW_artefacts/Release/MiniDAW
```

## Implemented in `0.5.1`

- **Playlist / Arrangement (`F5`)**: Track-based timeline with dockable Browser (left/right) and generic Object Inspector sidebar (right/left/floating, adapting to Audio clips, MIDI clips, Automation clips, Multi-clip selections, Lanes, and Tracks), WAV waveforms, MIDI preview, nondestructive move, trim, split, fades, clip gain handle, interactive loop In/Out active region (`I`/`O`/`L` or ruler drag), multi-clip context actions, `Shift+drag` / `Ctrl+D` duplicate, `Ctrl+C`/`Ctrl+V` copy/paste, `Ctrl+A` select all, and adjustable snap.
- **Channel Rack / Sequence Pattern (`Step` / `F8`)**: FL-inspired 16/32-step sequencer with per-channel sample loading (`SamplerPlugin`), `+ New` and `Clone` pattern variations sharing the kit's sample bank, and direct handoff to Piano Roll.
- **Piano Roll (`F7`)**: MIDI note editing with length, velocity, MIDI CC lane, `Shift+drag` / `Ctrl+D` duplicate, `Ctrl+C`/`Ctrl+V` copy/paste, quantize (strength & swing), transpose, humanize, and project scale.
- **Wave Editor & Time-Stretch**: Double-click any audio clip to open the Wave Editor with waveform view, detected transients, draggable warp markers (`WarpTimeManager`), pitch transpose, and selectable **SoundTouch**, **Rubber Band** (`Melodic` / `Percussive`), and **Signalsmith Stretch** (`Default` / `Cheaper`) modes.
- **Graphical 4-Band Track EQ**: Logarithmic frequency-response curve (`20 Hz`–`20 kHz`, `±20 dB`) with draggable band nodes, mouse-wheel Q control, phase invert, and reset.
- **Mixer (`F9`) & Effects**: Channel strips and master, gain, pan, mute/solo, send/return buses, output routing, freeze/thaw, and automation clips with parameter curves.
- **Plugins & Browser**: Built-in instruments/effects plus VST3 and LV2 hosting with out-of-process plugin scanning. Local Sounds browser with favorites, factory loops/presets, and tempo-matched audio preview.
- **Project & Safety**: Unified `ValueTree` undo/redo with named history, project save, backup, autosave/recovery (skips `Untitled` sessions), and WAV, per-track stem WAV, and MIDI export.
- **Lightweight & Compatible**: Baseline `x86-64` build without AVX/AVX2 requirements, Eco mode, and cached waveform peaks.

## Testing & Known Limits

- `./scripts/test.sh` runs **74** automated engine checks (hosted audio/MIDI recording, nondestructive editing, LV2 parameter persistence, automation rendering, factory presets/loops, timeline loop region, multi-clip copy/paste/duplicate, Piano Roll note copy/paste/duplicate, generic Inspector classification, and UI geometry).
- Previous local baseline measurement on a Ryzen 7 7730U: ~43.6 MiB RAM and 0.54 s to first window in an empty project (~5.7% idle CPU of one logical core).
- See [`docs/BACKLOG.md`](docs/BACKLOG.md) for open items (Ableton Link, MIDI beat clock follower, third-party preset import, and MIDI hardware measurement), as well as [`docs/USAGE.md`](docs/USAGE.md), [`docs/PLAN.md`](docs/PLAN.md), [`docs/VALIDATION.md`](docs/VALIDATION.md), and [`AGENTS.md`](AGENTS.md).

Final distribution license has not yet been selected; pinned third-party licenses (Tracktion Engine, JUCE, Signalsmith Stretch, etc.) apply separately.
