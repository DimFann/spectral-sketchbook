# Standalone spectrogram

For a new keyed instrument, start with the [automated fitting and evaluation workflow](../docs/keyed-instrument-workflow.md). It covers preset export, the score check, signed differences and the offline listening notebook.

Run [Spectrogram.exe](../build/Release/Spectrogram.exe) or `python spectrogram/scope.py` with no arguments. Choose one or two clips in the same dialog, then a PNG destination. The tool writes a 4096-pixel-wide image and a JSON file of the same name. Use a new output stem to avoid overwriting previous results. The Windows app opens the image in your default viewer. Zoom to inspect individual ridges. The viewer runs separately from Sketchbook.

48 kHz 16-bit mono and stereo PCM WAV work directly. Install FFmpeg on PATH for other inputs. Choose a region up to 120 seconds long. The default shows the first ten seconds. Two files share the shorter available interval, frequency axis and color scale. There is no automatic synchronization or normalization.

Use 1024 samples for attacks, 8192 for general comparisons and 16384 to separate sustained pitches. A longer window spreads attacks over more time. The frequency display uses the nearest available bins inside the chosen range. A Hann window, twofold FFT zero padding and 3840 equally spaced frame centers are used. Each channel contributes equally to power. The color scale gives peak-equivalent sine amplitude per bin. Full-band RMS is calculated from the samples. Integrated band powers use window-energy normalization and exclude incomplete edge windows where possible. JSON statistics cover all frequency bands regardless of display zoom. The median-to-mean readings are medians of framewise power ratios in dB. A less negative value indicates energy distributed more evenly across bins.

## Build and reproduce

From the repository root with Python, NumPy, Pillow and PyInstaller available, run the following in PowerShell.

```powershell
python -m PyInstaller --onefile --windowed --distpath build/Release --workpath build/scope-work --specpath build --name Spectrogram spectrogram/scope.py
ffmpeg -n -i test_samples/yamaca-c3.wav -t 10 -c:a pcm_s16le test_samples/yamaca-c3-reference-10s.wav
$pair = @("test_samples/yamaca-c3-reference-10s.wav", "test_samples/yamaca-c3-studio-grand.wav")
python spectrogram/scope.py @pair -o test_samples/c3-overview.png
python spectrogram/scope.py @pair -o test_samples/c3-body.png --high 1000 --window 16384
python spectrogram/scope.py @pair -o test_samples/c3-attacks.png --high 10000 --window 1024 --floor -95
python spectrogram/scope.py @pair -o test_samples/c3-release.png --start 1.8 --duration 2.9 --low 1500 --high 2050 --window 4096 --floor -90
python spectrogram/c3_checks.py
```

Run `python spectrogram/c3_listen.py` to assemble a local listening page after creating all three previews. Open `test_samples/c3-listen.html` in a browser. Select a loop, press Play and switch with 1, 2 and 3. The page embeds the three WAV previews for offline comparison. Keep it local with the recording.

For the [midrange comparison](../docs/c3-evaluation-v3.md), run `python spectrogram/c3_listen.py --midrange` to make `test_samples/c3-midrange.html`. This uses the recording and versions 2 and 3. The original listening page stays available.

The original comparison uses the saved baseline preview. For a three-way evaluation, append the revised preview path to the last command. The [second evaluation](../docs/c3-evaluation-v2.md) includes instructions.

The FFmpeg command skips an existing output. The local reference, comparison clips, executable and generated plots are excluded from Git. The [evaluation](../docs/c3-evaluation.md) records the findings.

## Difference maps

In the standalone app, enable **Difference map**, then pick a reference and a comparison in that order. The export adds a third panel. Orange highlights energy missing in the comparison, blue highlights excess and dark areas indicate agreement. Check that the two files are aligned before comparing. The tool uses the common duration. It applies no alignment, gain matching or masking based on the music.

The tool subtracts the resampled scalar dB images before color mapping, with both images bounded below by the selected floor. The ceiling affects only the two source previews. Difference colors saturate at +/-18 dB. The JSON includes the signed mean, mean absolute error and the fractions above +6 and below -6 dB over all displayed pixels. To verify polarity and a known 2:1 amplitude ratio, run `python spectrogram/test_scope.py`.

