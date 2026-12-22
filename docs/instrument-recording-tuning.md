# Tuning a synthesized instrument to a recording

The useful result is a playable preset. A reference performance gives us pitches, gestures and acoustic clues. The project must still reopen and play from the strokes alone, including on a machine without the recording. Keep three things separate throughout the work.

| Variable | Examples | How to isolate it |
| --- | --- | --- |
| Performance | Onset, pitch, pressure, duration, release | Hold the instrument and listening position fixed while editing the score. |
| Instrument | Hammer, string losses, body modes, detuning | Replay an unchanged score through each candidate. |
| Recording | Perspective, direct sound, stereo, wall reflections | Keep the instrument fixed. Change one recording control at a time and listen in stereo and mono. |

## 1. Prepare the reference and the check passage

Use the original stereo source. Record its filename, start time, duration and any trims. Keep the lead-in. Extract a short phrase you can listen to repeatedly and a different passage including other notes. Reserve a third, untouched recording for a stronger test if available. The C3 work used 0-2 seconds for fitting and 2-4 seconds as a second check. We consulted both during development, so neither is a blind accuracy test.

Log what you actually know about microphone position, instrument orientation, walls, open lids and soft coverings. A photo may show the keyboard angle without showing where the microphones were. Treat inferred distances as starting values. Phone processing, compression, noise and multiple microphones can all affect the recording.

## 2. Establish a score you can challenge

