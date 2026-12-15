# MiniDAW 0.3.2 til Arch og CachyOS x86-64

Læg pakken og SHA256SUMS i samme mappe på testmaskinen og kør:

```bash
sha256sum -c SHA256SUMS
sudo pacman -U ./minidaw-playlist-0.3.2-1-x86_64.pkg.tar.zst
MiniDAW
```

Brug **Options → Audio / MIDI devices** til at vælge lydenhed. Audio-inputs starter i mono som standard (kan slås fra under **Options → Mono audio inputs**). Transport og playlist er samlet i ét hovedvindue, og **View → Fullscreen mode (keep awake)** (`F11`) fylder det brugbare skærmområde og blokerer dvale/skærmspærre.

Pakken er en udviklings-alpha. Testene bruger en virtuel lydenhed og offline-render. Fysisk lyd, MTC, MIDI clock, fullscreen-layout og dvale-inhibit på testmaskinen skal valideres interaktivt.