To reproduce the [fourth C3 evaluation](../docs/c3-evaluation-v4.md), use the existing local previews or generate the new one with the updated build. The score tool requires a fresh output stem.

```powershell
.\build\Release\stroke_performance_bench.exe --score test_samples/yamaca-c3-studio-grand.txt "Studio Grand" test_samples/yamaca-c3-studio-grand-v4 10
foreach ($version in @("v3", "v4")) {
    $pair = @("test_samples/yamaca-c3-reference-10s.wav", "test_samples/yamaca-c3-studio-grand-$version.wav")
    python spectrogram/scope.py @pair --low 90 --high 1090 --diff -o "test_samples/c3-$version-diff.png"
    python spectrogram/scope.py @pair --low 90 --high 1090 --diff --start 3.6 --duration 2 -o "test_samples/c3-$version-bass-diff.png"
}
python spectrogram/c3_diff.py test_samples/yamaca-c3-studio-grand-v4.wav
python spectrogram/c3_listen.py --diff
```

Open `test_samples/c3-diff-listen.html` beside both full comparison PNGs. The page embeds the clips and displays the difference panels at the same scale. Keys 1, 2 and 3 select recording, v3 and v4 respectively. The two maps share the playhead. The C3 analysis prints matched regions on the original FFT grid with 10 ms hops. Bias is reference minus measured. The percentile columns subtract percentiles of the two distributions in each region. The last two columns count differences over 6 dB in each direction as percentages.

## Harmonic balance listening test

Run `python spectrogram/c3_balance.py` with the local ten-second reference and Studio Grand v4 previews. Open [the listening test](../test_samples/c3-balance.html) and switch with 1 through 5. Take 3 reduces only the 522 Hz region. Take 4 changes only the 586 Hz region. Take 5 combines both changes. These are temporary filtered listening examples generated from v4. They do not modify the preset or the project.

The generator uses stereo mean power in bands within 12 Hz of the center, averaging power before converting to dBFS. It uses complete 8192-sample Hann windows every 10 ms, zero padded to 16384 samples. The listening edits use zero-phase isolation with a cosine transition from 10 to 20 Hz on each side. The time-varying gain is a diagnostic approximation. Hearing less harshness after one edit would help localize the problem, without establishing its cause.

| Passage | Recording 522 Hz | v4 522 Hz | Recording 586 Hz | v4 586 Hz |
| --- | ---: | ---: | ---: | ---: |
| 0-2 s | -39.3 | -28.8 | -28.9 | -36.3 |
| 5.5-5.85 s | -42.2 | -38.0 | -26.5 | -32.6 |
| 5.85-6.25 s | -49.6 | -39.3 | -28.6 | -24.1 |
| 6.25-6.6 s | -41.5 | -37.3 | -36.5 | -29.2 |

Rendering the 51 strokes separately and summing them reproduced the v4 PCM exactly. The prominent opening line near 522 Hz comes primarily from the third partial of the 174.1 Hz strokes starting at 0.104 and 1.012 seconds. The earlier notes at 145.9 and 292.7 Hz contribute to the 586 Hz band. During the second passage the 293 Hz and 195.1 Hz strokes overlap near 586 Hz. From 6.04 to 6.28 seconds their sum is about 2.9 dB above the sum of their individual powers in the 574-598 Hz band, measured with a Hann window spanning that interval. This indicates constructive interference. A regular beat would require evidence of repeated rises and falls.

## Loudness-matched tone comparison

Run `python spectrogram/c3_tone.py` with SciPy, NumPy, Pillow and FFmpeg on PATH and the same two WAV files as the harmonic balance test. Open [the matched listening page](../test_samples/c3-tone.html). Each loop has its own constant gain calculated from FFmpeg's integrated loudness measurement, targeting -20 LUFS. Disable matching to hear the original level differences with a shared 6 dB safety trim. Matching loudness across a loop leaves local changes in dynamics audible.