1. Locate attacks using short windows and spectral increases. Compare energy before, during and after each onset. A horizontal ridge that continues through an attack can belong to the previous note.
2. Use longer windows to inspect the spacing of partials. A strong ridge can be the second, third or fourth harmonic. Test the lower common fundamental even when it is weak. Require independent rising peaks before adding a simultaneous key.
3. Audition multiple pitch candidates, a steady pitch guide and silence. In [Note Guess](../spectrogram/README.md#note-guess), use **Until next attack** for crowded passages. The five weights are relative support among the listed options. A split vote is a reason to inspect the event. It cannot establish that no note occurred.
4. Retain doubtful events separately. Check the recording past the clip boundary before deciding on a truncated strike. At the end of the C3 opening, extending the analysis beyond two seconds revealed a sustained ridge near 1762 Hz.
5. Fit strengths jointly when notes ring together. The optional Piano fit compares power in overlapping time windows with individual Studio Grand previews, so a new note need not explain the tail of its neighbor. The model approximates independent phases and a fixed timbre. Render the resulting score through the actual preset to check the fit.

Save the score and freeze it. For the C3 study, manual pitch edits had a poorer listening match than adjusting stroke strengths at the detected pitches. The low note at 45 ms stayed at 36.5 Hz. Changing perspective improved the perceived match even though pitch stayed fixed. See the [12-stroke score](../spectrogram/c3_fitted.txt).

## 3. Make differences measurable

Use the same sample rate, channel order, window, hop, frequency limits, dB floor and time origin for every pair. Preserve both channels. Mark obvious onset misalignment before attributing a broad vertical stripe to a harsh attack.

- **Level and shape.** Measure raw peak and RMS first. For spectral shape, apply one common gain to the two channels of each clip to match RMS. For listening use a separate loudness match and check peak headroom. The listening demo matches each full two-second take to -20 LUFS in stereo and again after mono fold-down. Shorter loops retain those gains.
- **Spectral detail.** Use a short window to locate a transient and a longer window to separate closely spaced partials. For example, at 48 kHz a 1024-sample window spans 21 ms and 8192 spans 171 ms. Zero padding samples the spectral curve more densely. It cannot separate events blurred by the window.
- **Difference images.** Subtract calibrated dB levels before mapping to colors. In [Spectrogram](../spectrogram/README.md), orange means the reference is louder and blue means the candidate is louder. Report signed bias and mean absolute error. Equal excesses and deficits can cancel in a signed average.
- **Texture.** Compare narrow regions around predicted partials with the space between them. Inspect attacks, sustain, crossings and release separately. Allow for string stiffness and pitch drift. A broad noise floor alone is poor evidence of an instrument's richness.
- **Stereo.** Inspect right/left RMS and side/mid RMS by band. A positive right/left ratio in dB means more energy on the right. A very negative side/mid value indicates little difference between channels. Listen in mono to check for cancellation. These measurements cannot uniquely recover distance.

## 4. Diagnose the sound before adjusting it

| Observation | Check first | Useful experiment |
| --- | --- | --- |
| A single pitch sounds wrong only in a chord | Earlier sustain, partials shared between notes, later attack in the listening window | Shorten the audition, then mute the disputed event. |
| The low end dominates even with matched loudness | Fundamental versus higher orders, pressure response and position | Compare the same pitches at several pressures, then adjust hammer, body and microphone side separately. |
| Thin, exposed horizontal lines | Excessively coherent partials, little beating, all modes decaying together | Vary unison, sustain and resonant coupling. Check for a drifting or doubled pitch. |
| Bright short spikes or a brittle upper register | Contact noise, onset ramp, high partial decay | Change impact or hammer hardness while preserving the first audible onset. |
| Correct attack, abrupt or flat release | Mode damping, key-up and reflected tail | Isolate the end of the stroke. Try pedal, release and room mix in separate tests. |
| Bass and treble appear equally close | Direct pan, width, attack and high-frequency loss by register | Compare placement, depth, both and mono. Keep the barrel at center while measuring. |
| A room helps one note and hurts its neighbors | Reflections reinforcing particular frequencies | Vary room size and damping, then check several keys. Avoid selecting a size from one chord alone. |

The C3 iterations progressed from improving string overtones and unequal losses to sympathetic ringing, dispersed energy at key-up, hammer excitation, note identification, strength fitting and finally register-dependent perspective. Earlier [difference maps](c3-evaluation-v4.md) show why measuring between the ridges was useful. Use the smallest change that addresses the observed defect. Keep a dry comparison throughout.

## 5. Compare settings with the existing tools

Build the Release targets using the [repository instructions](../README.md#build-test-and-run). For these examples install Python, NumPy and Pillow. FFmpeg is needed for loudness measurement and formats other than the native PCM input. Run from the repository root with the local recording in `test_samples`. Use fresh output names for project renders.

```powershell
python spectrogram/fit_patch.py test_samples/yamaca-c3.wav spectrogram/c3_fitted.txt "Treble End Grand" --set "Room mix" .38 --set "Room size" 2.8 --set Damping .65
python spectrogram/fit_patch.py test_samples/yamaca-c3.wav spectrogram/c3_fitted.txt "C3 Study" --set "Room mix" 0
python spectrogram/fit_patch.py test_samples/yamaca-c3.wav spectrogram/c3_fitted.txt "C3 Study" --diff test_samples/my-study-diff.png
.\build\Release\stroke_performance_bench.exe --score spectrogram/c3_fitted.txt "C3 Study" test_samples/my-study 2
python spectrogram/c3_seat.py
```

The optional difference map compares the reference with the last candidate printed. Both inputs use a common safety trim if RMS matching would clip. Use fresh PNG and JSON names. The first command prints the original and the proposed settings. Repeat `--set` with exact slider labels to test combinations. Use `--start` and `--duration` for another passage and make its score relative to that start. The fast probe sums voices without building editor caches. The normal `--score` path writes an editable project and verifies both reopened channels against the original render. The listening script reuses existing WAVs in the sample directory. Move prior exports aside before regenerating a changed preset.

The probe reports relative magnitude error, mean log-magnitude error with a soft floor 50 dB below the reference maximum, mean absolute channel-balance error across six bands and six signed level offsets. It uses 100 ms Hann windows every 10 ms, a 9600-point FFT and average channel power through 4 kHz. Relative magnitude error is the Euclidean norm of the magnitude difference divided by the reference magnitude norm. The band columns average the two channel offsets in dB. Positive values mean excess synthesis. The full image comparison uses a separate floor and window, so these scores can move in different directions.

## 6. C3 Study results

[Listening comparison](../test_samples/c3-study.html) | [C3 Study project](../test_samples/c3-study-final.ssk) | [Treble End project](../test_samples/c3-treble-end.ssk)

Start with 1 for the recording, 6 for Treble End Grand, 7 for C3 Study and 8 for the same study with zero added room. Switch with M to check mono. The initial listening choice was 6. The new preset preserves that estimated 0.76 m perspective and the same 12 gestures. The fitted 2.8 m room span is a reflection parameter. It does not establish the physical room dimensions.

We swept resonance, hammer, unison, expression, sustain, width, brightness, impact, pedal, room size, mix and damping. One early candidate reached 0.554 relative error but removed about 2.7 dB from 2-4 kHz. We kept a more balanced alternative. The final settings include Room mix 0.38, Damping 0.65, Room width 0.70, Hammer 0.62, Unison 0.45, Sustain 2.2 s, Resonance 0.52 and Pedal 0.24. The preset is an approximation to a specific recorded sound.

| Opening 0-2 s | Treble End Grand | C3 Study |
| --- | ---: | ---: |
| Relative magnitude error | 0.597 | 0.561 |
| Mean channel-balance error | 1.50 dB | 1.38 dB |
| 25-125 Hz | +0.68 dB | +0.22 dB |
| 125-250 Hz | -1.48 dB | -0.64 dB |
| 250-500 Hz | +0.51 dB | +0.15 dB |
| 500-1000 Hz | +1.25 dB | +0.06 dB |
| 1-2 kHz | +0.69 dB | -0.14 dB |
| 2-4 kHz | +0.57 dB | -0.10 dB |
| Full difference image mean absolute error | 7.66 dB | 7.70 dB |

The [earlier map](../test_samples/c3-treble-end-difference.png) and [study map](../test_samples/c3-study-final-difference.png) used RMS-matched audio, 4096-sample windows, 25-4000 Hz and a -100 dB floor. Strong bands improved while the fine texture still differs. In the second passage relative error fell from 0.692 to 0.668, but the 1-2 kHz deficit remained 3.63 dB. The second passage also has uncertain pitches and begins with sound already in progress. Listen before adopting a change globally.

## 7. Transfer the process to other instruments

- **Bells and mallets.** Track related inharmonic modes and their individual decays. A harmonic piano template can misidentify each bell mode as a new key. Use a single hit at several strengths before evaluating a sequence.
- **Drums and cymbals.** Start with onset spacing, transient spectra, noise color and decay by band. Fit a kick's descending pitch over time. A five-key ranking is rarely useful for a diffuse cymbal tail.
- **Strings, winds and voice-like synths.** Compare pitch contours, pressure, vibrato, bow or breath noise, and sustained formants. Replay the same gesture path for every candidate. A straight four-column score cannot express that whole motion.
- **Organ and layered synths.** Identify stops, octave doubling, modulation and chorus first. Compare the mono source and stereo effects separately. A moving stereo image can be intrinsic to the sound.

See the [recording control benchmarks](stroke-synthesis-performance.md#instrument-recording-controls) for measured room cost and backend coverage.

Verify soft, medium and strong strikes across the instrument's range, repeated attacks and overlapping releases. Repeat on an unfamiliar phrase, test a second listening device and keep the original available. Confirm the saved project reopens with identical stereo output, test retained edits and check synthesis cost before changing a shared engine. A setting that improves a single recording belongs in a dedicated preset until the wider evidence supports applying it elsewhere.

## C3 comparisons across rooms

In Keys, start with **C3 Close** for the first recording or **C3 Showroom** for the more distant performance. **C3 Treble End** uses the same strings and close microphone without the additional room reflections. C3 Study and Treble End Grand still select the earlier model.

For a repeatable bounce, set Expression to zero. Set the attack colour with Hammer, then draw with different pressures. Doubling the stroke strength doubles the output amplitude before layer mixing. At the factory Expression of 0.38 a firmer stroke also brightens the sound. The curve pivots around 45% pressure so changing Expression does not move the baseline tone. For a mouse strike use Hammer to adjust hardness independently of the full-strength input.

The new model evaluates a smooth response at each stretched partial frequency once per strike. It gives the board more leverage around 392, 472 and 565 Hz, with weaker coupling between the first two peaks. The second partial receives less leverage near 410 Hz so a lower note remains distinct from its octave. Higher string orders receive a broad lift around 2.7 kHz to compensate for softer attacks. These are fitted approximations. No reference waveform, room impulse response, event timing or list of notes is part of the instrument.

### Separate microphone and room assumptions

Both recordings were described as looking down the keyboard from the treble end. Close uses 0.76 m, a 2.8 m reflection span, 0.44 mix and 0.65 damping. Showroom uses 3 m, an 8 m span, 0.42 mix, 0.32 damping and 0.85 width. The lower damping and wider reflections approximate the more reflective floor and panelling in a larger furnished space. The span is a listening estimate. The available room model has no separate ceiling, wall material or sympathetic response from nearby instruments. The estimated 15 ft ceiling, possible brick backing and microphone type cannot be resolved from this clip.

### Two ten-second tests

Use the first ten seconds of each WAV. Run the attack matcher with C3 Study as the sole preset, default sensitivity 4 and a duration of 10. Hold its estimated pitches, attack lengths and fitted pressures fixed for every subsequent preset. Compare compressed spectra after the same isolation and taper. Select the baseline gain similarity of at least 0.72 before testing other presets. This retains 41 of 55 close groups and 20 of 46 showroom groups. Overlapping tones and suppressed fundamentals can yield extreme dB ratios, so use median absolute deviations for harmonic balance. This selection favours the original model and does not establish note identity.

| Reference | Preset | Mean attack similarity | Median absolute harmonic error, dB | Phrase error | Texture error, dB | Stereo balance error, dB |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Close | C3 Study | 0.848 | 6.63 | 0.526 | 2.62 | 1.31 |
| Close | C3 Close | 0.852 | 5.31 | 0.524 | 2.60 | 1.36 |
| Close | Treble End Grand | 0.841 | 6.63 | 0.556 | 2.67 | 1.38 |
| Close | C3 Treble End | 0.852 | 5.40 | 0.538 | 2.62 | 1.21 |
| Showroom | C3 Study | 0.800 | 3.05 | 0.544 | 4.35 | 0.70 |
| Showroom | C3 Close | 0.799 | 2.30 | 0.536 | 4.31 | 0.71 |
| Showroom | C3 Showroom | 0.801 | 3.76 | 0.542 | 4.24 | 0.62 |

Higher similarity and lower error are better. These are tuning examples, with no separate blind validation set. The first recording uses the existing 50-stroke transcription. For the showroom, fit concurrent C3 Study key spectra to 100 ms stereo magnitude frames every 10 ms by nonnegative least squares. Group local peaks with estimated holds into a fixed 215-stroke approximation. Some strokes can describe the overtones of another key or reflections. Treat the score as a reconstruction aid. The 46 attack groups come from a separate single-dominant-key analysis.

At 6.045 and 7.165 seconds in the close recording, G4 excess energy in harmonics two through six fell from 12.4 and 11.6 dB to 8.9 and 9.1 dB. The full 6 to 8 second phrase error fell from 0.5005 to 0.4924. The 4 to 6 second section worsened from 0.485 to 0.490. The close reconstruction is still 1.78 dB low at 2 to 4 kHz. The showroom reconstruction is 3.50 dB low at 125 to 250 Hz and 1.74 dB high at 1 to 2 kHz. Test additional isolated notes before applying further global corrections.

Local listening pages, editable projects, four-column scores, difference images, attack tables and phrase measurements are under test_samples/c3-rooms. For a controlled repeat use the same score for each preset.

```powershell
python spectrogram/fit_patch.py test_samples/yamaca-c3-reference-10s.wav test_samples/c3-rooms/close.txt "C3 Close" --duration 10
python spectrogram/fit_patch.py test_samples/yamaha-c3-conservatory.wav test_samples/c3-rooms/showroom.txt "C3 Showroom" --duration 10
```
