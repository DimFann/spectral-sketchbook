# Five-second stroke synthesis performance

The initial investigation below records the pre-integration renderer. The envelope and guarded constant-pan paths have since been integrated; see the integration results at the end. Benchmark-only probes and the frozen reference renderer remain excluded from the application. Project serialization is unchanged.

## Method

Compared Release x64 builds of the current renderer (`796d167`, after stroke-only projects and activity fixes) and release v0.6 (`cd83765`, before the stroke format). Both used the same MSVC compiler and benchmark source on an AMD Ryzen 7 5700X3D (8 cores / 16 threads). The old build is isolated under `build/diagnostics/pre-stroke-format`; it does not add legacy support to the app.

The workload is one feathered horizontal brush stroke with a nominal footprint from 1,000 to 2,000 Hz and zero to five seconds, at 48 kHz. It uses 240 input positions, pressure 0.8, softness 1.18, and a 1,000 x 600 viewport spanning 500?3,000 Hz. Notes spans about an octave of quarter-semitone oscillator rows; Spectrum paints native FFT bins. Pure sine, saw, square, triangle and an equal four-way blend are tested in Notes. Spectrum ignores waveform selection, so only its centered/panned variants are needed.

Centered and panned cases are separate. The captured brush preference had left/right densities 0.612162948 / 0.387837052 (about 22.4% left). This invokes two channel renders, matching AudioEngine. Centered paint needs one render, duplicated for output. Randomized phase is disabled in the main comparison; an additional randomized-phase sine case is measured separately.

Raster, fresh synthesis, unchanged-cache reuse, small updates, large erasing and stroke-worker times are medians of three runs; min/max are in the CSVs. Live-update sequences, mode conversions and file operations are single observations. Harmonic-table startup (about 8?10 ms) is excluded from steady-state render measurements. Audio timings include synthesis-cache/channel selection work, but exclude final device-buffer interleaving, UI scheduling and competing canvas/display workers. The desktop app remained running; these observations are not hard performance guarantees.

## Fresh audio synthesis

| Mode / waveform | Old centered (ms) | Current centered (ms) | Old panned (ms) | Current panned (ms) |
| --- | ---: | ---: | ---: | ---: |
| Notes sine | 161.3 | 162.9 | 1574.2 | 1609.7 |
| Notes saw | 823.2 | 788.9 | 1786.6 | 1744.2 |
| Notes square | 781.8 | 860.1 | 1746.2 | 1661.1 |
| Notes triangle | 803.9 | 858.0 | 1744.8 | 1759.0 |
| Notes four-way blend | 1007.7 | 1026.1 | 2084.3 | 2111.4 |
| Spectrum, any waveform | 173.0 | 169.6 | 369.3 | 333.2 |

The fresh sine renderer is about 1% slower centered and 2% slower panned in this comparison; there is no several-fold regression from the file-format change in that path. Other Notes waveform medians fluctuate by roughly -5% to +10%. The principal fresh-render slowdown is the existing per-sample pan/color path: a panned sine is almost ten times slower than a centered sine, rather than merely twice as slow for two channels. The core oscillator/render loop is unchanged between these commits.

## Editing and reconstruction

| Current workload | Notes sine centered (ms) | Notes sine panned (ms) | Spectrum centered (ms) | Spectrum panned (ms) |
| --- | ---: | ---: | ---: | ---: |
| Rasterize 240 points | 165.9 | 172.6 | 520.7 | 702.2 |
| Actual stroke worker | 175.6 | 188.5 | 544.9 | 647.7 |
| Unchanged audio | 1.5 | 1.3 | 0.2 | 0.5 |
| Small 8 px edit, audio only | 3.1 | 16.2 | 14.9 | 30.1 |
| Large full-stroke erase, audio only | 149.0 | 1450.2 | 173.4 | 318.6 |
| 12 growing-stroke audio updates, total | 362.8 | 3137.3 | 471.5 | 1245.1 |
| Worst growing-stroke audio update | 66.8 | 393.9 | 61.2 | 364.1 |
| Small edit after switching modes, one channel | 115.7 | 137.8 | 413.0 | 477.1 |