Takes 1 through 3 are the recording, Studio Grand v4 and the earlier two-band adjustment. Take 4 reduces prominent lower-mid peaks relative to surrounding frequencies. Take 5 boosts upper harmonics more during strong chords. Take 6 combines 4 and 5. Take 7 adds 5 to the earlier two-band adjustment. These offline tests use stereo-linked gain and no additional sound sources. The graph uses stereo mean power in 8192-sample Hann windows with 20 ms hops and includes the selected playback gain.

The original two-band adjustment reduced integrated loudness by 0.04 LU in the opening and 0.09 LU during the chord. With matching enabled, v4 exceeds the recording by about 7.7 dB at 450-550 Hz in the opening. During the chord that band is 2.6 dB lower, while 1-1.5 kHz and 2-4 kHz are 3.1 and 2.7 dB lower respectively. The contrast changes across the performance. A global cut to all lower mids would miss this distinction.

## First-second stroke mixer

Run `python spectrogram/c3_mixer.py` from the repository root after building the Windows Release benchmark. The generator uses the C3 transcription, reference clip and v4 preview. It renders each of the eight opening strokes separately using Studio Grand, validates the sum against v4 to within one PCM unit per stem and packages one second of stereo per track in [the offline mixer](../test_samples/c3-mixer.html).

Press Play and switch with 1 (recording), 2 (unchanged v4 levels with D3 muted) or 3 (your mix). Each slider adjusts the entire stroke in 0.5 dB steps, including its harmonics. Moving a slider unmutes its stroke. Solo is temporary and leaves the readout alone. Reset restores the D3 omission. All sources use a common 8 dB trim and 4 ms loop-edge fades. No automatic gain matching is applied. Browser storage remembers the mix where supported. Copy readout or Save text records your mix independently of which comparison is playing. The gains describe changes after synthesis and do not directly specify stylus strengths.

## Note Guess

Run [NoteGuess.exe](../build/Release/NoteGuess.exe) or `python spectrogram/note_guess.py` to pick a recording, start time and duration (up to 30 seconds). The same input formats as Spectrogram work. Choose an unused output name. The offline HTML contains the reference excerpt and optional piano previews. The adjacent JSON contains the measurements. Keep the HTML private for sensitive recordings.

Each event has five pitch candidates. Use the arrows to move and 1 through 5 to compare the recording with a candidate. Press 0 to omit the event. R plays the reference, T plays your selections and C plays both in sequence. Solo and Attack isolate the selected synthesized note. The reference retains nearby notes and any other sounds. Nearby notes and Full clip include your other selections. The clip stays at its original pitch and speed.

Drag Key to move by semitones and Cents to fine-tune. A steady guide sounds while dragging, then the comparison plays in your chosen voice. You can also enter Hz directly within the A0 to C8 range. Adjusting pitch enables a muted note. Restore pitch returns to the selected candidate. The spectrogram shows the original 80 ms analysis windows on a logarithmic frequency scale. Gold marks the estimated attack. The green lines follow the chosen frequency and its first 15 overtones. A continuing horizontal line can belong to an earlier note.

Until next attack limits the solo comparison to the next detected onset or 420 ms, whichever comes first. Earlier ringing keys remain in the recording.

With Studio Grand previews, Piano fit restores all leading pitches, including split votes, and uses the optional JSON pianoStrength values. It estimates overlapping key levels together from the reference and the individual previews. It compares power up to 4 kHz every 20 ms in 80 ms windows and fits nonnegative squared gains over six passes. Events within 65 ms of the end keep their original strength. Approximate preview levels assume independent phases and fixed timbre. A second note can still be a ringing harmonic. Manual pitch and dB edits use the current base strengths until you reset.

Detector picks resets levels and mutes events where the highest relative weight falls below 50%. Amber times mark divided rankings, weak growth against a sustained sound or an attack close to the end. These flags are independent of the selected pitch. A listening page with earlier selections can also restore those pitches, gain offsets and mutes against the latest estimated strengths and tails.

Copy results before reloading. Save stroke list exports start and end in seconds relative to the excerpt, Hz and strength capped at 1. The pitch guide uses simple tones. Studio Grand previews preserve stereo playback and use individually rendered stroke notes, each at a fixed initial strength with gain adjustments, slight retuning and estimated cutoffs. The previews are limited to two seconds per note. Rendering the saved list in Sketchbook can sound different.

