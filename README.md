# MiniDAW

A lightweight, native Linux DAW written in C++20 for **CachyOS** and low-power or legacy hardware — built directly on **JUCE** and **Tracktion Engine** with no Electron or browser runtime.

MiniDAW focuses on reliable recording, bounded memory usage, and meeting audio callback deadlines rather than heavy visual effects.

**Status: development alpha (`v0.7.5`).** Native Arch/CachyOS packages (`minidaw`) and Windows x64 portable builds (`MiniDAW-windows-x64.zip`) are published via GitHub Releases with a built-in Linux updater (`minidaw-update`, which updates only `minidaw` and automatically closes/relaunches MiniDAW). Audio/UI acceptance has been verified on a second CachyOS machine (`i7-3770`), and Native Instruments Komplete Kontrol S49 MK2 dual-screen USB/HID integration has been verified on hardware.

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

## Implemented Features

- **FL-Style Playlist / Arrangement (`F5`)**: Virtually infinite open rows (24+ auto-expanding), collapsible sub-tracks with parent mute/solo, dockable Browser (left/right) and generic Object Inspector sidebar (right/left/floating, adapting to Audio clips, MIDI clips, Automation clips, Multi-clip selections, Lanes, Tracks, and Master Bus), WAV waveforms with tempo-locked stretched & looped previews, nondestructive move/trim/split/fades, clip gain handle, interactive loop In/Out active region (`I`/`O`/`L` or ruler drag), multi-clip context actions, `Shift+drag` / `Ctrl+D` duplicate, `Ctrl+C`/`Ctrl+V` copy/paste, `Ctrl+A` select all, and **Tools → Consolidate / Bounce selected clips to audio**.
- **Recording Workflow**: Count-in (`Off` / `1 Bar` / `2 Bars`), Punch In/Out on the loop region, and loop recording Takes with a take selector and `Unpack` to grouped sub-tracks in the Inspector.
- **Interactive Audio Clip Inspector & Time-Stretch**: Waveform preview with draggable `START`/`END` handles, clip-loop toggle, `FIT 1B..16B`, `1/2x`/`2x`/`1x` tempo-locked stretch, pitch transpose, and selectable **SoundTouch**, **Rubber Band** (`Melodic` / `Percussive`), and **Signalsmith Stretch** (`Default` / `Cheaper`) modes, plus a full Wave Editor with warp markers on double-click.
- **Channel Rack / Sequence Pattern (`Step` / `F8`)**: FL-inspired 16/32-step sequencer with per-channel sample loading (`SamplerPlugin`), `+ New` and `Clone` pattern variations sharing the kit's sample bank, and direct handoff to Piano Roll.
- **Piano Roll (`F7`)**: MIDI note editing with length, velocity, MIDI CC lane, `Shift+drag` / `Ctrl+D` duplicate, `Ctrl+C`/`Ctrl+V` copy/paste, quantize (strength & swing), transpose, humanize, and project scale.
- **Graphical 4-Band Track EQ**: Analytical biquad frequency-response curve (`20 Hz`–`20 kHz`, `±20 dB`) with live lock-free 2048-point FFT spectrum analyzer overlay, draggable band nodes, mouse-wheel Q control, phase invert, and reset.
- **FL-Style 3-Zone Docked Mixer (`F9`)**: Master pinned on the left (with clickable Master bus inserts in Inspector), 4 empty default channels (unassigned sources route direct to Master), left/center/right strip docking, channel grouping, compact rotary Send-knobs on strips with active `AuxSend`s, output routing, freeze/thaw, and always-on-top window toggle.
- **Plugins & Browser**: Built-in instruments/effects plus VST3 and LV2 hosting with **out-of-process child-process plugin scanning** (`--scan-plugin-file`, 10 s timeout, automatic blacklisting on crash/hang). Local Sounds browser with favorites, factory loops/presets, and tempo-matched audio preview.
- **Project & Safety**: Unified `ValueTree` undo/redo with named history, `Untitled` overwrite protection, project save/backup, autosave/recovery (skips `Untitled` sessions), and stereo WAV, per-track stem WAV, and MIDI export.
- **Native Instruments Hardware Integration (Komplete Kontrol S49/S61/S88 MK2 & Maschine MK3)**: Hot-plug `libusb-1.0` support (zero audio-thread impact) driving both `480×272` RGB565 displays with dirty-rect diffing (Left: transport, BPM, key/scale, active track, live meter, plugin status; Right: 8 live encoder parameter arcs with capacitive touch highlight or 8-channel Mixer view), 49-key RGB Light Guide synced to Project Key/Scale, synchronized transport/mute/solo/mode button LEDs, 4D encoder navigation, and `60-minidaw-ni.rules` udev rules for non-root access.
- **MIDI Learn & Hardware CC Mapping**: Global `MIDI` Learn toggle (`Ctrl+M` or **Options → MIDI Learn mode**), right-click **MIDI Learn... / Clear MIDI Mapping** on Mixer faders/pan/send-knobs, Inspector gain/pan, and plugin parameter sliders, plus an **Options → MIDI Mappings...** manager with automatic project save/reload persistence.
- **Built-in Agentic MCP Server (`--mcp`, `--mcp-port <port>`, `--mcp-connect <port>`)**: Native JSON-RPC 2.0 Model Context Protocol server (36 tools) exposing project management, transport, tempo/meter, tracks/buses/sends, FL mixer channels, MIDI clip/note/CC/quantize editing, clip edit & time-stretch, track & Master-bus plugins (built-in + VST3/LV2), automation curves, presets, recording config, and WAV/MIDI/stem rendering — headless via stdio or live against the open GUI over `127.0.0.1` (marshaled onto the MessageManager thread, zero audio-thread impact).
- **Lightweight & Compatible**: Baseline `x86-64` build (`-march=x86-64 -mtune=generic`) without AVX/AVX2 requirements, Eco mode, and cached waveform peaks.

