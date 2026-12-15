# MiniDAW — løbende handover

## Aktuelt mål

1. Byg og bevar den nuværende track-baserede version, før projektmodellen ændres.
2. Byg en playlist-version med frie lanes for audio, MIDI og automation, adskilt fra instrumenter/mixerkanaler.
3. Opdater denne fil ved hvert verificeret trin. Rapporter faktisk teststatus og kendte begrænsninger.

## Status: checkpoint færdigt, playlist-implementation under build

Checkpoint 0.1.0 er bevaret i `releases/checkpoint-0.1.0/`: eksekverbar, Arch-pakke, kildearkiv, buildlog og SHA256SUMS. Alle tre artefakt-checksums er verificeret. Denne mappe må ikke overskrives af playlist-builds.

Playlist-koden er nu skrevet i `src/PlaylistModel.h`, `src/Timeline.h`, `src/AutomationEditor.h` og `src/SourceRack.h`, med integration i Main.cpp. Første compile af den nye UI fandt en const-lambda ved lane-omdøbning; den er rettet. Den aktuelle compile-log er `/tmp/minidaw-playlist-build.log`. De nye workflows er endnu ikke runtime-verificeret.

Implementeret, afventer tests: frie lanes; lodret flytning uden ændret routing; audio/MIDI på samme lane; kopiering; automation-clips med parameterbinding, flyt/trim og linear/step-editor; lane mute/solo; kilde-/instrumentrack og separate mixerbusser. Det er ikke en færdig FL-pattern-bank: MIDI-kopier er selvstændige clips.

## Planlagt model

Playlist-lanes beskriver placering i editoren. Clips beholder separat reference til deres instrument-/mixerkanal, så en lodret flytning ikke ændrer lyden. Playlist-metadata ligger i projektets ValueTree og bruger Edit's UndoManager. Automation skal være synlige, flytbare clips med parameterbinding og en kurveeditor; den afspillede kurve kompileres til motorens parameterautomation.

## Næste trin

Afslut compile, kør de eksisterende 19 motorkontroller og nye playlist/automation-tests. Verificer især samme instrumentsignal efter vertikal flytning, undo/redo og genåbning, samt at automation faktisk påvirker en WAV-render. Derefter native UI-snapshots og separat 0.2.0-build/pakke.

## Kendte tidligere begrænsninger

Fysisk audio/MIDI, legacy-CPU, lange sessions og bred ekstern VST3-matrix er ikke valideret. Sidste idle-måling: cirka 43,6 MiB RSS, 5,7 % af én logisk kerne. Disse tal gælder den tidligere UI/version og er ikke et benchmark af playlist-versionen.

## Implementeringsbeslutninger — 20:26 CET

- Tracktion-revisionen har ingen direkte AutomationClip-type. Automation-clips er derfor MiniDAW-ValueTrees; deres kurver omsættes på message thread til native AutomationCurve-punkter. Derived DSP-punkter bruger ikke UndoManager; metadata bruger projektets fælles manager.
- Clip-routing følger fortsat engine-source-track. Lanes har egne stabile IDs. Mixerbusser kan oprettes uden en ekstra lane, og kilder kan routes til dem.
- Ved overlappende automation til samme parameter vinder den senest startende clip; uden for clips bruges den bevarede baselinekurve. Dette skal verificeres gennem tests.
- Nye settings/projekter får separat Playlist-navn for at undgå automatisk at åbne checkpoint-brugerens sidste projekt.

## Verificeret — 20:32 CET

Første komplette playlist-testkørsel består: 41 PASS i `test-output/20261213-202908/results.log`. Heraf 19 tidligere motorkontroller og 22 nye kontroller. Native automation gav RMS 0,00184 tidligt og 0,1009 sent i en faktisk render af optaget input — ikke kun en tegnet kurve. Lane-flytning bevarer instrument, routing og inserts; undo/redo, uafhængige MIDI-kopier, overlap, step-kurver, mute og genåbning består.

