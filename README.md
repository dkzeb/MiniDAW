# MiniDAW

En let, native C++-DAW til CachyOS og anden Linux, bygget med JUCE og Tracktion Engine. Ingen browser-runtime.

**Status: kørende udviklings-alpha.** Release-build og lokal Arch/CachyOS-pakke er bygget. Fysisk optagelse og legacy-hardware er endnu ikke godkendt gennem en længere hardwaretest.

## Start

```bash
./build/MiniDAW_artefacts/Release/MiniDAW
```

Første build fra kildekoden:

```bash
./scripts/bootstrap.sh
```

## Implementeret

- Audio- og MIDI-optagelse, inputvalg, arm og monitoring.
- Separat playlistvindue (F5) med dockbar browser og sporinspektør, WAV-bølgeformer, MIDI-preview, import, clip-flytning, trim, split, fades, loop og justerbar snap.
- Piano roll med noter, længde, pitch og velocity.
- Flydende mixervindue (F9) med kanalstriber og master, gain, pan, mute/solo, instrument og inserts pr. spor.
- Kategoriserede dropdown-menuer, lokale spor-/clip-handlinger og transport med timecode, takter/beats/ticks og sekunder.
- Interne instrumenter/effekter samt VST3- og LV2-hosting, separat pluginscanner, bypass, omarrangering og pluginvinduer.
- Taktartsskift pr. takt, projektets skala, MIDI-quantize med strength og swing, transpose og humanize.
- Lokal Sounds-browser med favoritter, MiniDAW-presets og lyd-preview med tempo-match, når filens loop-metadata kan bruges.
- Send/return-busser, output-routing, freeze/thaw og enkle automationpunkter.
- Ét fælles ValueTree-baseret undo/redo-system med navngivne transaktioner og synlig historik.
- Projektlagring, backup, autosave/recovery og WAV/MIDI-eksport.
- Eco-tilstand, cachede bølgeformer, begrænset tegning og kompatibel x86-64-build uden et eksplicit AVX-krav.

Lokalt målt: cirka 43,6 MiB RAM og 0,54 sekunder til vist vindue i tomt projekt. Idle-CPU var 5,7 % af én logisk kerne og kræver mere optimering for at nå målet på under 1 %. Dette er målt på en Ryzen 7 7730U, ikke legacy-hardware.

19 automatiserede motorkontroller består, herunder hosted audio/MIDI-optagelse, parametertilstand, native LV2 og faktisk WAV-rendering. VST3 er kompileret ind; en ekstern VST3-pluginmatrix er ikke afprøvet. Se [validering](docs/VALIDATION.md) for præcise målinger og grænser.

Se [brugervejledning](docs/USAGE.md), [plan og research](docs/PLAN.md) og [projektregler](AGENTS.md). Hele Tracktions featurekatalog er ikke eksponeret; blandt andet comping, fuld automation-tegning, MIDI-learn-UI, CLAP og stemeksport udestår.

Endelig distributionslicens er endnu ikke valgt. De fastlåste tredjepartslicenser gælder separat; pakken er til lokal afprøvning.
