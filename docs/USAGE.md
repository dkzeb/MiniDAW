# MiniDAW alpha

## Build og start

Fra projektmappen:

```bash
./scripts/bootstrap.sh
./build/MiniDAW_artefacts/Release/MiniDAW
```

Dependencies er fastlåst i `dependencies.lock`. Første build henter Tracktion og JUCE og tager væsentligt længere end efterfølgende builds. Der bruges to build-jobs som standard; vælg eksempelvis `BUILD_JOBS=4 ./scripts/bootstrap.sh` på en større maskine.

På CachyOS/Arch kræves C++20-toolchain, CMake, Ninja, ALSA-, FreeType-, Fontconfig- og X11-udviklingsbiblioteker. JACK/PipeWire-backenden skal være tilgængelig på systemet. Appen er native C++ og bruger ingen browser-runtime. Den aktuelle Linux-UI skal også kunne fungere gennem XWayland; direkte Wayland-understøttelse er ikke lovet.

## Brugerfladens opdeling

Hovedvinduet samler menuen **File / Edit / Add / View / Options / Help**, transporten (knapper, tidsvisning i **HH:MM:SS.mmm** / **bar:beat:tick** / sekunder, **Playlist**, **Mixer** og **Piano roll**) øverst og playlisten med browser, tidslinje og sporinspektør nedenunder.

Tryk **F5** (eller **View → Focus Playlist**) for at fokusere playlisten. **F7** åbner piano roll for et valgt MIDI-clip. **View → Fullscreen mode (keep awake)** (eller **F11**) fylder det brugbare skærmområde med hovedvinduet, holder sekundære vinduer inden for arbejdsområdet med deres normale titellinjer og luk-knapper, og forhindrer maskinen og skærmen i at gå i dvale så længe tilstanden er aktiv. Browseren og sporinspektøren kan frigøres og dockes igen under **View**. Browseren kan også dockes til højre eller venstre.

## Optagelse

1. Åbn **Options → Audio / MIDI devices**, vælg enhed og bufferstørrelse.
2. Opret et audio- eller instrument-spor. Instrument-spor starter med 4OSC.
3. Vælg input i sporets mixerpanel; dette armerer sporet. **Options → Refresh inputs** opdaterer inputlisten efter enhedsændringer.
4. Aktivér **Monitor** hvis du ønsker softwaremonitoring. Audio-monitoring er deaktiveret som udgangspunkt.
5. Tryk **Record** eller R. Højreklik **Record** (eller brug **Options → Recording**) for **Count-in** (`Off` / `1 Bar` / `2 Bars`) og **Punch In/Out on Loop Region**. Stop bevarer optagelsen som clips. Ved loop-optagelse af audio kan takes vælges eller pakkes ud til sub-tracks via **Takes / Unpack** i Inspectoren. Gem projektet.

MIDI-input skal rutes til et instrument-spor for at være hørbart. Slå **Catch MIDI** til på kanalen i Inspector, Mixer (`MIDI`-knappen) eller Source Rack for straks at fange live MIDI (som standard fra **All MIDI Ins**, f.eks. et tilsluttet USB MIDI-keyboard som Komplete Kontrol S49) — højreklik på knappen for at vælge en specifik MIDI-port. Flere kanaler kan have **Catch MIDI** aktivt samtidig til layering. Et eksternt MIDI-output kan vælges med **sporets … → Output routing**. MIDI optages som noter/events; audio streames til filer.

## Arrangement og MIDI

- Importér eller træk audio/MIDI-filer ind i arrangementet. Importerede originaler kopieres til projektets `Media`-mappe.
- Klik på lanens venstre felt for at vælge den. Med **Snap** aktiv vælger gridknappen fra fjerdedele til 32-dele, inklusive trioler. Brush bruger clip-længde som gentagelsesafstand.
- Flyt clips ved at trække; trim ved at trække i venstre/højre kant.
- Klik på tidslinjens øverste lineal for at flytte playhead. **Clip → Split at playhead** deler valgt clip ved playhead.
- Dobbeltklik et MIDI-clip for piano roll. Dobbeltklik tomt arrangement for et nyt MIDI-clip.
- Piano roll: brug Pen til nye noter, højreklik for at slette, og træk note eller højre kant for placering eller længde. Velocity vises under nodenettet og ændres med Alt+musehjul over en note.
- Ctrl+musehjul zoomer tidslinjen; Shift+musehjul flytter visningen vandret; musehjul scroller spor.
- **Clip → Loop this clip** bruger valgt clips længde. **Clip → Apply short fades** tilføjer korte ind-/udtoninger på audio-clips.

## Taktart, skala og MIDI-værktøjer