The detector measures spectral increases every 5 ms, checks whether individual spectral ridges grow and persist before the next attack, compares rising peaks to tuned harmonic series from A0 through C8 and makes up to five passes over the remaining peaks. A dense harmonic series can support a missing bass fundamental. Changing harmonic ratios over a run or strong stereo separation can suggest paired octaves. A second pass fits 88 piano spectra every 10 ms to find overlapping keys and repeated strikes. The five percentages are relative ranking weights. For recovered keys, the alternatives come from the nearby attack and the weights are adjusted to favor the recovered pitch. They cannot estimate the probability of a false detection. Overlapping harmonics can suggest an extra key or a different octave. Estimated ends track the leading candidate and are shared by all five choices. Pedal, noise, very short fragments and repeated attacks within 50 ms can confuse the detector.

Run from the repository root. Omit the renderer argument for the pitch guide alone. Increase sensitivity above 1 for softer attacks or reduce it to suppress extra detections.

```powershell
python spectrogram/note_guess.py test_samples/yamaca-c3.wav --start 0 --duration 2 --sensitivity 1 --renderer build/Release/stroke_performance_bench.exe -o test_samples/c3-note-test.html
python spectrogram/test_note_guess.py
python -m PyInstaller --onefile --windowed --distpath build/Release --workpath build/scope-work --specpath build --add-data "../spectrogram/notes.html:." --name NoteGuess spectrogram/note_guess.py
```

## Piano microphone perspective

Run `python spectrogram/c3_seat.py` with FFmpeg on PATH, the Release stroke bench built and `test_samples/yamaca-c3.wav` available. The [listening page](../test_samples/c3-study.html) uses the [same fitted score](c3_fitted.txt) for the original, four placement experiments, C3 Study and a dry comparison. Each variation uses existing Studio Grand controls saved per stroke. The bench verifies stereo reconstruction after saving. Take 7 uses the C3 Study preset. Take 8 is a fast preview of that preset with Room mix at zero. See the [tuning guide](../docs/instrument-recording-tuning.md) for the fit_patch.py comparison command and measurement definitions. The script reuses existing c3-seat and c3-study-final WAV exports. Use a fresh output folder when changing the settings or score.

Placement narrows low reflections and gradually moves the high notes right. Depth adjusts hammer hardness, resonance, impact noise and attack as pitch increases. Treble end assumes 0.76 m to the high end of a 1.22 m keyboard angled away to the left. The distance estimate varies attack, brightness, pan and width. Lower resonance approximates damping, including the effect of a possible blanket. These are listening experiments. The project does not simulate a room or apply extra distance attenuation on top of the fitted levels. The expandable browser player uses a separate full-length stereo WAV for each take. Channel measurements cannot establish the microphone distance. Balance is the ratio of right to left RMS in each frequency band. Width compares RMS of the difference to RMS of the sum. Press M to audition a mono fold-down. Only playback is loudness matched. Each project preserves the fitted note strengths. A plain four-column score export omits the individual stroke settings.

## Automated attack comparison

Build the Release stroke bench and make FFmpeg available on PATH. Run from the repository root with a new output directory.

```powershell
python spectrogram/attack_match.py test_samples/yamaca-c3-reference-10s.wav --start 6 --duration 2 --output test_samples/c3-bounce-6-8
python -m unittest discover -s spectrogram -p "test_*.py"
```

Open `listen.html` offline. Use the arrow keys to step through attacks and Escape to stop. Each pair alternates the reference with a rendered strike. Switch between the isolated reference and the original chord to check what the mask removed. Choose presets with `--presets "C3 Study" "Treble End Grand"`. The diagnostic audio lives in the comparison page only. Each pressure score uses start and end in seconds relative to the selection, Hz and strength. CSV and JSON times are absolute.

The script searches for rising energy with up to half a second of prior context. It suppresses frequencies already present in three preceding windows, groups nearby peaks and keeps one dominant key per group. Only attack starts within the selection qualify. Up to 105 ms of audio per attack can include sound beyond the selection. Review merged peaks, close alternatives and weak matches before treating them as notes.