Nyeste ændringer efter denne test: mere eksplicit UI for kilde-/instrumentrack, separate mixerbusser uden lane, typekontrol ved routing, og nye imports vælger en kompatibel audio-/instrumentkilde. Disse ændringer afventer den afsluttende regression og visuel kontrol. Versionen identificeres som 0.2.0; checkpoint 0.1.0 er uændret.

## Verificeret — 20:41 CET

Regression efter UI-/kilderack-ændringerne: 46 PASS, 0 FAIL (`test-output/20261213-204049/results.log`). Dækker også mixerbus uden lane samt gem/genåbn med automation. Ikke udført endnu: visuelle native UI-snapshots, separat 0.2.0-pakke, manuel UI-test af lane-drag og automationseditor, ydelsesmåling af playlist-versionen.

## Opdatering — 20:51 CET

- Tilføjet fælles redigeringsværktøjer (`src/Tools.h`: `Select`, `Pen`, `Brush`, `Cut` med genveje `V`/`P`/`B`/`C`) på tvers af playlist (`src/Timeline.h`), piano roll (`PianoEditor`/`PianoRoll` i `src/Main.cpp`) og automationseditor (`src/AutomationEditor.h`), inkl. selection box, multi-markering/flyt/slet, pen-indsættelse, brush-maling og cut-split.
- Udvidet piano roll til fuld MIDI-rækkevidde (`0..127`, fra C-1 til G9) i en scrollbar `Viewport` centreret omkring eksisterende noder, så lodret og vandret scroll virker med scrollhjul og scrollbars.
- Regression efter ændringerne: 46 PASS, 0 FAIL (`test-output/20261213-205127/results.log`). Bemærk: værktøjs- og UI-interaktion er endnu ikke manuelt/visuelt verificeret i GUI.

## Opdatering — 20:53 CET

- Tilføjet `ZoomScrollBar` i `src/Tools.h` med træk bare zoom-handles i begge ender af scrollbar-thumb'en (plus klik-pan og dobbeltklik-reset), integreret i både X og Y i `Timeline` (`src/Timeline.h`, inkl. glat Y-scroll og zoombar `rowHeight` 38..180px) og `PianoEditor`/`PianoRoll` (`src/Main.cpp`, zoombar `beatWidth` 15..300px og `noteHeight` 6..28px). `Ctrl+Shift+wheel` zoomer nu også Y.
- Regression efter ændringerne: 46 PASS, 0 FAIL (`test-output/20261213-205305/results.log`).

## Opdatering — 21:22 CET

- Tilføjet `laneFreeFrom` / `firstFreeLane` i `src/PlaylistModel.h`, højrekliksmenu på `REC` (`showRecordMenu` + `armInput`) og automatisk valg af første ledige lane fra startpunktet i `Workstation::recordNow` (`src/Main.cpp`).
- Testsuite (`scripts/test.sh`): 48 PASS, 0 FAIL (`test-output/20261213-212107/results.log`).
- Bygget Arch/CachyOS-pakke `packaging/minidaw-playlist-0.2.0-1-x86_64.pkg.tar.zst` (SHA256 `d357e63496f225348eee878b6484b2a31699dfee65b3318a0c48512734e494af`). `releases/checkpoint-0.1.0/` er urørt.

## Samlet Handover — 22:02 CET (Playlist Alpha 0.2.0)

### Implementeret og bygget
- **Redigeringsværktøjer (`src/Tools.h`):**
  - Fælles `EditTool` (`Select`, `Pen`, `Brush`, `Cut` med genveje `V`/`P`/`B`/`C`) + vektor-ikoner (`drawVectorIcon`) på tværs af playlist (`src/Timeline.h`), piano roll (`PianoRoll`/`PianoEditor` i `src/Main.cpp`) og automationseditor (`src/AutomationEditor.h`).
  - `ZoomScrollBar`: X/Y-zoom via trækbare handles i begge ender af scrollbar-thumbs + pan og dobbeltklik-reset (i både `Timeline` og `PianoEditor`).
