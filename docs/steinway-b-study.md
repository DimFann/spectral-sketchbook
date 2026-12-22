# Steinway B Study

Select **Instrument > Keys > Steinway B** in the rebuilt app. This is a first approximation to one recorded performance. All sound comes from the existing C3 modal engine and normal editable strokes. The preset adds no samples, rendering paths or project fields.

## Recording and fit

The local reference is the supplied 126.073 s stereo WAV under `test_samples/steinway-b`. The open lid and treble-side view suggested a treble-side recording as a candidate. The carpeted showroom is an assumption. The camera position cannot establish where the microphones were. Treat the distance, damping and span controls as listening settings.

Five ten-second excerpts were cut at 0, 32, 55, 98 and 115 seconds. The first, third and fourth were used to fit the preset, spanning the quiet opening, a transition with bright attacks and a denser passage. The other two were reserved for evaluation. Each score was extracted once with C3 Close assistance. Two C8 guesses at 57.605 and 58.540 seconds had very weak fundamentals in the reference, outside the pressure fitter's 4 kHz analysis range. They were removed before the final comparison. All candidate renders used the same pitches, levels and holds for each excerpt.

The search compared eight acoustic piano presets, then varied voicing, decay, room, microphone, pressure response, stereo spread and board settings. It minimized the equal-weight mean of the [keyed fitter](keyed-instrument-workflow.md) loss plus 0.004 times mean absolute six-band bias capped at 15 dB per band and 0.002 times stereo balance error. Trial 36 of the 44 trials (zero-based) was selected. The settings in `src/InstrumentPresets.cpp` match its render on every excerpt.

| Source seconds | Use | Strokes | C3 Close error | B Study error |
|---|---|---:|---:|---:|
| 0-10 | Fit | 32 | 0.5379 | 0.5275 |
| 32-42 | Check | 55 | 0.5211 | 0.5105 |
| 55-65 | Fit | 78 | 0.6457 | 0.6416 |
| 98-108 | Fit | 124 | 0.5073 | 0.4982 |
| 115-125 | Check | 70 | 0.5422 | 0.5360 |

These are RMS-matched spectral errors through 4 kHz. The stereo side energy moved closer to the recording, although overall channel balance error increased in every passage. The broader loss improved on the first check from 0.7128 to 0.6884 and worsened on the ending from 0.8237 to 0.8498. The final chord decays too soon. Extending four strokes after evaluation improved the last two seconds' spectral error from 0.850 to 0.698. That experiment changes only the performance and is excluded from the table. The score is estimated by ear-independent audio analysis and has no verified key labels.

## Local comparison

Open `test_samples/steinway-b/study/review.html`. Take 1 is the recording, 2 is C3 Close and 3 is Steinway B (labeled B Study). The remaining takes compare alternative settings. On the ending, take 7 extends the four holds. All listening takes use a common -24 LUFS target with full-clip gains preserved in shorter loops. The opening has about 2.6 seconds of lead-in.

The local study folder contains trials.json, results.json and the preset.ini fragment for the bench. Do not add the fragment to preferences if the factory preset is present. Each numbered subfolder holds checked.txt, the verified steinway.ssk and steinway.wav, before and after spectrograms, and per-attack CSVs. The ending also has longer.ssk and its score. For a future model change, use the same checked score and render into a new stem. For example, from the repository root with the local fixtures present, run

```powershell
build/Release/stroke_performance_bench.exe --score test_samples/steinway-b/study/32/checked.txt "Steinway B" build/model-b-check 10
python spectrogram/fit_patch.py test_samples/steinway-b/study/32.wav test_samples/steinway-b/study/32/checked.txt "Steinway B" --duration 10 --diff build/model-b-check-diff.png
```
