# Yamaha C3 recording and Studio Grand

This report covers the first Studio Grand render. See the [follow-up evaluation](c3-evaluation-v2.md) for the revised instrument.

The clearest remaining difference is how the sound carries between strikes. The recording keeps a pitched ring beneath the next note and develops much stronger high harmonics in the louder passage. The synthesis sometimes adds a conspicuous burst of energy beside a note as its center collapses. More release noise alone would exaggerate that effect.

[Reference WAV](../test_samples/yamaca-c3-reference-10s.wav) | [Studio Grand WAV](../test_samples/yamaca-c3-studio-grand.wav) | [Editable project](../test_samples/yamaca-c3-studio-grand.ssk) | [Reproduction steps](../spectrogram/README.md)

## Where to look

The upper panel always shows the recording. The lower panel shows 51 strokes using the same factory Studio Grand sound.

![Matched ten-second spectrograms](../test_samples/c3-overview.png)

### 1.8 to 4.7 seconds, high-note releases

![Detail around 1760 and 1866 Hz](../test_samples/c3-release.png)

Follow the bright line at 1760 Hz through the repeated strikes. The recording keeps ringing almost to the next pitch. In the synthesis the line breaks up into separate events. At 3.67-3.90 seconds the 1735-1785 Hz band is down to -75.7 dBFS compared with -45.5 dBFS in the recording. This 30 dB gap is local to a quiet interval.

The two strongest high notes show a similar pattern. The table gives power in a 50 Hz band centered on each pitch, using 100 ms Hann windows after the transcribed onset. Values are dBFS.

| Pitch and onset | Source | 0-100 ms | 100-200 ms | 200-300 ms | 300-400 ms |
|---|---|---:|---:|---:|---:|
| 1760 Hz at 1.977 s | Recording | -15.5 | -28.0 | -26.7 | -29.4 |
| | Studio Grand | -19.6 | -25.9 | -37.6 | -42.8 |
| 1866 Hz at 3.959 s | Recording | -18.0 | -31.7 | -33.8 | -35.3 |
| | Studio Grand | -22.2 | -27.8 | -38.9 | -48.4 |

The first 100 ms are roughly 4 dB weak, the next 100 ms overshoot, and by 300-400 ms the pitch center is about 13 dB weak. The next 1866 Hz strike begins near the end of the final window. With these short strokes the modeled damper engages early.

The vertical spread is also mistimed. Over 200-300 ms, combined energy 30-75 Hz either side of each pitch sits about 16 dB below its center in Studio Grand versus 28-29 dB below in the recording. In absolute terms those side regions are already 3-8 dB stronger in the synthesis. The pitched core is disappearing while the spread becomes too prominent. These regions can include other notes and window leakage. They do not isolate individual strings.

### 5.5 to 8.5 seconds, the louder passage

![Short-window attack detail](../test_samples/c3-attacks.png)

The recording grows brighter across many harmonics as the playing builds. The synthesized strikes have brief vertical accents with relatively little high-frequency sustain. A Hann window over this passage puts the synthesis 1.0 dB above the recording at 90-500 Hz, **12.1 dB below at 2-4 kHz** and **14.0 dB below at 4-8 kHz**. During 2.1-3.7 seconds the synthesis is already 8.7 dB louder at 4-8 kHz. A fixed treble boost would worsen that passage. The results favor testing a stronger dependence of upper partials on strike strength and register.

### Low and middle notes

![Long-window view below 1 kHz](../test_samples/c3-body.png)

The lower synthetic lines stay comparatively straight, isolated and even. For 90-720 Hz, the typical bin sits 12.9 dB below mean bin power in the recording and 21.9 dB below in the synthesis. The same gap is 7.4 dB at 720-2000 Hz. This supports the impression of exposed tones. It also includes microphone noise, room reflections, other notes and timing differences. Above 2 kHz the ratio reverses even though absolute energy is lower.

## Whole-clip checks

FFmpeg extracted the first 480,000 stereo frames, verified sample for sample against the source. The comparison uses the existing Studio Grand preview without gain changes. Both are 48 kHz. The 100 ms stereo RMS envelopes correlate at 0.917. This measures broad dynamics only.

| Measurement in dB | Recording | Studio Grand | Studio minus recording |
|---|---:|---:|---:|
| Overall RMS, dBFS | -17.65 | -17.44 | +0.21 |
| 20-90 Hz | -46.5 | -37.5 | +9.0 |
| 90-250 Hz | -22.0 | -20.2 | +1.8 |
| 250-500 Hz | -21.1 | -22.1 | -1.0 |
| 500-1000 Hz | -26.6 | -27.2 | -0.5 |
| 1-2 kHz | -29.5 | -33.1 | -3.7 |
| 2-4 kHz | -43.5 | -51.9 | -8.4 |
| 4-8 kHz | -61.4 | -69.3 | -8.0 |
| Stereo side relative to mid | -9.4 | -11.8 | -2.5 |

The band figures come from the 8192-sample [overview measurements](../test_samples/c3-overview.json). The recording has more stereo difference energy. Capture acoustics and processing are unknown. The weak sub-bass in the reference could partly reflect recording filters or an octave choice in the transcription.

## Next controlled tests

1. Keep one preset and vary only the ends of the short high notes. Test whether longer holds close the late pitch gap. Then compare a slower secondary decay and less abrupt damper modulation on the original strokes.
2. Match the loud passage with strength-dependent upper partials. Check the quieter repeated strikes for excess brightness and preserve the low-mid level.
3. Recheck the bass transcription and test sustained soundboard coupling and uneven string decay across the keyboard. Measure inter-peak energy and stereo width separately. Keep every comparison reconstructable from strokes.

This compares a recording with an approximate transcription. Unknown pedal movements, key durations, recording processing and room response prevent assigning all differences to the instrument engine.
