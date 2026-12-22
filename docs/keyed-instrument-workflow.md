# Fitting a keyed instrument from a recording

## Start here in a new session

Work on `instrument-rebuild` unless directed elsewhere. Read the repository instructions and [README](../README.md). Check git status first. The accepted C3 listening baseline is the Focus comparison. Keep its original stroke lists fixed when comparing changes to synthesis. The [evaluation history](note-guesser-evaluation.md) and [recording guide](instrument-recording-tuning.md) explain how the test set and piano model evolved.

The app's unit of sound is an editable stroke. Preserve the waveform barrel, other drawing modes and pressure behavior. Audio analysis belongs in the offline tools. A fitted preset contains instrument and recording settings only. Keep recordings, listening pages, plots and generated projects in ignored local folders. Never bake an audio clip, impulse response, spectrogram, performance-specific notes or correction curve tied to a phrase into the preset or project.

## One recording to a first preset

From the repository root use Python with NumPy and Pillow, FFmpeg on PATH, and the Release stroke bench. Use the README build instructions for a clean checkout. These commands assume a configured Windows build.

```powershell
cmake --build build --config Release --target stroke_performance_bench --parallel
python spectrogram/key_fit.py test_samples/new-keys.wav --name "Keyboard study 01" --output test_samples/keys-01
```

The default takes the first ten seconds. Choose an audible, representative passage with `--start 12.5 --duration 8` for recordings with an intro, speech or silence. Use one to ten seconds, a fresh output directory and a unique short name. The excerpt is trimmed to whole 10 ms frames. Two render workers run by default. Use `--workers 1` for lower concurrent memory use. `--renderer` accepts a different build path. A full fit runs many actual synth previews and a slower save/reopen check. It does no work in the app's audio or drawing threads.

The tool can operate from the recording alone. It runs the existing piano-based transcription, estimates overlapping pressures, compares alternative chords, then freezes the selected score. A known or reviewed score can replace this stage via `--score path/to/score.txt`. Each row holds clip-relative seconds for start and lift, frequency in Hz and strength in (0,1]. Keep the same file for further voicing experiments. `--transcriber` changes the voice used to propose chords and estimate pressure. It defaults to C3 Close. It is independent of the final instrument choice. If a non-piano model wins, check a second transcription with that voice before attributing residuals to the engine.

The fitter screens 15 factory voices including acoustic and electric pianos, organs and harpsichord. It searches discrete combinations of controls on the winning voice, keeping the best result so far after each stage. It can retain the factory voice unchanged. To test only a specific model pass `--base "C3 Close"` or repeat the flag for a shortlist. This is a greedy search in the existing models. It cannot invent a new synthesis algorithm, identify a physical room, or guarantee that the selected factory name is the recorded instrument. On mono input the factory room and microphone settings stay fixed. A copied stereo channel carries no placement evidence.

## Deliverables and acceptance checks

- Open `review.html` locally. Take 1 is the recording, 2 the best factory baseline and 3 the selected variation when one improved the fit. The labels include trial indices. If the factory wins, 2 is marked Factory win. Compare by ear at matched loudness, switch with number keys, try mono, drag a loop across attacks, rank takes and copy the comments. Never share a page externally without permission as it embeds the source excerpt.
- Read `summary.md` and `segments.csv` for global gains, local regressions and suspicious attacks. Inspect `before.png` and `after.png` with their JSON sidecars. Orange indicates missing energy and blue excess energy. The maps span 25 Hz to 4 kHz. Check higher frequencies separately with [Spectrogram](../spectrogram/README.md).
- `report.json` records all trials, base names, overrides, control stages, scores, clipping counts and selected index. Positive entries in `bias_db` indicate excess energy. The bands are 25-125, 125-250, 250-500, 500-1000, 1000-2000 and 2000-4000 Hz. Attack CSVs show signed differences around the fundamental, second and third harmonics in the first 120 ms. NaN means unavailable. A nearby note can contribute to the same bin. Levels CSVs show signed 50 ms differences relative to whole-take RMS.
- `score.txt` is the performance and `preset.ini` is one native instrument.custom line produced via the preferences serializer. The fitter leaves the user's settings untouched. Open `project.ssk` directly to inspect the editable reconstruction. `project.wav` is a separate preview. The bench verifies the loaded preset controls and exact stereo equality across project save/reopen. The fitter checks the exported WAV against the winning preview within three 16-bit steps, allowing omitted trailing silence. Look for `project_max_error` in the report to confirm completion.
- To audition a preset on another score, run the command below. To install it in the instrument list only when requested, close the app, back up the active preferences file, check for a unique family/name, and append just the custom line in the same encoding. Never replace preferences with the fragment. See [preferences locations](user-guide.md).

```powershell
build/Release/stroke_performance_bench.exe --preset-score test_samples/keys-01/score.txt test_samples/keys-01/preset.ini test_samples/keys-01/recheck 10
```

Use the actual duration from the report and a new output stem. For independent validation choose an unused passage with different dynamics and registers, derive one score for it and render both the original base and the fitted fragment against that score. Use `--score` in place of `--preset-score` and a quoted factory name in place of the fragment for the base render. Compare the two WAVs to the same aligned reference excerpt. Do not refit on the validation passage. Report which material informed tuning and which was held out.

## How to diagnose an error

