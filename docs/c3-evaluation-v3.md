# Studio Grand midrange comparison

See the [next evaluation](c3-evaluation-v4.md) for signed spectrogram differences and the revised bass response.

[Listen and switch takes](../test_samples/c3-midrange.html) | [Revised WAV](../test_samples/yamaca-c3-studio-grand-v3.wav) | [Editable project](../test_samples/yamaca-c3-studio-grand-v3.ssk) | [Previous report](c3-evaluation-v2.md)

Choose **Midrange** and switch between 1 (recording), 2 (previous Studio Grand) and 3 (revised Studio Grand). Listen for the sustained lower notes behind the repeated high strikes. The three clips play at their original levels. The 51 strokes, preset controls, centered pan, strength and ten-second trim are unchanged. The 8,164-byte project replays both stereo channels exactly from the strokes. It requires the updated app.

## Changes to the instrument

The strings that are slightly off the main pitch ring longer and beat at different rates. The soundboard uses two short delays of the modeled string signal and slowly varying gains to scatter some of that energy around the played frequencies. A filter limits high-frequency spill. The resulting spread follows the note through sustain and release. Lower **Unison** for less beating and **Resonance** for less spread.

The change is strongest for notes beginning at or below 520 Hz and fades out by 1200 Hz. The midrange partials get a small gain increase with less emphasis on the second harmonic at high pressure. Older strokes preserve their original engine. Select **Keys > Studio Grand** for the revised preset.

![Same passage at 0.7 to 3.6 seconds, previous above and revised below](../test_samples/c3-v3-change.png)

## Measurements

The overall levels are -17.65 dBFS for the recording, -17.92 for the previous render and -17.64 for the revision. The revised peak is -0.76 dBFS. The correlation of stereo RMS levels in 100 ms blocks stayed at 0.906.

| Band | Recording level | Previous level | Revised level | Recording texture | Previous texture | Revised texture |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 250-500 Hz | -21.13 | -22.62 | -21.54 | -11.40 | -14.73 | -11.48 |
| 500-1000 Hz | -26.62 | -27.84 | -26.78 | -10.77 | -13.62 | -10.92 |
| 90-720 Hz | -18.18 | -18.41 | -18.12 | -12.88 | -17.24 | -13.61 |
| 720-2000 Hz | -26.82 | -27.53 | -27.28 | -13.30 | -16.27 | -14.96 |

Level is integrated band power in dBFS. Texture here measures how concentrated the spectrum is. Each frame gives a median bin power relative to its band mean in dB, then the median is taken over time. A less negative number generally means more energy between peaks. This includes room sound, background noise, overlapping notes and movement. Two signals with the same ratio can sound different.

![Yamaha recording above and revised Studio Grand below](../test_samples/c3-v3-midrange.png)

## What remains

- **Movement.** The middle notes still change more slowly than the recording in some ranges. In 500-1000 Hz the median change in spectral shape over 100 ms rose from 0.332 to 0.359 against 0.418 in the recording. In 250-500 Hz it rose from 0.280 to 0.311 against 0.308. The measurement is the Euclidean distance between unit-length magnitude spectra. It responds to other notes starting and stopping as well as individual strings.
- **Local timing and dynamics.** The mean absolute error in frame levels improved from 3.64 to 3.23 dB at 250-500 Hz and 3.98 to 3.86 dB at 500-1000 Hz. In the broader 90-720 Hz band it rose from 1.41 to 1.56 dB. Matching the average spectrum leaves differences from the approximate transcription, unknown pedaling and room.
- **High notes.** The two measured pitch centers 300-400 ms after the strikes remained within 0.02 dB of the previous take. The opening 4-8 kHz band is still about 8.8 dB above the reference. During the loud passage this band is about 0.9 dB below the reference. See the [upper midrange](../test_samples/c3-v3-upper.png) and [overview](../test_samples/c3-v3-overview.png).

A separate Studio Grand check repeated a one-second 330 Hz stroke at strengths 0.2, 0.4, 0.6, 0.8 and 1. The strongest frequency remained 330 Hz in every case. RMS increased monotonically through -30.72, -24.50, -20.47, -17.84 and -15.74 dBFS. These are synthesized gestures. The test did not involve a physical tablet.

## Reproduction

The analysis uses a 48 kHz stereo power average, an 8192-sample Hann window, a 16384-point FFT and a 20 ms hop with complete frames. The standalone viewer samples a denser time grid, so its numbers can differ slightly. Run from the repository root with the local source clips and transcription. Choose a fresh stem if the output already exists.

```powershell
.\build\Release\stroke_performance_bench.exe --score test_samples/yamaca-c3-studio-grand.txt "Studio Grand" test_samples/yamaca-c3-studio-grand-v3 10
python spectrogram/midrange.py test_samples/yamaca-c3-studio-grand-v3.wav
python spectrogram/c3_checks.py test_samples/yamaca-c3-studio-grand-v2.wav test_samples/yamaca-c3-studio-grand-v3.wav
python spectrogram/scope.py test_samples/yamaca-c3-reference-10s.wav test_samples/yamaca-c3-studio-grand-v3.wav --low 90 --high 1090 -o test_samples/c3-v3-midrange.png
python spectrogram/c3_listen.py --midrange
```