- **Piano Roll (`src/Main.cpp`):**
  - Fuld MIDI-rækkevidde (`0..127`, C-1 til G9) i scrollbar `Viewport`, centreret omkring eksisterende noder, med box-select, pen (drag-længde), brush, cut, `Alt+wheel` velocity og `Ctrl+wheel`/`Ctrl+Shift+wheel` XY-zoom.
- **Direkte optagelse i playlisten (`src/PlaylistModel.h`, `src/Timeline.h`, `src/Main.cpp`):**
  - `laneFreeFrom` / `firstFreeLane` finder første ledige lane fra startpunktet (eller opretter en ny).
  - Højreklik på `REC` vælger `[Audio]`/`[MIDI]`-input og target lane; venstreklik auto-armer ved behov og optager direkte ind i playlisten.
  - `Session` åbner audio med `dm.initialise(2, 2)`, sikrer PipeWire-fuld-dupleks ved 48 kHz og sætter `recordTriggerDb = -100 dB`.
  - Live dB-meter på hver lane-header og live peak-waveform inde i den røde optage-boks.
- **UI & Docked Browser (`src/BrowserPanel.h`, `src/TransportDisplay.h`, `src/Main.cpp`, `docs/BACKLOG.md`):**
  - Nyt emerald/slate `Theme` med afrundede gruppekort, pill-toggles, vektor-ikoner i transport/toolbar, master L/R-målere og kompakt tidskode.
  - Docked `BrowserPanel` (kan flyttes mellem venstre/højre side eller skjules), med underline-tabs (`Plugins`, `Files`, `Sounds`), søgefelt, kollapsibel TreeView, preview-sektion og **drag & drop** (`FILE:` og `PLUGIN:`) direkte ind i `Timeline`.
  - Mixer, Piano Roll, Automation Editor og Source Rack er bevaret som separate vinduer.
  - Uimplementerede UI-kontroller viser `"NOT YET IMPLEMENTED"`-dialog og er samlet i `docs/BACKLOG.md`.

### Verifikation & Pakning
- **Testsuite (`scripts/test.sh`):** **48 PASS, 0 FAIL** (`test-output/20261213-220205/results.log`).
- **Kørende GUI:** `build/MiniDAW_artefacts/Release/MiniDAW` kompileret og startet uden fejl (`task-456`).
- **Ikon & Desktop-fil:** `packaging/minidaw-playlist.svg` og `packaging/minidaw-playlist.desktop` er tilføjet og installeret i `CMakeLists.txt`.
- **Bemærk om Arch-pakke:** `packaging/minidaw-playlist-0.2.0-1-x86_64.pkg.tar.zst` skal genbygges med `makepkg -f` for at indeholde de sidste UI-/ikon-/browser-ændringer. `releases/checkpoint-0.1.0/` er urørt.

### Kendte begrænsninger & Næste trin
- Genbyg `packaging/minidaw-playlist-0.2.0-1-x86_64.pkg.tar.zst` og test installation/kørsel på en anden CachyOS-maskine (inkl. ældre CPU uden AVX).
- Fysisk MIDI-optagelse, Browser-audio-preview og punkterne i `docs/BACKLOG.md` er ikke implementeret/verificeret endnu.
- Ydelsesmåling (RSS/CPU) af 0.2.0 på lav-effekt hardware er ikke udført.

## Separat transport og playlist

- Transporten har sit eget kompakte native vindue. Playlistens browser, tidslinje og sporinspektør ligger i et separat vindue, som kan flyttes, skaleres og lukkes. Åbn playlisten igen med **Playlist**, **View → Playlist window** eller **F5**.
- Playlistens gridvælger styrer snap fra fjerdedele til 32-dele, inklusive trioler. Underinddelinger tegnes, når zoomniveauet giver plads. Valget gælder den åbne app-session.
- Release-build gennemført. `scripts/test.sh` gav 48 PASS og 0 FAIL i `test-output/20261213-220719/results.log`. En isoleret XWayland-session på den lokale Plasma-desktop viste tre uafhængige vinduer. Direkte X11-testklik på Play, Stop og Rewind lod mixeren og playlisten være synlige. Native lukkehændelser og genåbning fra transporten blev testet for begge vinduer. Komponentsnapshots ligger i `test-output/window-layout/`.
- De nye mockups mangler som designreference. Det eksisterende emerald/slate-tema er brugt til den nye vinduesopdeling. De resterende funktioner står i `docs/BACKLOG.md`.

