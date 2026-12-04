# OGV Pitch Shifter

Real-time pitch shifter voor elke DAW (VST3, AU en Standalone), gebouwd naar het voorbeeld van FL Studio's **Pitch Shifter**.

Site: https://dutchpuma.github.io/OGVPitchShifter/

## Bouwen

Dubbelklik op **Build OGV Pitch Shifter.command**, of in Terminal:

```
./build.sh             # snel, alleen voor deze Mac
./build.sh --release   # Apple Silicon + Intel (voor een installer)
```

Installer voor andere Macs: dubbelklik op **Maak Installer.command**
(of `./installer/mac/make_installer.sh`). Die maakt een release-build (Apple Silicon + Intel)
en zet `OGVPitchShifter-<versie>-mac.pkg` in `dist/`, met keuze uit VST3, AU en de Standalone-app.

JUCE wordt gezocht in `~/JUCE`, net als bij Vocal Rack en OGV Pitch.
Na het bouwen staat de plugin meteen in `~/Library/Audio/Plug-Ins`.

## Wat zit erin (zelfde als FL's Pitch Shifter)

**Twee engines** (tabs links, ze draaien niet tegelijk):

| Voice (stem / monofoon) | Music (granular / polyfoon) |
|---|---|
| Pitch -12..+12 halve tonen | Pitch -12..+12 halve tonen |
| Formant (schuift de klankkleur: groter/kleiner) | Duration (lengte van een grain) |
| Formant Correction 0% = natuurlijk, 100% = formanten schuiven mee | Density (1 = tremolo, 2 = 50% overlap, ...) |
| Pitch mode: Relative / Absolute (alles naar C4, C5 of C6: robot) | Jitter (willekeurige grain-timing) |
| Pitch detector: Fast (28 ms) / Accurate (56 ms) | Rand (willekeurige startpositie) |
| Analysis channel: Left / Right / Left+Right | |

**X/Y-pad**: Pitch (verticaal) × Formant of Duration (horizontaal), met spectrogram erachter (Slow / Medium / Fast, Mono).
Linksklik = glijden, rechtsklik = springen, dubbelklik = reset.
De Pitch-schuif pauzeert per halve toon; via de pad kun je vloeiend tussen halve tonen.

**Delay**: tijd in ms of in tellen (**T** = tempo sync), Feedback en drie modes:
- **Post**: eerst delay, dan shift (eerste shift na één delay)
- **Pre**: eerst shift, dan delay (elke echo verder geshift; mooi voor harmonieën en "stijgende echo's")
- **No shift**: gewone delay zonder pitch in de feedback

**Mix**: 0% = droog, 100% = alleen pitch-shifted. 50% is ideaal voor een tweede stem.

19 fabriekspresets (Octave Up/Down, Chipmunk, Monster, Harmony 3rd/5th, Robot C5, Rising Echo, Music Shimmer, ...).

## Techniek

- Voice: PSOLA (pitch-synchroon): per stembandtrilling een stukje knippen en opnieuw neerleggen. Formanten en adem blijven natuurlijk. Op Pitch 0 gaat het signaal onbewerkt door. Latency ±54 ms, wordt automatisch aan de DAW gemeld.
- Music: granular delay-line shifter met WSOLA-uitlijning (grains sluiten op elkaar aan), geen latency.
- Pitch-detectie: YIN op ~11 kHz.
- De DSP zit los van JUCE in `Source/DSP/` en wordt getest met `tests/render_test.cpp`
  (sinus-tests: alle modi zitten binnen 1 cent van de juiste toon).
