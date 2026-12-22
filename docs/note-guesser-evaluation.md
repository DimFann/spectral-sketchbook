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