## Tema fra de to Aurum-mockups

- Brugerens to mockups bruges som visuel reference i MiniDAW. Transporten har et grafit/turkis tema og kompakte modulknapper. Playlistens automatiske farver binder lane-header, MIDI og audio sammen. Grid, sporhøjder, værktøjslinje og playhead bevarer deres redigeringsfunktioner, inklusive Stretch fra den efterfølgende arbejdsudgave.
- Mixerkanaler har roterende pan, slanke fadere og en separat peakmåler. Masterstriben viser højeste niveau fra transportens L/R-måling. Piano roll viser de faktiske MIDI-velocities under nodenettet.
- Playlist, transport og mixer har egne vinduer. **View** kan frigøre browser og sporinspektør og docke dem igen. De åbner docked ved almindelig opstart. Browseren markerer den manglende previewfunktion i panelet.
- Soundbibliotek, audio-preview, klang-/skalavalg, piano roll-quantize og Inspector quick-FX står fortsat i `docs/BACKLOG.md`.
- Release-build og `scripts/test.sh` består med 48 PASS og 0 FAIL (`test-output/20261213-232333/results.log`). XWayland-testklik på Play, Stop og Rewind beholdt playlist og mixer åbne. Begge vinduer kunne lukkes og genåbnes uafhængigt. GUI-smoke kørte frigørelse og docking for browser og sporinspektør og tog billeder i `test-output/mockup-theme/`.

## Funktioner fra backloggen

- Transporten har projektets skala og taktartsskift ved starten af playheadets takt. Piano Roll har scale highlight/lock, quantize med strength og swing, transpose, humanize og en Automation-fane for overlappende parameterclips på samme lane.
- Lane-menuen har gemte farver og ikoner. Inspectorens fire FX-knapper indsætter eller bypasser den tilsvarende indbyggede effekt. Normalize og Reverse bruger Tracktions clip-effekter og arbejder på kildens fulde længde. Help har en indbygget hurtigguide.
- Sounds-browseren indekserer brugerens eget bibliotek og husker favoritter. Native presets for fem indbyggede plugins kan gemmes og indlæses. Audio-preview bruger en midlertidig Edit, mens projektets transport står stille. Tagged loops kan tempo-matches gennem Tracktion.
- Release-build og `scripts/test.sh` gav **54 PASS, 0 FAIL** i `test-output/20261213-233648/results.log`. Nye tests dækker persistens af lane-styling og skala, MIDI-grid, odd-meter og undo, native preset-indsættelse samt hørbar preview-render i en separat Edit. Tempo-match og afspilning på fysisk audiohardware kræver yderligere verifikation. Resterende emner er i `docs/BACKLOG.md`.

## 0.3.0 til test på en anden maskine — 15. december 2026

- Pakken ligger i `releases/0.3.0/` sammen med installation, SHA256 og pakkeverifikation. Checkpoint 0.1.0 og den tidligere 0.2.0-pakke er bevaret.
- Nye funktioner omfatter factory sounds og presets, MIDI CC-lane, ny parameterbinding fra Piano Roll, afgrænset Tracktion XML-import samt MIDI clock-udgang og MTC-indgang.
- Den udpakkede pakke består **58 tests** i `test-output/20261215-141119-e32RRA/results.log`, inklusive preview-render og tempo-match for 90, 120 og 150 BPM ACID-loops.
- Release blev linket med generisk `Scrt1.o` fra den signaturverificerede Arch-pakke `glibc-2.44+r78+gfcfb867c58ab-1-x86_64`. Pakken deklarerer `x86-64-baseline` i ELF ISA needed og PKGBUILD afviser et krav om nyere x86 ISA. Betydningen for en konkret ældre maskine afhænger også af dens runtimebiblioteker og hardware. Den anden maskine er ikke afprøvet.
