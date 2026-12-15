# MiniDAW: research og implementeringsplan

Dato: 13. december 2026. Dette er den oprindelige udviklingsplan. En native alpha er nu implementeret; se README.md, docs/USAGE.md og docs/VALIDATION.md for faktisk funktionalitet og testresultater. Milepæle nedenfor er fortsat acceptmål og er ikke alle afsluttet.

## Produktretning

En fuld native Linux-DAW med en lille og direkte brugerflade. Primær platform er CachyOS; referenceprofilen foreslås som x86-64, to CPU-kerner, 4 GB RAM, integreret grafik og både indbygget audio og USB-interface. Den konkrete ældste målmaskine er endnu ikke valgt. 32-bit og ARM er ikke lovet.

Brugeren skal kunne optage en sang fra mikrofon, instrument og MIDI-keyboard, redigere den, tilføje instrumenter/effekter og eksportere et mix uden at være afhængig af netværk eller konto.

## Tracktion Engine: relevant, med en måleport først

Anbefalingen er at afprøve Tracktion Engine før vi skriver en egen DAW-motor. Upstream beskriver Linux-support og C++20. Motoren tilbyder audio/MIDI-optagelse, afspilning, transport, automation, rendering og plugin-delay-kompensation. UI skal vi selv bygge. Det reducerer især risikoen omkring timing, optagelse og routing, men beviser ikke, at en bestemt MiniDAW-konfiguration er let nok.

Vi kan vælge en meget lille UI uden at kopiere Waveforms layout. Avancerede funktioner skal ikke aktiveres blot fordi motoren har dem. Undersøg hvilke dele der faktisk kan udelades fra build/runtime; antag ikke, at alle subsystems kan slås fra.

| Kandidat | Fordel | Omkostning / beslutning |
| --- | --- | --- |
| JUCE + Tracktion Engine | Samlet sequencer- og recordingfundament; én UI/audio-teknologistak | Flere afhængigheder; ressourceforbrug og legacy-build skal måles. Førstevalg til prototype. |
| JUCE + egen sequencer | Mere kontrol over omfang og datamodel | Vi ejer diskstreaming, scheduling, recovery og delay-kompensation. Kun relevant hvis Tracktion er den målte flaskehals. |
| Egen Linux-motor + separat native UI | Maksimal kontrol over Linux-integration | Størst vedligeholdelse og integrationsarbejde; separat teknisk undersøgelse nødvendig før valg. |

Der findes ikke i denne undersøgelse sammenlignelige målinger, som dokumenterer, at Tracktion er lettere eller tungere end en egen motor i vores brugssituation. Vi bygger ikke en egen motor alene på en antagelse om performance.

## Foreslået arkitektur

- C++20, CMake og en fastlåst, indbyrdes kompatibel JUCE/Tracktion-revision. Ingen version er endnu valgt eller bygget.
- JUCE-baseret desktop-UI med CPU-tegning som udgangspunkt, uden krav om en moderne GPU. Test under både X11 og en Wayland-session, inklusive eventuel XWayland og pluginvinduer.
- Implementeret i playlist-alfaen: separat transport-, playlist- og mixervindue, der deler én aktiv Edit. Browseren bruger en separat, midlertidig Edit til lyd-preview, mens projekttransporten står stille.
- En lille MiniDAW-controller mellem UI og motor, med kommandoer for optagelse, spor, clips, routing og projektlagring. Motorens Edit er den autoritative sessionstilstand; undgå to konkurrerende kopier af hele projektet.
- Audio via JACK-klientvejen til PipeWire som primær CachyOS-integration; direkte ALSA som alternativ. PipeWire kan levere JACK-kompatible biblioteker. Det er ikke en påstand om en direkte PipeWire-backend i JUCE.
- MIDI-input/output via de valgte Linux-backends; verificer USB-keyboard, timestamps, sustain, pitch bend, MIDI-output og all-notes-off.
- Audio callback og workertråde adskilt fra UI. Disk-I/O, peakgenerering, scanning og eksport ligger uden for callbacken.
- Projektmappe med versionsmærket MiniDAW-manifest, motorens session, relative mediestier, originale optagelser, plugin-state og genskabelige peakcaches. Gem med midlertidig fil og atomisk udskiftning; journal/autosave og recovery må ikke overskrive eneste fungerende projekt.
- En separat scannerproces med timeout, crashregistrering, cache og mulighed for at deaktivere et problemplugin. Playback starter med plugins i app-processen for lav overhead; fuld crashisolering under playback er en senere, særskilt funktion.