## Testing & Known Limits

- `./scripts/test.sh` runs **103** automated engine checks (hosted audio/MIDI recording, count-in/punch, Master bus inserts, out-of-process plugin scanner CLI, MIDI Learn binding/persistence, NI 480×272 RGB565 display protocol & dual-screen renderer, nondestructive editing, LV2 parameter persistence, automation rendering, factory presets/loops, timeline loop region, multi-clip copy/paste/duplicate, Piano Roll note copy/paste/duplicate, generic Inspector classification, FL-style playlist & mixer routing, analytical 4-band EQ curve, and UI geometry).
- Measured local empty-project benchmarks (60 s idle after 5 s warmup):
  - Legacy desktop (`hines-krea`, Intel Core i7-3770 @ 3.40 GHz Ivy Bridge / no AVX2, 7.7 GiB RAM, CachyOS KDE/Xwayland, ALSA/PipeWire, 44.1 kHz, 512-sample buffer, `v0.6.0-1`): **477 ms** startup to window, **51.0 MiB** `VmRSS`, **3.11%** idle CPU of one logical core (~0.39% total across 8 threads; down from 12.62% in `v0.5.4-1`).
  - Dev laptop (`zeb-laptop-cos`, ALSA/PipeWire, 48 kHz, 256-sample buffer, `v0.6.0`): **470 ms** startup to window, **48.9 MiB** `VmRSS` (`50084 kB`), **4.85%** idle CPU of one logical core (down from 10.50%).
- See [`docs/BACKLOG.md`](docs/BACKLOG.md) for open items (Ableton Link, MIDI beat clock follower, third-party preset import, and MIDI hardware measurement), as well as [`docs/USAGE.md`](docs/USAGE.md), [`docs/PLAN.md`](docs/PLAN.md), [`docs/VALIDATION.md`](docs/VALIDATION.md), and [`AGENTS.md`](AGENTS.md).

Final distribution license has not yet been selected; pinned third-party licenses (Tracktion Engine, JUCE, Signalsmith Stretch, etc.) apply separately.
