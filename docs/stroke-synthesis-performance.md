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
