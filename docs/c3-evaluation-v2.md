# Studio Grand, second Yamaha C3 evaluation

See the [midrange follow-up](c3-evaluation-v3.md) for the next revision.

The two high notes now carry much closer to the next strike. The strongest passage has gained upper harmonics. The main remaining differences are the exposed, steady midrange tones and the uneven brightness across quiet and loud passages.

[Switch between all three clips](../test_samples/c3-listen.html) | [Recording](../test_samples/yamaca-c3-reference-10s.wav) | [Earlier Studio Grand](../test_samples/yamaca-c3-studio-grand.wav) | [Revised Studio Grand](../test_samples/yamaca-c3-studio-grand-v2.wav) | [Editable project](../test_samples/yamaca-c3-studio-grand-v2.ssk)

The test keeps the same 51 strokes, pitch, start and end times, strengths, seed, centered pan, preset controls and ten-second trim as the [first evaluation](c3-evaluation.md). Studio Grand now uses engine 25. Engine 24 remains available for earlier projects. The new project is 8,164 bytes. Both stereo channels matched exactly after replay from disk. The recording enters only the analysis.

## Treble decay

![Release comparison with the recording above and revised Studio Grand below](../test_samples/c3-v2-release.png)

At 1.977 and 3.959 seconds listen for the pitched ring that follows each strike. A fast initial component now gives way to quieter unison strings. Higher notes have a longer release, with less energy scattered around the note at key-up.

| Time and frequency | Recording | Earlier | Revised |
| --- | ---: | ---: | ---: |
| 1760 Hz, first 100 ms | -15.5 | -19.6 | -16.6 |
| 1760 Hz, 300-400 ms | -29.4 | -42.8 | -30.6 |
| 1866 Hz, first 100 ms | -18.0 | -22.2 | -19.9 |
| 1866 Hz, 300-400 ms | -35.3 | -48.4 | -38.1 |
| 1760 Hz, 3.67-3.90 s | -45.5 | -75.7 | -46.9 |

Values are dBFS in a 50 Hz band centered on the nominal pitch. The last 1866 Hz window includes the start of another strike near its edge. During 200-300 ms, energy 30-75 Hz either side of the two pitches sits 31-32 dB below their centers, compared with 28-29 dB in the recording and about 16 dB in the earlier render. The revised pitched ring is slightly too isolated there. The last repeated 1760 Hz note still ends sooner in the synthesis, around 4.24 s.

## Harmonics and dynamics

![Matched 8192-sample analysis with the recording above and revised Studio Grand below](../test_samples/c3-v2-overview.png)

The louder 5.5-8.5 second section now excites more upper partials as strike strength increases. The low-middle band remained close. Quieter passages still need work, especially the opening. The short-window [attack view](../test_samples/c3-v2-attacks.png) also shows that the upper harmonics have different timing and spacing even where total band energy matches.

| Passage and band, dBFS | Recording | Earlier | Revised |
| --- | ---: | ---: | ---: |
| 5.5-8.5 s, 90-500 Hz | -15.4 | -14.4 | -15.1 |
| 5.5-8.5 s, 2-4 kHz | -38.8 | -50.8 | -40.3 |
| 5.5-8.5 s, 4-8 kHz | -56.2 | -70.2 | -56.8 |
| 0-1.8 s, 4-8 kHz | -74.8 | -70.1 | -65.9 |
| 2.1-3.7 s, 4-8 kHz | -81.9 | -73.2 | -75.3 |
| 8.9-9.6 s, 2-4 kHz | -53.6 | -64.5 | -59.9 |

The overall RMS changed from -17.44 to -17.92 dBFS versus -17.65 in the reference. The new peak is -1.62 dBFS. The stereo 100 ms RMS correlation fell slightly from 0.917 to 0.906. The overall envelope remained similar while some local dynamics moved further away. In the opening, 4-8 kHz was already too bright and the gap grew by 4.2 dB. This band is quiet in absolute terms.

## Texture and stereo

The [low-frequency view](../test_samples/c3-v2-body.png) still shows smoother, straighter lines in the synthesis. The board has additional lightly damped modes and more diffuse excitation. Each stroke computes its own response, so overlapping notes add together without shared state. There is no model of a common moving pedal or nonlinear interaction among keys.

| Whole clip, dB | Recording | Earlier | Revised |
| --- | ---: | ---: | ---: |
| Median bin relative to mean, 90-720 Hz | -12.9 | -21.9 | -17.2 |
| Median bin relative to mean, 720-2000 Hz | -13.2 | -20.6 | -16.3 |
| Stereo side relative to mid | -9.4 | -11.8 | -9.1 |
| 20-90 Hz, dBFS | -46.5 | -37.5 | -39.7 |
| 1-2 kHz, dBFS | -29.5 | -33.1 | -29.6 |
| 2-4 kHz, dBFS | -43.5 | -51.9 | -45.0 |
| 4-8 kHz, dBFS | -61.4 | -69.3 | -62.5 |

The median-bin measure captures reflections, attacks, noise and overlapping notes as well as pitch spread. The recording also contains unknown microphone and room effects. Matching these figures cannot establish perceptual equivalence. This one transcription was used for tuning. A useful independent check would cover isolated notes at multiple strengths and another passage with known pedal movements.

## Reproduce

Use the local files from the [spectrogram instructions](../spectrogram/README.md). Use a fresh output stem for each run. The final comparison prints recording, earlier preview and revised preview in that order.

```powershell
.\build\Release\stroke_performance_bench.exe --score test_samples/yamaca-c3-studio-grand.txt "Studio Grand" build/c3-new 10
python spectrogram/c3_checks.py build/c3-new.wav
python spectrogram/scope.py test_samples/yamaca-c3-reference-10s.wav build/c3-new.wav -o build/c3-new.png
```

The [overview JSON](../test_samples/c3-v2-overview.json) uses the same 48 kHz stereo power analysis and absolute scale as the earlier comparison. The passage checks apply one Hann window per indicated interval. The graphs and audio are local evaluation artifacts.
