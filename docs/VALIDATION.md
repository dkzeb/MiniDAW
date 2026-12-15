# MiniDAW alpha: validering

Kontrolleret lokalt 13. december 2026. Udviklingsmaskinen er x86-64 med AMD Ryzen 7 7730U og 16 logiske CPU'er; den er ikke en legacy-reference-PC.

## Build og pakke

- CMake/Ninja Release-build består, med fastlåste Tracktion/JUCE-revisioner fra dependencies.lock.
- Browser, cURL og Airwindows er slået fra. ALSA samt JACK-backenden er bygget ind. x86-64/generic er angivet for appens kompilerede moduler.
- Lokal Arch/CachyOS-pakke er bygget med makepkg og undersøgt for indhold. Ingen systeminstallation er udført.
- En kompatibel CPU-instruktionsindstilling er ikke dokumentation for, at alle systembiblioteker eller alle tredjepartsplugins understøtter en gammel CPU.

## Motorintegration

`./scripts/test.sh` består med 19 PASS-kontroller. Den seneste testkørsel har egne indstillinger og en lille native LV2-fixture under test-output/20261213-200630.

Kontrollerne dækker:

- Hosted audio-input optaget til en faktisk 24-bit mono-WAV ved 48 kHz, med ikke-nul inputsignal og forventet varighed inden for én callbackgrænse. I den målte prøve blev 95.744 af de 96.000 processerede inputframes skrevet; første block/startgrænse er ikke en verificeret fysisk round-trip-justering.
- Hosted MIDI-note-on/off optaget som MIDI-clip.
- Navngiven ValueTree-transaktion, gain-undo og gain-redo med genskabt aktiv parameterværdi.
- Gem/genåbn med bevaret sporantal, MIDI-noter, mixer og instrument-/insertkæde.
- MIDI-undo og nondestruktivt clip-split.
- Native LV2-discovery, indlæsning som track-insert og bevaret parameter efter gem/genåbn (normaliseret værdi 0,25).
- Offline 48 kHz WAV-render med forventet længde og målbart instrument-audiosignal.

Hosted-testen pumper callbacken direkte; den er ikke en realtidstest af et lydkort eller en måling af xruns. LV2-parametre pumpes gennem den aktive audiovej før state-testen, så asynkrone host-/pluginopdateringer er anvendt.

VST3-hosting er kompileret ind, men et eksternt VST3-instrument og en bred pluginmatrix er ikke afprøvet. Separat proces er konfigureret til scanning; playback-plugins er ikke crashisolerede.

## Native UI

Appen er startet på skrivebordet. Toppen er efterfølgende ombygget til kategorimenuer og transport; mixeren er flyttet til et separat vindue. Faktiske komponent-snapshots er visuelt gennemset ved 1280×900 og 1024×700. Arrangement, bølgeformer, MIDI-clips, track-mixer, inserts og piano roll er vist. Snapshots af den opdaterede UI ligger i test-output/ui-refresh, inklusive flydende mixer og en timevisning over én time. Det dokumenterer layout og opstart, ikke en fuld manuel accepttest af alle menuer og dialogs.

## Ressourcer

Foreløbig måling før begrænsning af audio-kerner: ALSA gennem PipeWire, 44,1 kHz, 512 samples og to aktive outputkanaler. Efter fem sekunders opvarmning blev CPU målt over 60 sekunder: 6,399 % af én logisk kerne, RSS 44.876 kB og 565 ms fra vinduesoprettelse til vist vindue. CPU-målet på under 1 % blev ikke nået i denne konfiguration.

Standardantallet af audio-kerner er efterfølgende begrænset til højst to. Den afsluttende 60-sekunders måling med samme lydbackend gav **5,716 % af én logisk kerne**, **44.616 kB RSS (cirka 43,6 MiB)** og **540,7 ms opstart til vindue**. Det reducerer overhead lidt og består det foreløbige RAM-/opstartsmål; idle-CPU-målet på under 1 % er stadig ikke opnået. Ingen af tallene dokumenterer performance på en gammel PC. Målerapport: test-output/benchmark-two-cores/benchmark.txt.

## Udestående accept

Fysisk audio/MIDI, målt loopback-latenstid og recording-offset, 30 minutters multitrack-session, freeze/send/automation under belastning, pluginscanner-crash, ekstern VST3, pluginvinduer på flere desktops og ældre CPU'er er fortsat acceptgates. Peak-cache, timerfrekvens og resourcebudgetter bør følges, når disse workflows udbygges.