1. Verify the onset times, key identities and number of simultaneous notes first. Check original, assisted, combined and local in the transcription folder. An extra key can imitate an overtone and reduce spectral error. A repeated rise can be unison beating. Keep alternative scores as separate listening takes.
2. Check the fundamental and overtones independently. In the close C3 example, attacks around 8.30 and 8.545 s had roughly correct fundamentals near 551 Hz but about 11 dB excess near twice that frequency. Lowering pressure obscured the key. Softer hammer settings were more useful. Try the [attack comparison](../spectrogram/README.md) to distinguish pressure, timing, tuning and hammer color.
3. Compare onset energy with the preceding and following windows. If later notes disappear, render only the earlier strokes with their original lifts and measure the carryover. Separate string sustain, pedal and release from resonance, internal width and added room reflections. Test each independently. Width is a cue, not an estimate of frontal localization or room volume.
4. Keep the performance fixed during instrument tests. Review at least two registers, different pressures, dense and sparse passages, and several recording environments before changing a shared model. A persistent error across them is stronger evidence than the best match to one chord. Use a separate version for any incompatible voice change. Keep deterministic seeds and previously saved strokes reconstructable.
5. Inspect `src/InstrumentPresets.cpp` for factory settings and controls, `src/GrandPiano.h` for string modes and board diffusion, `src/Instrument.cpp` for microphone placement and room, and `src/AudioKernels.h` for shared output. For DSP changes follow the repository GPU and performance procedures, including CPU fallback and full versus incremental checks in [performance notes](stroke-synthesis-performance.md).

## Metric limits

The objective in `spectrogram/key_metrics.py` starts with relative magnitude error from RMS-matched stereo spectra, 100 ms windows every 10 ms through 4 kHz. It adds bounded penalties for texture, attack strength, overtones, dynamics, between-attack energy, quiet passages, stereo side energy and 4-8 kHz energy. The weights are engineering heuristics based on listening feedback. They have no calibrated perceptual interpretation. Compare loss only within the same clip, score and metric version. A lower composite can coincide with higher magnitude error or worse localization. Texture is measured using a spectral floor. Most local dB penalties cap each error at 20 dB. The notebook instead uses FFmpeg integrated loudness with one common target and peak headroom. A short loop retains the full-clip gain.

## Smoke test without external audio

```powershell
build/Release/stroke_performance_bench.exe --score spectrogram/fixtures/reed.txt "Reed Piano" build/reed-reference 4
python spectrogram/key_fit.py build/reed-reference.wav --name "Reed study" --output build/reed-result
```

This creates a reference from a known eight-note score, then withholds the score from the fitter. The initial trial recovered all eight pitches including the final triad and selected Reed Piano. Holds and pressures were approximate. It is a functional test within the engine's own sound family.

## First evaluation

On the original ten-second close Yamaha excerpt the automatic path selected C3 Close and 61 strokes. The best trial used Hammer 0.38, Brightness 0.82, Expression 0.48, Impact 0.11, Room mix 0.35, Room size 2.8 m, Damping 0.65 and Room width 0.9. Loss fell from 0.6889 to 0.6791 and magnitude error from 0.5236 to 0.5161. Error increased at 4-6 and 8-10 seconds. The 4-8 kHz error rose from 5.11 to 5.92 dB. At 6.045 and 7.50 seconds, G4's second partial remained over 12 dB high. Recheck the underlying notes before changing the engine.

On a separate developmental showroom trial with the fixed 103-stroke score, the loss fell from 0.8256 to 0.8017 while magnitude error rose from 0.5575 to 0.5605. Neither clip is a blind assessment of a new piano. Keep the existing C3 factory defaults until a listening comparison supports a change.

## Reproduce historical tests

```powershell
python spectrogram/replay_focus.py --output test_samples/focus-replay
python spectrogram/score_check.py test_samples/chopin-ballade-1
python spectrogram/score_check.py test_samples/chopin-ballade-1 --preset "C3 Close"
python -m unittest discover -s spectrogram -p "test_*.py"
ctest --test-dir build -C Release --output-on-failure
```

Focus needs the two local files `test_samples/yamaca-c3-reference-10s.wav` and `test_samples/yamaha-c3-conservatory.wav`. Its 21 takes are generated from the same two references and the archived score groups in `spectrogram/fixtures/c3/focus.json`. Groups may use different controls to isolate hypotheses. They are listening tests, not single-preset solutions. The plain close.txt, treble.txt and showroom.txt are the fixed version 3 scores before those edits. For the prior room experiment the listener favored Showroom 6 for most passages, 4 at the opening and 7 at 6-8 s. Treble End 5 and Close 6/7 were useful comparisons. These numbers refer to the earlier room experiment. Focus puts the prior comparison on key 2. The Focus set was accepted as a baseline without a declared winner for each passage.

To recreate the Ballade corpus on another machine, copy `spectrogram/fixtures/ballade` into a new `test_samples/chopin-ballade-1` folder. Put the supplied Frank Levy MP3 there. Run the copied split.py, then index.py. The listening page also expects local scan images pages/pdf-04.png through pages/pdf-13.png. The score checker needs only annotations.json and clips. See the [fixture notes](../spectrogram/fixtures/ballade/README.md) for label provenance. No ONNX model is needed to run the regression. At sensitivity 1 and 60 ms tolerance, expect 296 of 462 top choices with the revised detector and 314 with C3 Close proposals on the original build. These are development clips.

For a handoff, record the git revision, renderer configuration, file and excerpt, model and exact changes, score path, before and after errors, worst regressing segments, tests run, remaining listening questions and links to local outputs. Keep automated results separate from listener choices.