The incremental audio cache is working: unchanged renders and small edits are much cheaper than fresh synthesis. A wide round brush also affects a wide time interval at every pointer move: here its horizontal footprint is about 1.16 seconds. The UI requests live audio about every 50 ms, while panned updates can take several hundred milliseconds. Pending requests coalesce, but the synthesis indicator can stay active and audible feedback lags.

Opening a mode-switched project does show a substantial format-related cost. The old format embedded retained audio; the new format replays the recipe and mode adapters. The document-load/reconstruction stage alone changed as follows (single-run observations; playback preparation is additional):

| Converted document | Old load (ms) | Current reconstruction (ms) |
| --- | ---: | ---: |
| Notes sine centered | 206.2 | 943.8 |
| Notes sine panned | 220.9 | 2286.9 |
| Spectrum centered | 626.1 | 1160.9 |
| Spectrum panned | 1149.7 | 1577.6 |

For the converted panned Notes case, the archived project shrank from 44,883,279 bytes to 1,392 bytes. This is expected reconstruction work from removing saved PCM, not evidence that the live audio worker replays the whole stroke history on every edit. Live synthesis still consumes compiled grids and temporary audio caches. Fresh, never-converted project files did not necessarily embed audio even in the old format.

## Hot paths and optimization evidence

1. `renderTones` in `src/Spectrogram.cpp` samples paged amplitude grids at every audio sample. Panned and colored rows also sample six-component waveform/pan densities, normalize/interpolate them, and compute channel gain. A single octave-wide five-second stroke means roughly eleven million row-sample contributions per channel. Cache-friendly row envelopes remove repeated page navigation and integer division from the inner loop.
2. Panning should be compiled alongside amplitude. A constant-pan sine stroke does not need full color interpolation at every sample. Likewise, pure saw/square/triangle and constant blends can select stable oscillator weights once per segment instead of normalizing the same proportions continuously. Mixed-pan/color and per-cell phase changes must retain their general paths.
3. Mode-adapted layers also inspect retained grids and may enter FFT filtering after edits. Small edits in those layers cost much more than the corresponding fresh Notes edit. Track changed tiles and retained-edit summaries where valid; preserve the spectral-edit semantics.
4. On open, compile immutable gesture results once and reuse them among dependent operations. Reduce redundant mode-adapter work only where doing so preserves masks, phase, overlap and later edits. Faster tone generation benefits this reconstruction too.
5. Consider bounded parallel render chunks after the inner-loop improvements. Preserve deterministic mixing and test full-versus-patched output; avoid simply racing row additions into one buffer.

Two isolated experiments in `tests/DenseNotesProbe.h` quantify the available headroom. They are benchmark-only and currently support fresh Notes without per-cell randomized phases:

| Experiment | Existing renderer (ms) | Probe (ms) | Output check |
| --- | ---: | ---: | --- |
| Compile dense row envelopes, centered sine | 169.6 | 66.3 | Exact samples |
| Compile dense row envelopes, panned sine | 1543.1 | 791.2 | Exact samples |
| Dense rows plus uniform-pan fast path, panned sine | 1543.1 | 149.6 | Max absolute sample difference 2.98e-8 |

The exact dense-row experiment also reproduced all tested pure/blended Notes waveforms exactly. The uniform-pan experiment accepts at most 1e-6 variation among cell pan values, so it is a separate approximation with measured error, not an exact general replacement. Both need integration with retained audio, phase seeds, incremental updates, layers and generator-version semantics before shipping. No experiment saves audio or grids into the revised format.

Recommended order: compile/cache amplitude and pan envelopes; add safe constant-waveform/pan fast paths with fallbacks; then optimize mode-adapted edits and reconstruction. The measured constant-pan sine case has over tenfold headroom, so its present delay is not an inherent requirement of a stroke this size.

## Reproduce

From the project root, using CMake as described in the README:

```powershell
cmake --build build --config Release --target stroke_performance_bench --parallel
.\build\Release\stroke_performance_bench.exe 3
.\build\Release\stroke_performance_bench.exe 3 focus
.\build\Release\stroke_performance_bench.exe 3 probe
```