The pitch search compares compressed spectral peaks with 45% pressure renders from the actual preset. It uses the guesser's harmonic ranking as a prior, searches in two-cent steps and checks the winning pitch against a fresh render of the coarse guess. JSON candidate scores describe the interpolated search. The final Hz and similarity fields describe actual renders. Neither is a calibrated probability.

At that pitch the script matches approximate A-weighted attack energy in two ways. Gain keeps the spectrum fixed. Pressure searches for an achievable strike and can change the timbre. The gain is relative to this recording level and 45% pressure. It cannot establish a general preset volume. The harmonic columns measure the energy ratio of partials 2 through 6 to the fundamental in dB, minus the same ratio in the target. Positive means more upper energy relative to the fundamental. Overlap or a masked fundamental can skew this ratio. The listening pair is the check on both perceptual proxies. Whole phrases use separate RMS matching and simple estimated holds.

## Check detected notes against a score

Run `python spectrogram/score_check.py test_samples/chopin-ballade-1` to evaluate the local Frank Levy listening set. Use `--output report.json` to record individual misses or `--tolerance-ms 40` to tighten the timing window. The default is 60 ms and sensitivity 1.

A corpus supplies `annotations.json` with an array of clips. Each clip contains `id`, `duration_s` and a list called `notes`. Its audio is `clips/<id>.wav`. Each note needs an integer MIDI key in `midi`, clip-relative `onset_ms` and an `alignment` of `supported` or `review`. Match each guess and expected attack at most once, allowing simultaneous notes. A top-five match checks alternative pitches for the same event. Supported-only counts repeat matching after excluding uncertain timings. Totals count notes, including individual keys in chords. By default the script evaluates the existing note_guess.extract pipeline without changing its choices. See the [Ballade and Yamaha results](../docs/note-guesser-evaluation.md).

## Preset-assisted piano reconstruction

Use a Release stroke bench from the same build as the instrument you intend to edit. Run these commands from the repository root. Choose a new output folder for each reconstruction.

```powershell
python spectrogram/preset_fit.py test_samples/yamaca-c3-reference-10s.wav --preset "C3 Close" --start 0 --duration 10 --output test_samples/close-trial
python spectrogram/score_check.py test_samples/chopin-ballade-1 --preset "C3 Close" --output test_samples/close-trial/score-check.json
build/Release/stroke_performance_bench.exe --score test_samples/close-trial/selected.txt "C3 Close" test_samples/close-trial/project 10
```

Both scripts accept --renderer for a different bench path. Each invocation generates 88 isolated two-second key previews in memory. The score check uses the proposed chords before full phrase selection. Running it without --preset gives the baseline. The reconstruction accepts 0.1 to 30 seconds. For project export use the preset and actual duration in report.json.

The original, assisted, combined and local TXT scores have columns for clip-relative start, end, Hz and strength. Each WAV previews a complete stroke score. The selected.txt file contains the winning score. The JSON lists added and removed attacks as pairs of clip-relative seconds and MIDI key, plus the error, texture, stereo balance and signed band differences in dB. The bands span 25-125, 125-250, 250-500, 500-1000, 1000-2000 and 2000-4000 Hz. See the [method and limitations](../docs/note-guesser-evaluation.md#preset-assisted-pass).

## One-page C3 listening review

Run `python spectrogram/listening_review.py` after generating the local Showroom, Treble End and Close pages in `test_samples/c3-focus`. The generator reads their seven original takes, gains, descriptions and measurements. Open `test_samples/c3-focus/review.html` directly in a browser. It embeds the recordings for offline use, so keep it local.

Select a passage or drag the waveform handles. Move the whole selection by dragging its middle. Switch tests to keep the same time range. Keys 1 through 7 select a take, M toggles mono and Escape stops playback. The reference is fixed at 1. Drag the handles on the other takes to rank a shortlist, use + or minus to add or remove a choice, or focus a handle and use the arrow keys. Each take has a note field. Mark No clear preference to clear the order and retain the comments.

Feedback belongs to the exact range and test. Custom ranges with feedback remain in that test's menu. Copy feedback and Save TXT include all tests. Local browser storage can depend on the file location and browser settings, so save a text copy before moving or replacing the HTML.