## Plugins

| Format | Plan |
| --- | --- |
| Native Linux VST3 | Første vertikale snit: scan, indlæs, editor, MIDI, audio og state round-trip. |
| LV2 | Mål for v1. Den aktuelle JUCE-kilde har en LV2-hosting-option; bekræft den valgte revisions integration med Tracktion, editorer og nødvendige extensions. |
| CLAP | Efter v1 eller tidligere efter særskilt hostingprototype. clap-juce-extensions bygger plugins og angiver udtrykkeligt, at det ikke leverer JUCE-baseret CLAP-hosting. |
| LADSPA | Valgfri senere støtte til enkle Linux-effekter. |
| VST2 / Windows-plugins | Ikke en del af første release. Eventuel bridge undersøges separat med egne kompatibilitets- og ressourcekrav. |

Plugininstrumenter og effekter skal gemme parametre/state, kunne fjernes/omarrangeres, rapportere latency og håndtere manglende plugins uden at ødelægge projektet. En generisk parametereditor skal være mulig, hvis en plugin-UI ikke virker. Test delay-kompensation i parallelle signalveje og efter genåbning. Ukendte plugins kan selv kræve AVX eller meget RAM, selv om MiniDAW ikke gør.

## Brugerflade og funktioner

Én hovedskærm: transport øverst, kompakt sporoversigt til venstre, arrangement i midten, valgfri mixer/piano roll nederst og en browser, som kan skjules. Udgangspunkt 1280×720, tastaturgenveje, læselige kontroller og skalerbar tekst. Ingen konstant animation, blur eller store dekorative flader.

Første brugbare udgave:

- Audio: mono/stereo-optagelse, inputvalg, arm, monitoring, metronom/count-in, WAV-import og nondestruktive clips med flyt, trim, split, fades og gain.
- MIDI: optagelse, MIDI-import/eksport, piano roll, notevarighed, velocity, quantize, sustain og ekstern output eller plugininstrument. En lille intern lydkilde gør MIDI hørbar uden ekstern plugininstallation.
- Transport: play/stop/record, seek, loop, tempo, taktart, snap og tidslinje i takter og tid.
- Mixer: gain, pan, mute, solo, master, inserts og et lille sæt billige grundeffekter.
- Projekter: save/load, undo/redo, autosave, recovery, kopiering af eksterne medier ind i projektet og manglende-medie-dialog.
- Eksport: offline stereo-WAV med valgbart format og tydelig håndtering af pluginhaler.

Fuld v1 tilføjer punch/loop-optagelse med takes, busser/sends, automation af gain/pan/pluginparametre, freeze/unfreeze, bounce, stems og MIDI-learn. Avanceret timestretch, score-editor, video og clip-launcher ligger uden for v1.

## Ressourcebudgetter og legacy

Følgende er foreløbige acceptmål, ikke resultater eller garantier. Mål på den udvalgte svage reference-PC med release-build og dokumenteret CPU-governor, audioenhed og desktopmiljø.

| Måling | Foreløbigt mål |
| --- | --- |
| Tomt projekt, ingen plugins | Under 150 MiB RSS, efter opvarmning; delte biblioteker oplyses separat ved behov |
| Idle CPU, vindue synligt | Under 1 % af én logisk kerne i gennemsnit over 60 sekunder |
| Varm opstart, uden fuld pluginscan | Under 2 sekunder til brugbar UI |
| Grundsession | 16 mono-WAV-spor fra disk, 48 kHz, 256 samples, ingen eksterne plugins: 30 minutter uden observerede xruns |
| Optagelse | To samtidige audioinput plus MIDI, 30 minutter uden tabte events/audio; også under scrolling og projektgemning |
| UI | Meters cirka 20 Hz; kun synligt indhold opdateres, ingen vedvarende højfrekvent repaint i idle |

256 samples ved 48 kHz svarer til 5,33 ms per buffer, ikke den samlede round-trip-latency. Mål faktisk round-trip med loopback, og verificer optagelsesplacering og latency-offset. Registrer callback p95/p99/maksimum, xruns og diskbelastning; CPU-gennemsnit alene er utilstrækkeligt.