The first argument is the repetition count. `focus` includes sine plus edit/open/mode-switch measurements; `probe` limits work to fresh sine and the experimental paths. General timing rows are medians/min/max in milliseconds; file/mode/live-sequence rows are single observations. The benchmark exits nonzero on invalid reconstruction or probe errors above 3e-6.

Artifacts in this workspace: `build/diagnostics/stroke-timing-before.csv`, `stroke-timing-after.csv`, `stroke-timing-probes.csv`, their validation logs, and `stroke-timing-summary.json`. The comparison CSVs were captured before the final uniform-pan experiment was added; the separate probe CSV contains that experiment.

## Production integration results

The row-envelope compilation and guarded constant-pan sine path are now in `src/Spectrogram.cpp`. Working arrays are reused across pitch rows within each render and cover only the requested time columns. Retained-amplitude interpolation and phase rotations also use compiled row data; they keep the general gain path. Colored waves and varying-pan sine rows use exact dense color interpolation.

The shipped constant-pan predicate is stricter than the earlier prototype: maximum pan spread 1e-7, no retained source or per-cell phase grid, and a conservative 1e-6 aggregate pre-limiter error budget. It includes silent residual and implicit-center densities when checking pan. General rendering remains the fallback.

Fresh render medians (three runs, milliseconds):

| Workload | Before integration | Integrated | Speedup |
| --- | ---: | ---: | ---: |
| Sine, centered | 162.9 | 85.6 | 1.90x |
| Sine, panned | 1609.7 | 187.6 | 8.58x |
| Saw, centered | 788.9 | 383.3 | 2.06x |
| Square, centered | 860.1 | 382.8 | 2.25x |
| Triangle, centered | 858.0 | 447.4 | 1.92x |
| Blend, centered | 1026.1 | 504.2 | 2.04x |
| Saw, panned | 1744.2 | 1008.4 | 1.73x |
| Square, panned | 1661.1 | 940.1 | 1.77x |
| Triangle, panned | 1759.0 | 878.4 | 2.00x |
| Blend, panned | 2111.4 | 1313.1 | 1.61x |
| Randomized-phase sine, panned | 1848.4 | 839.0 | 2.20x |

The panned sine live-update sequence fell from 3,137 ms total / 394 ms worst update to 396 ms total / 73 ms worst update. The same mode-adapted project reconstruction observation fell from 2,287 ms to 916 ms, since reconstruction also uses the faster Notes renderer. Small panned sine edit synthesis fell from 16.2 ms to 3.4 ms. Project serialization remains stroke-only and unchanged.

`notes_envelope_tests` uses a frozen pre-optimization renderer to validate all bases/blends, pan gradients and extremes, legacy colors, per-cell/layer phases, partial cached renders, retained-source edits, dense-row error budgeting, trims and deterministic save/reopen. Initial Windows validation observed maximum reference sample error 2.98e-8, below the existing 3e-6 incremental-render tolerance.

Spectrum DSP is unchanged. System load varied during measurement: an additional paired linear control run measured the old release at 230 ms centered / 486 ms panned and the integrated build at 246 ms / 531 ms. These timing differences should not be read as a Spectrum optimization; no algorithmic speedup is claimed for that path. Both paired runs were slower than the earlier investigation on the same machine. Full raw ranges are retained in `linear-control.csv` and `linear-integrated.csv`.

The main integration measurements are in `build/diagnostics/stroke-timing-integrated.csv` and `stroke-timing-integration-summary.json`. Re-run the benchmark with the `linear` argument to isolate Spectrum. The bottom-left RAM readout samples the current process on a separate worker once a second and is not part of benchmark CPU timing.

## GPU backends (December 2026)

The optional backends and their limitations are described in [GPU audio processing](gpu-audio.md).
The same five-second 1–2 kHz workload was run three times per backend on a Ryzen
7 5700X3D and RTX 5080 (driver 610.88, CUDA Toolkit 13.4). Medians below include
host preparation, GPU transfers and completion. Centered cases render one channel;
panned cases render both. Discovery/compiler startup and rasterization are excluded.
The CPU selection retains the existing renderer.