- Vælg taktart i transporten. Ændringen gælder fra begyndelsen af takten ved playhead og frem til næste taktartsskift.
- Vælg kromatisk, dur eller naturlig mol i transportens skalamenu. Piano roll fremhæver skalaens toner. **Scale lock** begrænser tegnede og flyttede noter, når den er aktiv.
- **MIDI tools** anvender quantize, transpose eller humanize på markerede noter. Uden markering anvendes handlingen på alle noter i klippet. Vælg grid, strength og eventuel forsinkelse af de ulige gridtrin under Swing og vælg derefter **Apply quantize**.
- Skift til **Automation** i Piano Roll for at redigere parameterclips, der overlapper MIDI-klippet på samme lane. Opret først en automation-clip via playlistens **Add**-menu.
- Åbn en lanes **...**-menu for at vælge farve og ikon. Audio-clipmenuens **Normalize source** og **Reverse source** er afbrydelige clip-effekter i projektet. De arbejder på kildens fulde længde, og den importerede fil bevares.

## Sounds og presets

Brug højreklik i browseren til at åbne den lokale mappe **MiniDAW Sounds**. Læg egne lydfiler i roden eller i `Drums`, `Bass`, `Synths`, `Keys`, `Guitar`, `Orchestral`, `Vocals`, `FX` eller `Loops`. Højreklik en lydfil for at tilføje den til **Favorites**. Dobbeltklik for at importere, eller træk lydfilen ind i playlisten.

Tryk **Play** i browseren, mens projektets transport står stille. Menuen **Match project tempo when available** styrer tempo-match for filer med brugbare loop-metadata. Uden match afspilles originalt tempo. Projektets Play, Stop og Record afbryder audition.

Shift-klik et understøttet insert i Inspector og vælg **Save local preset**. Gem i `MiniDAW Sounds/Presets` eller en undermappe. Dobbeltklik et preset i **Sounds** for at indsætte det på valgt kanal. 4OSC-preset erstatter kanalens nuværende instrument.

## Mixer, instrumenter og inserts

Mixeren ligger i et separat flydende vindue (med **Always on top**-knap) opdelt i 3 dock-zoner (venstre, midte, højre) med **Master** fastgjort til venstre og 4 tomme standardkanaler. Åbn den med **Mixer**, **View → Mixer window** eller **F9** fra hovedvinduet. Klik på **Master**-striben for at tilføje Master-inserts (EQ, Compressor, Delay, Reverb m.m.) i Inspectoren. Kanaler med aktive sends viser kompakte drejeknapper (Send-knobs) nederst på kanalstriben. Vinduet kan flyttes, skaleres og lukkes uden at stoppe lyd; åbn det igen på samme måde. **Inserts** vælger sporet i panelet til højre. Hvert spor har sin egen kæde af instrumenter og effekter; nye instrumenter erstatter det eksisterende instrument, mens effekter placeres efter instrumentet og før volumen. Send-inserts kan ligge efter volumen.

Inspector-knapperne **EQ**, **Compressor**, **Delay** og **Reverb** opretter et internt insert første gang. Derefter slår knappen det første tilsvarende insert til eller bypasser det. **+ Insert / instrument** tilbyder interne plugins og scannede native plugins. Afkrydsningen bypasser/aktiverer et plugin; x fjerner det. Klik på navnet åbner editoren, Shift+klik giver omarrangering. Interne effekter har en parametereditor; eksterne plugins bruger egen editor eller en generisk editor. Sampleren åbner også en filvælger til lydfil (root note MIDI 60).

**Options → Plugin scanner** åbner VST3/LV2-scanneren. Scanning er sat til separat proces; plugins under afspilning kører i app-processen. Et plugincrash under afspilning kan derfor stadig lukke appen.

**sporets … → Create send / return bus** opretter et post-fader-send på det valgte spor og et return-spor på en ny bus. Sendets udgangspunkt er -12 dB; rediger det i send-pluginets parametereditor. Tilføj eksempelvis reverb på return-sporet. **sporets … → Output routing** kan sende et spor til master, et andet spor, MIDI-output eller ingen direkte output.

**sporets … → Freeze / thaw** bruger Tracktions individuelle track-freeze til at reducere løbende DSP. **sporets … → Add automation point** tilføjer et punkt for den valgte parameter med dens aktuelle værdi ved playhead. Flyt playhead, indstil ny værdi og tilføj næste punkt. Der er endnu ingen fuld grafisk automation-editor.

## Undo, redo og projekt-state

`Edit::state` er et JUCE `ValueTree`; typede properties bruger Tracktions/JUCEs `CachedValue` og automatable parametre. Alle projektoperationer bruger samme `Edit::getUndoManager()`. Navngivne transaktioner samler en brugerhandling. Undo/redo synkroniserer ændret plugin-state med motorens aktive parametre, så en tilbageført property også påvirker lyd.

