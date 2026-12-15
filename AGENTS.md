# MiniDAW

MiniDAW is a very lightweight native Linux DAW, primarily for CachyOS on low-power and legacy hardware. Audio and MIDI recording and plugin hosting are core requirements.

## Working principles

- Prioritize reliable recording, bounded memory and audio callback deadlines over visual effects or feature count.
- Build a native desktop application; do not introduce Electron, a browser runtime or a web frontend.
- The implementation uses C++20, JUCE and Tracktion Engine at revisions in dependencies.lock. Continue measuring against docs/PLAN.md; do not infer legacy-hardware suitability from a local build.
- Pin compatible dependency revisions. Do not follow moving development branches in reproducible builds.
- Never allocate, access files, log synchronously or wait for UI locks in MiniDAW-owned real-time callback code. Audit third-party paths separately.
- Stream recordings to disk on workers. Preserve original media; make clip edits nondestructive.
- Keep rendering bounded: cache waveform peaks, draw visible content only, and stop unnecessary timers when idle.
- Native Linux VST3 and LV2 are the initial plugin targets. Verify hosting and editor support against the pinned dependencies; plugin export support is not proof of host support.
- Separate plugin scanning into a helper process. This does not isolate plugins during playback.
- Default distributable builds must not require AVX/AVX2 or the development machine's CPU. Check dependency and packaging flags too.
- Do not claim low latency, hardware support or lightweight operation from a successful build. Report actual hardware, settings, measurements and remaining gaps.
- Keep README.md and docs/PLAN.md aligned with implemented behavior. Distinguish proposals from working features.

## Current state

A native development alpha is implemented and builds with CMake. See README.md and docs/USAGE.md for supported workflows, and docs/VALIDATION.md for actual evidence. Run scripts/test.sh for hosted recording, persistence, undo and LV2/render integration checks. Keep fixtures and user projects separate. Do not initialize or commit git without a user request.
