# MiniDAW 0.3.1 til Arch og CachyOS x86-64

Læg pakken og SHA256SUMS i samme mappe på testmaskinen og kør:

```bash
sha256sum -c SHA256SUMS
sudo pacman -U ./minidaw-playlist-0.3.1-1-x86_64.pkg.tar.zst
MiniDAW
```

Brug **Options → Audio / MIDI devices** til at vælge lydenhed. Find et medfølgende loop under **Browser → Sounds → Factory Loops**. Prøv preview med stoppet transport, træk loopet ind i playlisten, og prøv Play, Stop og optagelse med mixer og playlist åbne. Brug **View → Fullscreen mode (keep awake)** eller **F11** for constrained fullscreen med dvale-inhibit.

Pakken er en udviklings-alpha. Testene bruger en virtuel lydenhed og offline-render. Fysisk lyd, MTC, MIDI clock, fullscreen-layout og dvale-inhibit på testmaskinen skal valideres interaktivt.