| Cold audio render | CPU (ms) | CUDA (ms) | OpenCL (ms) |
| --- | ---: | ---: | ---: |
| Notes sine, center | 81.168 | 8.749 | 9.071 |
| Notes sine, pan | 167.845 | 18.004 | 20.510 |
| Notes saw, center | 473.068 | 9.967 | 13.077 |
| Notes square, center | 450.942 | 9.901 | 10.845 |
| Notes triangle, center | 439.825 | 9.794 | 14.091 |
| Notes blend, center | 651.015 | 11.189 | 16.356 |
| Notes saw, pan | 1090.037 | 17.593 | 24.946 |
| Notes square, pan | 1082.835 | 18.987 | 49.286 |
| Notes triangle, pan | 1096.421 | 20.688 | 46.858 |
| Notes blend, pan | 1441.377 | 17.529 | 29.596 |
| Notes sine, random phase | 742.839 | 19.620 | 23.048 |
| Spectrum, center | 161.442 | 104.284 | 119.996 |
| Spectrum, pan | 334.148 | 207.300 | 258.183 |

The gains are strongest for parallel Notes oscillators. Spectrum still prepares
complex-bin envelopes on CPU, which limits its speedup. Small patches can spend
more time preparing/transferring buffers than computing them. Some retained-audio
paths regress with explicit GPU selection: in this run, reopened retained Spectrum
audio rendered in roughly 124 ms on CPU and 235 ms on CUDA. These results do not
justify promising uniform acceleration. Automatic keeps small jobs and sequential
instrument voices on CPU; users can select CPU for workloads that favor it.

All three benchmark runs completed successfully, including the dense reference
probes, incremental/retained edits, and stroke-project reconstruction. Maximum
Notes differences in the five-second probes were below 0.000003. The separate
GPU suite requires dispatch counters to advance and checks both CUDA and OpenCL
against CPU across all DSP paths and all 15 instruments. Cross-backend output is
numerically close, not required to be bit-identical. HIP still needs validation
on AMD hardware. Raw session output is under `build/diagnostics/gpu-bench-*.csv`
and `.log` (local build artifacts).


## Grand piano update, 2026-12-21