Byg en kompatibilitetsvariant uden AVX/AVX2 og uden march=native. Kontroller også underafhængigheder og distributionsflags: en CachyOS-optimeret pakke kan have en højere CPU-baseline end selve programmet. Appens baseline gør ikke hele operativsystemet kompatibelt med en gammel CPU. Afklar konkret CPU og installeret CachyOS-variant før support loves.

Low-power-tilstand reducerer meter/repaint-rate, peakopløsning og baggrundsarbejde. Freeze/bounce skal aflaste dyre instrumenter. HDD-tests skal bruge diskstreaming med afgrænsede caches frem for at læse hele sessionen i RAM.

## Implementeringsrækkefølge og stopkriterier

1. **Teknisk prøve og enginebeslutning.** Pin kompatible dependencies; byg minimal native app med devicevalg, transport, WAV-streaming, audio/MIDI-recording og ét VST3-plugin. Test LV2 separat. Lever benchmarkrapport og reproducerbare sessioner. Hvis målene fejler, profiler UI, disk og motor hver for sig, forsøg afgrænsede forbedringer og vurder først derefter alternativ motor. Licensmodel og konkret referencehardware afklares her.
2. **Pålidelig audio-recorder.** Arm/monitor, metronom, spor, waveform, save/load, recovery og WAV-eksport. Gate: 30 minutters rigtig optagelse, genåbning og korrekt sampleplacering; simuler afbrudt lagring og enhedsfrakobling.
3. **Arrangement og MIDI.** Clipredigering, undo/redo, piano roll, instrumentrouting og MIDI-filer. Gate: MIDI round-trip, sustain/note-off ved stop/seek og bevaret timing efter genåbning.
4. **Pluginhost og mixer.** Scanner, blacklist, pluginvinduer/state, VST3 og LV2, inserts, gain/pan/mute/solo. Gate: kendt lille plugin-testmatrix, scannercrash uden appcrash, manglende plugin og test af latency-kompensation. Playbackcrashisolering er ikke lovet.
5. **Komplet v1-workflow.** Takes/punch, sends/busser, automation, freeze, bounce og stems. Gate: sangprojekt indspilles, redigeres, gemmes, genåbnes og eksporteres på reference-PC'en.
6. **CachyOS-leverance.** PKGBUILD, desktopfil, ikon, versionsoplysninger og reproducerbar buildvej. Test installation på en ren maskine og CPU-baseline; dokumenter PipeWire/JACK og ALSA. AppImage kan undersøges bagefter.

Test automatiseret dér, hvor det fanger reelle fejl: clip-/tempoændringer, undo, projektmigration/recovery, MIDI-timing og offline audio/latency. Test faktisk lydinterface, pluginvinduer og Wayland/X11 manuelt. Ingen performancepåstand baseret på udviklermaskinen alene.

## Licensbeslutning

Tracktion Engine angiver GPLv3-eller-senere/commercial. JUCE har en selvstændig licens; aktuel master angiver AGPLv3/commercial. Antag derfor ikke, at en generel GPLv3-etiket alene dækker en vilkårlig kombination af aktuelle versioner. Gennemgå de præcise valgte revisioners vilkår og tredjepartsafhængigheder før distribution; vælg en kompatibel open source-model eller passende kommercielle licenser. Ingen projektlicens er valgt her, og ingen kommercielle priser antages.

## Kilder undersøgt

- [Tracktion README: platforme, C++20, JUCE-modul og separat licens](https://github.com/Tracktion/tracktion_engine)
- [Tracktion featureliste: optagelse, MIDI, plugins, rendering og UI-afgrænsning](https://github.com/Tracktion/tracktion_engine/blob/develop/FEATURES.md)
- [Tracktion licens](https://github.com/Tracktion/tracktion_engine/blob/develop/LICENSE.md)
- [JUCE licens på master](https://github.com/juce-framework/JUCE/blob/master/LICENSE.md)
- [JUCE host-options, herunder VST3 og LV2](https://github.com/juce-framework/JUCE/blob/master/modules/juce_audio_processors_headless/juce_audio_processors_headless.h)
- [CLAP-extensions: ingen JUCE-hosting](https://github.com/free-audio/clap-juce-extensions)
- [PipeWire pw-jack: JACK-kompatibilitet](https://docs.pipewire.org/page_man_pw-jack_1.html)

Kilderne er levende upstream-sider læst på ovenstående dato, ikke låste dependencyversioner. Context7 blev også konsulteret for Tracktions device-/transportintegration. Ingen kilde gav hardwaremålinger for MiniDAW.
