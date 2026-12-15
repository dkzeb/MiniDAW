# MiniDAW 0.3.3 til Arch og CachyOS x86-64

Læg pakken og SHA256SUMS i samme mappe på testmaskinen og kør:

```bash
sha256sum -c SHA256SUMS
sudo pacman -U ./minidaw-playlist-0.3.3-1-x86_64.pkg.tar.zst
MiniDAW
```

Nyt i 0.3.3:
- **Audio clip drag-handles:** Fade-in og fade-out handles øverst på waveformen samt clip gain-handle midt på den synlige del af clippet (dobbeltklik nulstiller).
- **FL-style tools:** `Ctrl+drag` box-selecter altid i både Playlist og Piano roll uanset aktivt tool (`Select`, `Pen`, `Brush`, `Cut`), og `Ctrl+Shift+drag` tilføjer til markeringen.

Pakken er en udviklings-alpha. Testene bruger en virtuel lydenhed og offline-render.
