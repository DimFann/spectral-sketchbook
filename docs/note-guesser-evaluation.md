# Piano note recovery and C3 reconstruction

## Score check

Run the following from the repository root with the local audio and score annotations present.

```powershell
python spectrogram/score_check.py test_samples/chopin-ballade-1 --output test_samples/chopin-ballade-1/retest.json
python -m unittest discover -s spectrogram -p "test_*.py"
```

The eight ten-second Frank Levy excerpts were used during development. Treat the results as regression checks. The detector uses audio alone. Match each key and attack at most once within 60 ms at sensitivity 1. Timing for 24 annotations remains uncertain. Excluding those, first-choice matches rose from 227 to 294 of 438.

| Measure | Previous | Revised |
|---|---:|---:|
| Guesses | 347 | 439 |
| First choice / 462 | 229 | 296 |
| Any of five / 462 | 280 | 352 |
| Precision | 66.0% | 67.4% |
| Recall | 49.6% | 64.1% |
| F1 | 56.6% | 65.7% |
| Unmatched guesses | 118 | 143 |
| Both pitches of opening octave / 30 | 0 | 20 |
| Keys in groups of at least three / 103 | 30 | 56 |
| Same key struck again within 650 ms / 90 | 33 | 47 |

The last three rows use first-choice matches and can overlap. Only two complete groups of three or more were recovered. The cadence improved from 14 to 36 of 62, while Pesante moved from 10 to 11 of 29. Strong partials can still create extra keys or suggest a false bass. Two runs over the 80 seconds of preloaded audio averaged 4.62 seconds before and 7.64 seconds after on this machine. The additional piano spectrum fitting runs offline.

## Transfer to existing presets

The first ten seconds of each Yamaha performance were decoded independently of the score check. Use the leading pitch and estimated hold for each event. Fit strengths jointly with note_guess.fit_strengths using two-second previews for all 88 keys of each preset at 55% pressure with a 1.5 second hold. Render each resulting score with the Release stroke bench. No piano or room controls changed between versions. The scores grew from 49 to 63 strokes for the close recording and from 53 to 95 for the showroom.

The table reports RMS-matched relative magnitude error from fit_patch.compare over 0 to 4 kHz in 100 ms windows every 10 ms. Lower is closer. It measures spectrum and timing together and cannot establish perceived quality or the actual keys played.

| Preset | Close before | Close after | Showroom before | Showroom after |
|---|---:|---:|---:|---:|
| C3 Close | 0.5795 | 0.5343 | 0.6932 | 0.5708 |
| C3 Treble End | 0.5861 | 0.5438 | 0.6895 | 0.5648 |
| C3 Showroom | 0.5878 | 0.5469 | 0.6921 | 0.5645 |

The earlier separately fitted scores still lead at 0.5238 and 0.5417 for the respective rooms. Re-extracting the known strokes from those renders gave 43/50 first choices for C3 Close both times, with top-five matches falling from 48 to 46 and guesses rising from 48 to 49. C3 Showroom improved from 55 to 86 of 215 first choices and 61 to 94 within five. These checks measure recovery from synthesis. Neither Yamaha performance has verified attack labels.

Close showed a larger 500 Hz to 1 kHz excess (+0.46 to +1.09 dB). At 2 to 4 kHz, the revised close reconstruction has +3.83 dB excess while the showroom has a 5.33 dB deficit. The showroom also retains +3.59 dB below 125 Hz. First review the additional attacks, especially upper octaves and bass guesses. Freeze the corrected score and strengths before comparing room and voicing changes. A single global treble adjustment risks worsening one of these recordings.

The local test_samples/c3-guesser folder contains phrases.csv, individual score and WAV pairs, close.ssk and showroom.ssk. Open close.html or showroom.html for the recording, previous guesser, revised guesser and earlier fitted score. The full takes are matched to -20 LUFS and two-second loops keep that gain. Only the listening pages embed audio.

## Preset-assisted pass

This offline pass starts from the revised detector above. It groups attacks within 40 ms and subtracts most of the preceding 120 ms spectrum from the next 120 ms when full history is available. Each normalized template uses the same 0 to 4 kHz analysis applied to one rendered piano key at 55% pressure. A greedy fit admits up to six keys per group and refits their weights after each addition. It charges a higher cost for a pitch the detector did not propose. This can suppress a real semitone cluster or mistake a strong partial for an octave. It needs a detected onset to work from.

With C3 Close templates on the same development excerpts, 314/462 first guesses matched versus 296/462. Unmatched guesses fell from 143 to 131, precision rose from 67.4% to 70.6%, recall from 64.1% to 68.0% and F1 from 65.7% to 69.2%. Top-five matches rose from 352 to 358. The reprise gained ten first choices and the run gained six. Answer and Moderato each lost one, and the cadence lost two. On the known C3 Close render the first choice improved from 43 to 46 of 50. On the known showroom render with C3 Showroom templates it improved from 86 to 89 of 215, while top-five matches fell from 94 to 92.

The reconstruction step fits pressures separately and renders the original guesses, the assisted proposals and their union. A fourth score selects among these three for each group using the next 200 ms of spectral error, with a stroke penalty. It refits pressures and renders that score too. Final selection minimizes full-phrase relative magnitude error plus 0.0015 per stroke per second. Compare the original and selected WAVs by ear, since even a false note may improve this objective. The score check above measures proposals only. There are no verified key labels for the live Yamaha recordings.

| Preset and excerpt | Original | Assisted | Combined | Local | Selected strokes |
|---|---:|---:|---:|---:|---:|
| C3 Close, 0-10 s | 0.5343 | 0.5449 | 0.5331 | 0.5236 | 61 local |
| C3 Treble End, 0-10 s | 0.5438 | 0.5502 | 0.5396 | 0.5370 | 62 local |
| C3 Showroom, 0-10 s | 0.5645 | 0.6156 | 0.5575 | 0.5643 | 103 combined |
| C3 Close, 6-8 s alone | 0.5073 | 0.5396 | 0.5290 | 0.4892 | 21 local |

The short test starts without preceding sustain. Compare it only to its own baseline. Close and Treble End use the first recording, Showroom the conservatory performance. Selected 1-2 kHz differences were -2.31, -2.06 and -1.93 dB respectively. These became slightly more negative in every case, even as full-band error fell. A controlled test on fixed, confirmed notes is needed before changing shared piano voicing. The separate 2-4 kHz differences still disagree in sign between rooms.

Local listening comparisons and editable projects are under test_samples/c3-preset-fit. Each page switches between the recording, original transcription, selected score and assisted proposals alone. All full takes are matched to -20 LUFS. The shorter loops inherit that gain.
