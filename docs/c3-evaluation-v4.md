# Studio Grand difference maps

[Listen with both maps](../test_samples/c3-diff-listen.html) | [Updated preview](../test_samples/yamaca-c3-studio-grand-v4.wav) | [Editable project](../test_samples/yamaca-c3-studio-grand-v4.ssk) | [Previous evaluation](c3-evaluation-v3.md)

Start with **Bass entrance** on the listening page. Press 1 for the Yamaha recording, 2 for the previous Studio Grand, and 3 for the new one. The largest visible change is the sustained band from 500 to 1090 Hz that appears when the low note enters at 3.8 seconds. The previous rendering has a large orange area here. The new rendering fills much of that space while some narrow lines are still missing or in different places.

[Earlier full map](../test_samples/c3-v3-diff.png) | [Revised full map](../test_samples/c3-v4-diff.png) | [Earlier bass detail](../test_samples/c3-v3-bass-diff.png) | [Revised bass detail](../test_samples/c3-v4-bass-diff.png)

![Recording, revised synthesis and difference for the bass entrance](../test_samples/c3-v4-bass-diff.png)

## What the image difference measures

Each image uses 48 kHz stereo mean power with 8192-sample Hann windows, a 16384-point FFT, identical times and a linear 90-1090 Hz axis. The bottom panel subtracts the measured dB image from the reference dB image before applying the palette. Orange means the recording is louder. Blue means the synthesis is louder. Dark pixels are close. The color scale saturates at plus or minus 18 dB. There is no automatic gain or time adjustment.

The [earlier](../test_samples/c3-v3-diff.json) and [revised](../test_samples/c3-v4-diff.json) JSON files summarize all 3840 by 1040 displayed pixels. Mean absolute error fell from **6.79 to 6.05 dB**. The share of pixels where the reference is over 6 dB louder fell from **28.8% to 21.5%**. Pixels with the synth over 6 dB louder increased from **16.9% to 20.3%**. Excess and missing energy can cancel in an average signed difference. Over 3.6-5.6 seconds the mean absolute difference fell from 8.46 to 5.96 dB.

## Where the energy changed

The table uses the same fixed regions for both versions and raw FFT bins at 10 ms intervals, excluding partial windows. Positive bias means the synthesis is too quiet. MAE is mean absolute error, so excess energy also counts against a match. All values are dB.

| Region | Earlier bias | New bias | Earlier MAE | New MAE |
| --- | ---: | ---: | ---: | ---: |
| Between harmonics | +1.84 | +0.01 | 7.06 | 6.31 |
| Between harmonics during attacks | +2.72 | +0.75 | 7.06 | 6.20 |
| Between harmonics outside attacks | +1.22 | -0.51 | 7.06 | 6.39 |
| Attacks crossing earlier notes | +1.10 | -0.04 | 6.73 | 6.09 |
| Between harmonics, 90-250 Hz | +1.77 | +1.13 | 6.61 | 6.58 |
| Between harmonics, 250-500 Hz | +0.28 | +0.02 | 5.83 | 5.75 |
| Between harmonics, 500-800 Hz | +1.24 | -0.55 | 6.95 | 6.30 |
| Between harmonics, 800-1090 Hz | +3.74 | -0.03 | 8.42 | 6.65 |
| Between harmonics, 3.8-5.5 s | +5.68 | +0.96 | 8.47 | 6.04 |

The analysis estimates harmonic locations from the transcribed pitches, including 250 ms after each key release. It counts bins more than 14 Hz from those integer multiples as between harmonics. Crossings are bins within 6 Hz of an earlier held note's harmonics during the first 90 ms of another strike. The analysis window spans about 171 ms, so adjacent events overlap. Real string stiffness shifts partials. Some apparent background is likely to be shifted harmonics, omitted notes, room reflections or recording noise.

The overall levels were -17.65 dBFS for the recording, -17.64 for the previous preview and -17.78 for the revision. The two high-note centers measured 300-400 ms after their strikes changed by at most 0.05 dB. In a separate test, 49 Hz strokes at strengths 0.2 through 1 in steps of 0.2 measured -28.1, -22.2, -18.5, -16.1 and -14.4 dBFS over the first second.

## What changed in the instrument

At 3.95-4.30 seconds the recording has strong peaks around 489, 640 and 1055 Hz alongside the 97 Hz component. The old preview emphasizes 97 and 146 Hz. The upper peaks are consistent with higher orders of the transcribed 48.6 Hz bass note. Their precise origin is uncertain.

The revision adjusts stiffness and relative losses of low strings and distributes the hammer strike across two contact positions. The higher modes of those strings stay audible longer. A short, seeded impulse excites two damped body responses across the keyboard. These add energy near each attack, including when it crosses a ringing note. **Resonance** controls that contribution. The impulse stops with the stroke and no background track is present.

All 51 gestures, strengths, pan and preset controls are unchanged. The 8,164-byte project reconstructs both channels exactly from the strokes. Earlier projects use their saved engines. Select **Keys > Studio Grand** for the new sound.

## Remaining gaps

The brightest 1% of between-harmonic pixels in 800-1090 Hz still start about 5.2 dB below the corresponding reference percentile. The opening is slightly too full between harmonics and the quiet 4-8 kHz band is still about 9 dB too bright there. The reference has more irregular motion in its individual lines. This is a comparison against a single approximate transcription. A close average cannot establish that the instruments sound identical.

See the [spectrogram guide](../spectrogram/README.md#difference-maps) for commands and test coverage.