**Edit → History** viser managerens faktiske undo- og redo-lister. Dobbeltklik for at gå gennem flere trin. Historikken gælder den åbne session og gemmes ikke som permanent versionshistorik. Nye ændringer efter undo opretter en ny gren og bortfalder den gamle redo-række.

Eksterne plugins' egne UI-handlinger er ikke universelt garanteret undo-bare. Plugin-state gemmes i projektet; det er en anden egenskab end fuld understøttelse af hvert plugins interne undo-system.

Space: play/pause. R: optag. Home: begyndelsen. Ctrl+S: gem. Ctrl+Z/Ctrl+Shift+Z: undo/redo. Delete: slet valgt clip. Tastaturgenveje ignoreres under tekstindtastning.

## Lagring og eksport

Gem skriver via en midlertidig fil og atomisk udskiftning. Tidligere projekt bevares som `.tracktionedit.backup`. Autosave skriver en recovery-version efter 30 sekunders ændret, stoppet session; projektet overskrives ikke. Ved åbning tilbydes nyere recovery. En recovery gemmer ikke den løbende optagelses sidste lyddata som et journaling-filsystem ville gøre.

**File → Export → Stereo WAV** renderer hele projektet til stereo 48 kHz/24 bit med to sekunders ekstra hale. **File → Export → MIDI file** renderer MIDI. Længere pluginhaler kræver endnu en eksportindstilling, som ikke er bygget. Freeze, eksport og enhedsændringer bør foretages mellem optagelser.

## Ressourceprofil

Der bruges højst to CPU-kerner til audio som udgangspunkt. Eco sænker playhead/meter-opdateringen til 10 Hz; normal tilstand bruger 20 Hz. Idle-UI tegnes ved ændringer, og bølgeformer caches. Dette erstatter ikke en test af den konkrete gamle maskine.

## Test og målinger

```bash
./scripts/test.sh
```

Testen bruger isolerede indstillinger og en hosted audio/MIDI-enhed; der kræves ikke et fysisk lydkort. Den bygger også et lille LV2-testplugin. Resultater og medier ligger i en ny mappe under `test-output/`.

`--ui-smoke /absolut/testmappe` åbner testkompositionen og skriver screenshots af workspace og piano roll. `--benchmark /absolut/mappe` måler 60 sekunders idle-CPU og RSS efter fem sekunders opvarmning og lukker bagefter. En isoleret settings-mappe kan vælges med `MINIDAW_STATE_DIR=/absolut/mappe`.

## CachyOS-pakke

Efter build: `cd packaging && makepkg`. Det er en lokal checkout-opskrift; den er ikke et publiceret AUR-pakkegrundlag. Den installerer ikke automatisk pakken. Projektets endelige distributionslicens skal vælges før offentlig udgivelse; tredjepartslicenserne er separate.

## Resterende arbejde

Denne udgave er en udviklings-alpha. Fysisk interface, MIDI-keyboard, loopback-latenstid, pluginvinduer på flere desktops og lange sessions på legacy-hardware kræver mere afprøvning. **MIDI Learn** er tilgængelig via `MIDI`-knappen (`Ctrl+M`), højreklik på Mixer/Inspector/plugin-knapper samt **Options → MIDI Mappings...** (gemmes i projektfilen). Comping/quick-swipe, inline automation-tegning på playlisten, CLAP og sandboxing af plugins under afspilning er endnu ikke færdige funktioner.

## Factory sounds, MIDI CC og clock

- **Browser → Sounds** viser factory one-shots, ACID-mærkede trommeloops på 90, 120 og 150 BPM og et sæt indbyggede startpresets. Brug mapperne under **MiniDAW Sounds** til egne filer.
- **Piano Roll → Automation → MIDI CC** vælger CC 0–127. Klik for at sætte en værdi på 16-delsgrid. Højreklik nær en eksisterende hændelse for at slette den. **Add binding** opretter et separat parameterclip på MIDI-klippets playlist-lane.
- Transportens link-ikon åbner **Send MIDI clock** for aktiverede MIDI-udgange. Aktivér den ønskede MIDI-enhed under **Audio / MIDI devices**, og rout et spor til porten, hvis porten skal bruges i projektet.
- Under **Sounds → Presets** accepteres .trkpreset som ren XML med én understøttet indbygget **PLUGIN**-state. .adv, racks og komplette track-presets står i backloggen.
- Samme menu kan følge **MIDI timecode (MTC)** fra en aktiveret indgang. Vælg indgangen med transporten stoppet. MTC synkroniserer position. MIDI beat clock-indgang og Ableton Link står stadig i backloggen.