Windows x64 Release, Ryzen 7 5700X3D, GeForce RTX 5080. See [testing](testing.md#grand-piano-checks) for commands. Times are local observations in milliseconds, excluding one warm-up. These are worker costs, not stylus-to-speaker latency.

The piano workload draws a one-second, 0.8-strength, 22% right-panned note at 220 Hz or a glide from 220 to 330 Hz. Both use factory defaults, including the natural release. The full measurement covers painting, analysis, mixing, transfers and both output channels. Voice-only timing excludes canvas analysis. Classic Piano is the previous Concert Grand recipe.

| Backend | Runs | Classic voice | Grand voice | Classic full | Grand full | Classic glide full | Grand glide full |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Automatic | 5 | 9.71 | 9.38 | 41.37 | 40.57 | 42.36 | 42.93 |
| CPU | 7 | 9.87 | 9.05 | 117.26 | 118.95 | 117.20 | 124.19 |
| CUDA | 3 | 751.17 | 342.87 | 801.47 | 363.28 | 792.40 | 369.34 |
| OpenCL | 3 | 1094.55 | 525.19 | 1144.38 | 555.00 | 1126.13 | 562.81 |

Automatic kept sequential voice generation on the CPU and used CUDA for suitable parallel processing. This was the fastest measured configuration. Forced GPU modes run the stateful voice kernel in serial chunks. They are useful for parity testing but expensive for this workload. Interleaving four independent modal recurrences brought the initial CPU grand voice observation of 20.27 ms down to 9.05 ms. The CPU glide had a 5.96% higher full median than Classic and reached 161.60 ms in one run. Automatic glide differed by 0.57 ms. Long pedal tails and replaying many strokes will cost more than this single-note benchmark.

### Five-second regression workload

The standard 1?2 kHz run used `stroke_performance_bench.exe 3` before and after the grand changes. Cold synthesis medians in milliseconds follow.

| Sound | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Notes sine | 85.66 | 78.20 | 164.42 | 170.43 |
| Notes saw | 375.25 | 376.97 | 985.76 | 934.91 |
| Notes square | 376.69 | 366.19 | 1006.88 | 861.75 |
| Notes triangle | 372.60 | 379.62 | 931.76 | 850.42 |
| Notes blend | 609.77 | 620.58 | 1315.01 | 1285.30 |
| Spectrum | 158.15 | 168.43 | 327.78 | 323.30 |

Random-phase sine measured 744.53 ms before and 754.34 ms after. Some cases rose, particularly centered Spectrum (+6.5%, after range 158.73?197.63 ms). The Notes and Spectrum rendering paths did not change. Three observations per case are insufficient to distinguish small differences from run variability. Dense probe errors were at most 2.99e-8 after the change. Both runs exercised edits, cache updates and project reconstruction. Local CSVs are in `build/piano-before.csv`, `build/piano-after.csv`, `build/grand3.csv` and `build/grand-{auto,cuda,opencl}.csv`.

All 27 tests and GUI smoke passed. The grand CPU comparison on both CUDA and OpenCL measured a maximum absolute sample error of 1.49e-8. HIP was unavailable. The three-preset listening project used 2,932 bytes for 18 strokes and reproduced both channels exactly on CPU. The edited chord test covers pedal, stereo, a subsequent spectral erase, changing a middle stroke and reopening. No generated samples or masks are serialized.


## Reference texture revision

Same Release workstation, 48 kHz. The former grand is available as Dry Grand (engine 22), alongside the revised Grand (23). The seven-run Automatic benchmark kept the serial voice on CPU with CUDA available for parallel processing. Median times in milliseconds include transfers for the full paint and stereo measurements.

| Model | Level voice | Level full | Glide voice | Glide full |
| --- | ---: | ---: | ---: | ---: |
| Dry Grand | 9.44 | 40.55 | 11.63 | 42.71 |
| Revised Concert Grand | 11.70 | 46.17 | 13.19 | 47.22 |

The additional excitation, denser soundboard and diffuse stereo reflections cost 5.62 ms per level stroke (14%) and 4.51 ms per glide (11%) in this workload. These are worker measurements for a one-second note, including its default release. Replacing an older stroke also replays layer history. Neither timing predicts playback latency or the cost of arbitrary pedal durations.

The five-second 1?2 kHz CPU regression workload used three repetitions before and after. The table gives median fresh synthesis times in milliseconds. The Notes and Spectrum rendering code was unchanged. Mixed increases and decreases in this short run should be interpreted as observations only.

| Sound | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Notes sine | 81.23 | 79.09 | 168.49 | 180.11 |
| Notes saw | 372.91 | 382.59 | 955.10 | 855.74 |
| Notes square | 363.21 | 380.30 | 933.86 | 841.46 |
| Notes triangle | 363.03 | 368.77 | 914.66 | 815.13 |
| Notes blend | 589.69 | 507.32 | 1268.33 | 1156.62 |
| Spectrum | 172.11 | 167.07 | 389.06 | 328.41 |

Maximum dense probe error after the revision was 2.98e-8. The benchmark exercised incremental edits, retained audio and reopening. All 27 tests passed, including GPU parity, pitch, pressure, phase and project replay. The stereo listening fixture reproduced both channels exactly from 21 gestures in 3,331 bytes. See [the acoustic measurements](instruments.md#comparing-the-texture) and [listening fixture instructions](testing.md#reference-texture-comparison). Local results are in `build/texture-before.csv`, `build/texture-after.csv` and `build/texture-auto2.csv`.

## Grand release and single-preset replay

Release on Ryzen 7 5700X3D and RTX 5080, Automatic backend. Run `stroke_performance_bench.exe 7 piano` for one second at 220 Hz, level or gliding to 330 Hz. Median milliseconds include transfers in the stereo paint columns.

| Engine | Level voice | Level paint | Glide voice | Glide paint |
| --- | ---: | ---: | ---: | ---: |
| Room Grand (23) | 11.66 | 48.54 | 12.85 | 47.47 |
| Grand (24) | 11.00 | 45.73 | 12.90 | 47.54 |

The three-run five-second 1 to 2 kHz workload gave these cold audio medians in milliseconds. The Notes and Spectrum synthesis paths were unchanged. The small sample and overlapping ranges in the piano workload limit conclusions about speed.

| Mode | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 79.40 | 83.79 | 170.70 | 173.13 |
| Saw | 382.97 | 375.21 | 843.15 | 847.26 |
| Square | 370.40 | 366.24 | 835.51 | 823.14 |
| Triangle | 364.51 | 349.02 | 805.07 | 811.72 |
| Blend | 504.59 | 502.87 | 1132.38 | 1148.34 |
| Spectrum | 157.64 | 162.19 | 322.64 | 323.29 |

For an isolated A4 held one second at strength 0.8, compare Room Grand with Concert Grand. In 150 ms Hann windows on the mono mix, power at 360-419 and 461-520 Hz relative to 420-460 Hz measured -35.3 dB for both during sustain. At 80 ms after key-up it measured -34.2 and -24.3 dB respectively. The new tail is quieter overall and less concentrated around the fundamental. This ratio also reflects the changing envelope. It measures neither perceived realism nor fidelity to a recorded piano.

The local ten-second Studio Grand project stores 51 strokes in 8,159 bytes. Its separate stereo preview was generated after an exact two-channel reconstruction check. See [single-preset replay](testing.md#single-preset-stroke-lists).

## Second C3 evaluation

Release x64, Ryzen 7 5700X3D, RTX 5080. Run `stroke_performance_bench.exe 7 piano auto` for seven observations per case after warmup. The one-second 220 Hz level and glide tests use the same controls on both engines. The extra 110 ms treble stroke starts at 1760 Hz. Median times in milliseconds include painting and synthesizing both channels in the stereo columns.

| Gesture | Bridge Grand voice | Grand voice | Bridge Grand stereo | Grand stereo |
| --- | ---: | ---: | ---: | ---: |
| Level | 11.65 | 13.60 | 48.22 | 47.36 |
| Glide to 330 Hz | 12.97 | 14.14 | 48.54 | 48.29 |
| Short treble | 4.06 | 7.47 | 27.27 | 35.17 |

The new treble tail extends the rendered voice from 0.54 to 0.97 seconds. The 7.90 ms increase in stereo paint time is about 29%. A dense sequence of high notes will do more work. The midrange voice also has additional filtering cost. Stereo paint ranges overlap for the two midrange gestures. No painting or analysis was moved to the input thread.

Three-run cold audio medians in milliseconds for the five-second 1-2 kHz workload follow. The baseline is the previous release run. Two exploratory runs overlapped compilation and tests and showed large timing swings, so the comparison uses a repeat after those tasks finished. Local CSVs are `build/release-after.csv`, `build/coupled-isolated.csv` and `build/treble.csv`.

| Mode | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 83.79 | 79.58 | 173.13 | 169.36 |
| Saw | 375.21 | 364.20 | 847.26 | 842.64 |
| Square | 366.24 | 363.12 | 823.14 | 842.48 |
| Triangle | 349.02 | 343.79 | 811.72 | 803.29 |
| Blend | 502.87 | 496.36 | 1148.34 | 1120.05 |
| Spectrum | 162.19 | 158.15 | 323.29 | 320.66 |

All 27 Windows tests and GUI smoke passed. CPU comparisons on CUDA and OpenCL for the new grand measured maximum absolute error of 2.98e-8 during a treble glide with barrel mix. HIP was unavailable. The [second C3 evaluation](c3-evaluation-v2.md) uses the same score as the earlier model and verifies exact stereo reconstruction on reopening.

## Third C3 evaluation

The [midrange evaluation](c3-evaluation-v3.md) compares the same Studio Grand controls and strokes. For the timing comparison, run `stroke_performance_bench.exe 7 piano auto` in Release on the Ryzen 7 5700X3D and RTX 5080. The earlier response is Stage Grand (25). Grand (26) adds a short, fixed-size delay and filters on the worker. These measure the median milliseconds for a single voice and for painting plus synthesizing both channels, including transfers.

| Gesture | Stage voice | Grand voice | Stage stereo | Grand stereo |
| --- | ---: | ---: | ---: | ---: |
| 220 Hz for one second | 12.99 | 13.33 | 48.00 | 46.27 |
| Glide to 330 Hz | 14.70 | 14.96 | 50.32 | 50.58 |
| 1760 Hz for 110 ms | 7.79 | 7.68 | 35.68 | 36.03 |

Midrange voice generation adds about 0.3 ms in this sample. The stereo timing ranges overlap for all three gestures. The held treble test verifies exact sample identity in both channels. CPU versus CUDA and OpenCL maximum absolute error was 3.73e-8 for a midrange glide. HIP was unavailable. All 27 tests passed. A GUI smoke run failed a window recentering check during concurrent work and passed on retry.

The five-second 1-2 kHz benchmark uses three repetitions and reports cold audio medians in milliseconds. The baseline is the previous engine's isolated run. The current run follows the test suite to avoid timing concurrent compilation. Local results are in `build/coupled-isolated.csv`, `build/midfinal-notes.csv` and `build/midfinal-piano.csv`.

| Mode | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 79.58 | 79.38 | 169.36 | 165.94 |
| Saw | 364.20 | 363.11 | 842.64 | 837.11 |
| Square | 363.12 | 360.32 | 842.48 | 816.81 |
| Triangle | 343.79 | 344.77 | 803.29 | 800.25 |
| Blend | 496.36 | 491.00 | 1120.05 | 1113.59 |
| Spectrum | 158.15 | 158.23 | 320.66 | 328.45 |

## Fourth C3 evaluation

Run `stroke_performance_bench.exe 7 piano auto` in Release for the [difference-map evaluation](c3-evaluation-v4.md). On the Ryzen 7 5700X3D and RTX 5080, the median milliseconds below compare Unison Grand (26) with Grand (27). Stereo times cover painting and synthesizing both channels including transfers. The extra bass workload holds 49 Hz for one second at strength 0.8.

| Gesture | Unison voice | Grand voice | Unison stereo | Grand stereo |
| --- | ---: | ---: | ---: | ---: |
| Bass | 12.55 | 12.62 | 45.53 | 48.61 |
| 220 Hz level | 12.62 | 12.85 | 46.52 | 48.11 |
| 220 to 330 Hz glide | 14.34 | 14.53 | 49.06 | 49.90 |
| 1760 Hz for 110 ms | 7.46 | 7.47 | 35.98 | 35.52 |

The bass stroke adds 3.08 ms (6.8%) to stereo paint time. The other stereo ranges overlap. All 27 tests and GUI smoke passed. The new bass glide had maximum absolute CPU sample error of 4.48e-8 or less with CUDA and OpenCL. HIP was unavailable. The separate spectrogram application passed the identical-file and signed 6.02 dB comparisons.

The three-run five-second 1-2 kHz workload gave these median cold audio times in milliseconds with `stroke_performance_bench.exe 3`. The source files for these measurements are local to the build directory, in `midfinal-notes.csv`, `v4-notes.csv` and `v4-piano.csv`.

| Mode | Center before | Center after | Panned before | Panned after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 79.38 | 79.42 | 165.94 | 165.23 |
| Saw | 363.11 | 370.58 | 837.11 | 850.57 |
| Square | 360.32 | 369.62 | 816.81 | 834.65 |
| Triangle | 344.77 | 361.34 | 800.25 | 808.21 |
| Blend | 491.00 | 500.16 | 1113.59 | 1127.23 |
| Spectrum | 158.23 | 159.08 | 328.45 | 322.61 |

## Instrument recording controls

Windows Release, before 761d8d8 and after the recording changes in b1502a3. The same five-second 1-2 kHz workload described above ran three times per case with `stroke_performance_bench.exe 3`. The table gives median fresh render times in milliseconds. The application changes leave the Notes and Spectrum render paths alone. Process scheduling and concurrent build activity can affect these short runs, especially the slower cases. Treat the differences as observations.

| Signal | Center before | Center after | Pan before | Pan after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 77.8 | 77.6 | 167.6 | 175.0 |
| Saw | 377.4 | 375.5 | 967.9 | 864.1 |
| Square | 400.3 | 368.4 | 940.0 | 838.2 |
| Triangle | 376.2 | 349.6 | 856.9 | 802.5 |
| Blend | 547.0 | 504.4 | 1155.6 | 1139.5 |
| Spectrum | 158.9 | 158.7 | 321.8 | 321.6 |

With `stroke_performance_bench.exe 3 piano`, the default grand bass voice measured 12.78 then 12.69 ms. Stereo painting measured 134.93 then 135.48 ms. The treble stroke measured 94.94 then 95.20 ms for stereo painting. The glide measured 136.29 then 145.24 ms. No added room is active on the default grand. These medians alone do not establish the cause of the glide difference.

For an isolated room comparison, run `--preview-score spectrogram/c3_fitted.txt "C3 Study" output.f32 2 "Room mix" 0` and repeat with 0.38. Use a fresh temporary output per run. Alternate order, skip the first pair and take seven measurements per setting. Including process startup, CPU voice rendering, stereo summation and output file I/O, the dry median was 234.8 ms (232.4-243.7) and the room median was 245.3 ms (240.3-275.6) for twelve strokes. This excludes editor cache creation. The 10.5 ms increase for this phrase includes generating the longer tails. It is not audio callback latency.

The Release suite passed all 27 cases, including incremental and full rendering, phase, retained edits, preferences, stroke replacement and stereo reconstruction. CUDA and OpenCL passed on the RTX 5080. No HIP runtime was installed. The room is a shared CPU step after either voice backend. The C3 Study project reopened with both channels identical to the original render.

## C3 response and microphone comparison

The C3 response adds calculations during partial setup. The sample loop, number of soundboard filters and audio callback are unchanged. With the same 12-stroke score in spectrogram/c3_fitted.txt and a two-second --preview-score output, alternating preset order and skipping the first of eight runs gave the following CPU medians. The measurement includes process startup, room tails, mixing and file I/O.

| Preset | Median ms | Range ms |
| --- | ---: | ---: |
| C3 Study | 240.97 | 237.58 to 252.63 |
| C3 Close | 241.41 | 239.38 to 287.88 |
| C3 Showroom | 243.51 | 240.86 to 254.56 |

The five-second 1 to 2 kHz workload used stroke_performance_bench.exe 3 on the pre-change and updated Release executables. These are cold audio medians in milliseconds. A first concurrent run overlapped the project export and tests, so the table uses a repeat after those jobs finished.

| Signal | Center before | Center after | Pan before | Pan after |
| --- | ---: | ---: | ---: | ---: |
| Sine | 78.1 | 77.7 | 165.4 | 184.6 |
| Saw | 388.5 | 415.9 | 883.4 | 1003.2 |
| Square | 389.7 | 496.8 | 894.9 | 870.2 |
| Triangle | 378.1 | 367.4 | 817.3 | 823.7 |
| Blend | 582.7 | 533.9 | 1230.2 | 1427.3 |
| Spectrum | 158.0 | 159.4 | 325.3 | 358.5 |

These short runs varied considerably. Centered square ranged from 382 to 520 ms in the second run. Several medians rose, particularly centered square and panned blend. Neither mode invokes the new piano response. These data cannot establish the cause of the changes or rule out a performance regression. The measured piano medians stayed within 1.1% of C3 Study.

All 27 Release tests passed, including cache, phase, retained edit, pressure and save/reopen checks. CUDA and OpenCL ran on the RTX 5080. HIP was unavailable. The old C3 Study, Concert Grand and Treble End Grand previews matched the earlier binary sample for sample on the 12-stroke score. Both new ten-second projects reopened with exact stereo reconstruction.
