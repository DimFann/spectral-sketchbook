# Testing and validation

## Build and run tests

Follow the build instructions in the [README](../README.md). To run the GUI smoke test from the build directory:

```powershell
Push-Location build
.\Release\SpectralSketchbook.exe --smoke-test
Pop-Location
```

The GUI smoke test needs a desktop session and an audio device (or `SDL_AUDIO_DRIVER=dummy`). It writes screenshot/audio artifacts into the build directory and exits. On a Windows desktop, run `.\Release\file_tests.exe --dialogs` from the build directory to open and automatically cancel the native WAV save, MP3 save, and audio open dialogs without writing user files.

## Coverage

- The GUI smoke test opens the actual SDL/ImGui app and checks pressure drawing, simulated coalesced pen positions and pressure, B/E, independent tool settings, undo/redo, native pen checkbox taps, pen slider drags, the Full range button, mouse/pen panning, wheel scrolling to Nyquist, audio publication before stroke release, and pen volume adjustment during playback. It writes `smoke.bmp`, `smoke-high.bmp`, and `smoke.wav`. Core tests cover pitch/view mappings and the 1 Hz/Nyquist endpoints, frequency-mapping round trips, and synthesized 1 Hz and above-23 kHz tones. A physical Windows Ink tablet is still needed to verify native history delivery.
- `audio_tests` uses SDL's dummy audio driver to check continuous render publication, playback during editing, gain changes, loop, and pause. These check software routing; they do not certify a physical tablet's driver or confirm audible output on speakers.
- `timeline_tests` verifies block-reserved horizontal growth against exact-width painting and audio, duration, trim semantics, undo/redo of dimensions, empty clips, and analyzed A4 pitch. `audio_tests` also checks stopping at the end of a clip longer than two seconds and safe playback after shortening/emptying it.
- `file_tests` covers Unicode WAV destinations, native WAV import, decoding errors, and MP3 encode/decode when FFmpeg is installed. On Windows, `file_tests.exe --dialogs` exercises native file pickers.
- Brush tests cover exact drag-distance diameter mapping, the 1/1024 px bounds, all four hardness directions, hardness clamping, and the softer feather. GUI smoke also exercises native pen Ctrl+Alt/Ctrl gestures and verifies they leave canvas data unchanged; it writes `smoke-resize.bmp` and `smoke-hardness.bmp` for preview inspection. The preference file retains internal radius/softness fields for compatibility with earlier versions; existing settings keep their original shape, while larger sizes and the extra softness range now persist too.
- Preview tests compare sampled predictions against independently stamped canvas copies across drawing/erasing, tiny to maximum brushes, hardness, pressure enabled/disabled, fractional scroll positions, zoomed-out views, canvas edges, and growth beyond the current clip. Canvas sampling tests compare peaks and colors against the original sampling algorithm at multiple zoom levels. Preview prediction leaves the source canvas and duration unchanged.
- The GUI smoke test sends an SDL drop batch containing an unsupported file, a valid WAV, and an additional file; it verifies background import and Undo restores the original canvas and duration. SDL drop paths are copied before the event expires and routed to the same `startImport` handler used by the picker. File tests check supported/unsupported and mixed-case extensions.
- Cancellation tests cover import analysis, edited-source rendering, and MP3 decoding, check prompt cleanup and absence of partial results, and verify full progress/ready PCM on success. The GUI smoke test attempts blocked canvas and undo input during a longer import, clicks the modal Cancel button with native pen events, and verifies the original canvas/tool state and playback are restored. It writes `smoke-import.bmp` for visual inspection. Audio tests also ensure an obsolete editor render cannot overwrite newly installed imported PCM.
- `fidelity_tests` checks exact untouched mono PCM (including impulses and low bass), selective erasing, unchanged distant samples, additive painting, exact sample trims, Undo, Clear, and cooperative cancellation of edited-source rendering. Pristine source-copy rendering is intentionally fast; tests do not assume that stage remains active long enough to poll externally. History's memory accounting includes shared source and baseline buffers once per unique allocation.
- Trim/regrowth regressions cover tail trims, head trims, sequential trims, complete deletion by either trim command, Undo/Redo, and retained spectral eraser edits. They extend a trimmed import by painting a new tone, then compare the entire appended region against the same paint over silent source PCM; deleted imported samples and filtered-source ringing must not reappear.
- Horizontal zoom checks cover the original default, zoom direction, playhead anchoring (including time zero, negative views, and offscreen playheads), time-coordinate round trips, range clamps, and preference round trips. Timeline tests verify painting at time zero after negative panning and that wholly negative strokes cannot edit or grow the clip. GUI smoke verifies View > Reset View and captures the dark pre-track area; it also uses native pen events to drag the zoom slider and exercises scale changes, verifies canvas data/playback do not change, and writes `smoke-zoom.bmp`.
- Canvas zoom checks cover anchored pitch/time transforms, note spacing, zoom-aware pitch panning and bounds, preference round trips, and preference key order. GUI smoke exercises Ctrl+Space tap, cursor-anchored mouse zoom in/out, key release during a drag, pen zoom, focus-loss cleanup, and the Canvas zoom slider; it verifies unchanged canvas/audio playback and writes `smoke-canvas-zoom.bmp`.
- Content-end tests erase a playing clip's tail without changing its allocated length, verify Loop wraps at the shortened audible end, check master-volume independence, and stop safely on empty content. Brush tests cover sub-visible result deletion.
- `project_tests` checks blank/source-backed round trips, exact rendered sound, persisted source trim bounds, Unicode paths, failed/atomic saves, malformed files, and cancellation. GUI smoke opens a dirty-project close confirmation while unfocused with the zero-sized viewport SDL reports when minimized, restores focus and viewport size, and checks that the dialog recenters before Cancel preserves the project. It also verifies Ctrl+S overwrite, New, and Open. Native dialog tests also cover project save/open.

Smoke-test image and audio outputs are diagnostic artifacts, not expected repository files. Build outputs live under `build/`, which is ignored by Git.

`timbre_tests` covers RGB corners and the cyan triangle, actual triangle slope, idempotent/order-independent color compositing, fixed amplitude, erase/preview agreement, undo/redo, growth/trims, waveform harmonic ratios, high-pitch alias rejection, version 3 color persistence, rejection of legacy project layouts, and imported audio with colored additions. GUI smoke selects all four waveforms through native pen input, draws and overlays colored strokes, and checks history plus unchanged content when only selecting a color. Inspect `smoke-wave-sine.bmp`, `smoke-wave-saw.bmp`, `smoke-wave-square.bmp`, `smoke-wave-triangle.bmp`, and `smoke-timbre.bmp` for picker, graph, and canvas colors at the minimum window size.

For cursor note labels, inspect `smoke-cursor-note.bmp` (small brush, label beside the tip) and `smoke-resize.bmp` (large brush, label centered in its preview). Labels use white text without a background or border.

GUI smoke also checks that Esc resets vertical zoom to 1x without changing horizontal zoom.

Musical-grid tests cover the 4/4 at 90 BPM default, bar/beat/subdivision counts, 3/4 and 6/8 timing, panning anchors, density reduction, and saved tempo/meter validation. GUI smoke selects a meter with the pen, drags tempo, types a decimal BPM value, and verifies unchanged audio/content plus the requested control order. Inspect `smoke-timing.bmp` for bar lines and the separate ruler border, and `smoke-layout-small.bmp` for the layout at 1024 by 720.

Shift note-lock smoke checks compare mouse and pen draw/erase gestures with vertical drift against perfectly horizontal strokes at normal and scrolled/zoomed pitch scales. They check hover snapping, releasing Shift mid-stroke, and focus-loss cleanup. `smoke-note-snap.bmp` shows the locked cursor and note label.

## Performance checks

After building with the README commands, run these from the repository root:

```powershell
.\build\Release\performance_bench.exe
.\build\Release\SpectralSketchbook.exe --performance-test
```

The DSP benchmark measures a full two-second colored clip and a small subsequent edit. The GUI benchmark uses a fixed colored scene and moving cursor, reports hover performance followed by forced visible redraw performance, and exits without reading or saving preferences. FPS depends on the display/VSync and hardware; compare canvas CPU time as well as FPS.

On the development Windows machine, the initial benchmark measured about 43 fps, 14.0 ms per canvas raster, and 461 ms for a small audio edit. After caching, a measured hover run reached about 117 fps and 0.63 ms per canvas raster; the small audio edit took about 11 ms. A later forced-visible-redraw run measured 120 fps and 5.4 ms per canvas raster. These are representative measurements, not timing assertions in CTest.

`cache_tests` compares incremental audio against full synthesis through draw, erase, color-only changes, undo, growth, both trims, length-only changes, empty clips, imports, and switching documents. It compares cached canvas pixels against uncached sampling across previews, invalidation, scrolling/zoom, and imports, and verifies stationary frames reuse their base pixels.

`layer_tests` covers independent paint and phase seeds, repeatable randomized audio, layer gain/mute summing, undo/redo, incremental/full mix agreement, trims, version 4 round trips, version 3 compatibility, malformed layer metadata, actual waveform harmonics in magnitude analysis, and asynchronous display publication. GUI smoke uses native pen controls to add a layer, randomize it, draw, remove and undo its removal, mute it, and toggle the actual mixed-audio spectrogram before capturing `smoke.bmp`.

`drawing_mode_tests` checks Notes/linear-Hz transforms, frequency-anchored zoom, FFT-bin dimensions, a flat tone and bass band without waveform harmonics, deterministic phases, overlap-add cache invalidation, Spectrum brush/preview agreement, mixed-mode projection, imports, v5 saves, and v4 compatibility. GUI smoke selects Spectrum through the native Mode menu, draws with bin snapping, verifies other layers remain unchanged, and captures the mixed audio on the linear-Hz scale. `--spectrum-performance-test` runs the same hover/forced-redraw benchmark in Spectrum mode.

Conversion-warning smoke checks verify that menu selections do not paint under the popup, Cancel preserves the drawing and vertical scale, and OK applies the requested mode while remembering the suppression checkbox. Preference round trips cover warning suppression.

Eraser cache regressions compare partial frequency-band refreshes to full redraws in both modes, verify unchanged stamps/eraser previews do not invalidate pixels, and check generation-tagged preview reuse over blank areas. GUI smoke verifies a no-op erase does not create an Undo transaction or queue audio. `--erase-performance-test` and `--spectrum-erase-performance-test` simulate active erase strokes before a forced-redraw phase. On the development machine, eraser canvas raster time fell from about 7 ms to 1 ms in Notes and 11 ms to 1.7 ms in Spectrum; hardware/display pacing affects FPS.

`cache_tests` also compares brush/eraser footprints at every viewport edge with an equivalent expanded viewport in both drawing modes, including offscreen preview samples. Incremental magnitude analysis is compared bit-for-bit with full analysis for initial/identical PCM, a local edit, growth, trimming, and an empty clip. The DSP benchmark reports full versus local-edit FFT cost; a development run measured 59 ms / 384 windows for a full two-second analysis and 11 ms / 34 windows after a local edit. These are analysis times, not end-to-end input latency.

History tests verify configurable capacity, bounds, and independent phase state during Undo/Redo. Preference tests round-trip the Undo limit and panel visibility. The application now pins the matching ImGui docking release; GUI smoke uses the right-side Brush/Layers controls and checks the picker fits at 1024px width.

GUI smoke drags the Brush tab free, clicks its floating window over the canvas and checks the document remains unchanged, then uses the layout reset to verify both panels dock again. `smoke-floating-panel.bmp` captures the detached panel.

Panel-layout smoke now drags from empty title-bar space, splits the right dock side by side and then vertically using broad edge targets, verifies tab-bar drops still group tabs, and resets the layout. It also checks every arrangement leaves document data unchanged. `smoke-panels-side-by-side.bmp` and `smoke-panels-stacked.bmp` capture the layouts; the final screenshot shows the relocated brush controls and padded preview at minimum window size.

Waveform-panel smoke uses barrel-relative pointer coordinates so picking works at any panel width, exercises Full range and Reset View through View, and uses the compact main-toolbar sliders. Preference tests round-trip Waveform visibility. Minimum-size screenshots show all three panels, the fitted barrel and full-width plot above it, and the filename/status header.

Layer-row smoke double-clicks a title, types a replacement and confirms it, verifies rename undo/redo preserves phase, saves/reloads the name, and adjusts only that layer's Volume. Mute assertions verify other layers remain unchanged. Picker checks verify projected barrel geometry and the waveform plot above it. Core history tests cover phase independence across renaming.

Navigation smoke verifies the whole-sample overview moves the viewport to an absolute sample timestamp without changing content/playback, then grabs the playhead arrow and drags it to a known timeline time. Layout assertions check overview/canvas/timeline/transport ordering and right alignment of Spectrogram/Mode on the Meter/Tempo/BPM row. Screenshots show the gold arrow and both timestamped bars; no standalone playback slider remains.

Roomier-layer smoke checks top-header insets for Brush, Waveform, and Layers at minimum window size, verifies centered Start/Play/End and pinned Volume/Loop geometry, and checks truncate controls reach the content bottom without an unused footer gap. Existing layer mute, volume, rename, phase/history, docking, and timeline interactions remain exercised through native UI input.

Toolbar/transport smoke checks include vertical margins around the main-bar sliders, centered icon-labelled Start/Play/End buttons, and Loop immediately after Volume on the left without overlapping transport buttons.

Layer visibility tests check visible/unmuted defaults, independent mute/visibility in both Notes and Spectrum sampling, unchanged synthesized/cached audio, hidden-layer v5 persistence and old-file visible defaults, unknown flag rejection, filtered spectrum publication, coalescing, and restoration of direct PCM analysis. Native GUI smoke toggles the eye in both display views, verifies no playback render/request replacement, compares restored paint pixels exactly, and captures `smoke-layer-hidden.bmp` and `smoke-layer-muted.bmp` for the off-state icons.

Tools-panel smoke clicks Erase, Brush, and Select, verifies Select cannot paint, rejects a reserved playback binding and duplicate tool binding, and rebinds Brush to Shift+Q through the key-capture modal. It checks the old binding stops working and the new binding activates Brush without editing the document. Preference tests round-trip tool bindings, selection, and Tools panel visibility.

Outer-toolbar smoke drags the grip to top, right, bottom, left, a floating position, and back to the left. It verifies full-edge coverage, fixed 34px thickness, absent title/resize controls, 32px buttons with 1px spacing in Brush/Erase/Select order, orientation changes, and an inset panel dock tree. It checks the document remains unchanged and captures smoke-toolbar-top.bmp, smoke-toolbar-bottom.bmp, and smoke-toolbar-floating.bmp. Preferences round-trip the toolbar edge and floating position.

Timeline-layout smoke keeps the transport group centered, verifies Volume/Loop share the tempo row, and exercises seeking/overview dragging after the square timeline frames were aligned flush with the canvas. Minimum-width screenshots also cover the wrapped Spectrogram/Mode row and the time readout immediately after End.

Per-stroke phase tests cover stable repeated stamps, distinct stroke seeds, unchanged earlier audio after later randomized paint, phase-only cache invalidation, Undo/Redo, erasing/trimming/conversion, and exact project round-trip sound in Notes and Spectrum modes. Native GUI smoke checks the phase checkbox changes only brush state and newly drawn strokes receive stored seeds.

Phase-conversion regression tests cover aligned strokes beside stronger randomized paint and exact randomized-angle preservation from both legacy layer seeds and stroke seeds. When the local test_samples/phase_weird.ssk fixture is available, all originally aligned painted cells are checked after a Notes/Spectrum round trip. Project tests round-trip phase-origin grids and reject malformed dimensions.

Audio-preserving conversion tests compare exact PCM for sine/square/saw and randomized strokes in both directions, repeated switches, edits followed by switching, Undo/Redo, full erasure, and the local phase_weird.ssk fixture. They verify new strokes against the selected model independently. Project round trips include retained colors and PCM. Audio-device tests compare byte-identical WAV exports before/after conversion at the same master volume.

Conversion-progress checks verify cancellable conversion leaves its source unchanged and successful work reports completion. GUI smoke waits for asynchronous conversion, requires the progress dialog to render, and captures smoke-mode-conversion-progress.bmp while continuing the existing conversion, sound, docking, and input checks.

`responsiveness_tests` verifies snapshot isolation, sparse growth/trim/regrowth, small retained-page cost for a one-cell edit in a logically large grid, pressure/phase interpolation, back-to-back queued stroke order, canvas request coalescing without stale pixels, and draining the latest background preference save. Existing audio/cache/format tests exercise the paged grids through synthesis, imports, retained colors, Undo and serialization. GUI smoke uses the asynchronous stroke/canvas paths after its startup routing self-tests and waits for the matching published visibility revision before comparing restored pixels.

Performance output now separates **UI canvas submit/upload time** from **background canvas time**, including completed worker-frame count. On the development Windows machine, Spectrum forced redraw changed from 35.7 UI FPS / 26.9 ms synchronous canvas work to 120 UI FPS / 0.068 ms UI canvas work, with 10.3 ms average background rendering. The erase phase changed from 47.8 to 77.6 UI FPS; that phase includes initialization. These measurements are workload/hardware dependent, not timing assertions or guarantees about audio latency. CPU rendering and texture presentation can complete at different rates because requests coalesce.

Navigation presentation regressions map known time/pitch points through cached-frame UVs into panned and cursor-anchored zoomed views in both Notes and Linear axes, before any replacement worker frame is available. They reject nonoverlapping/incompatible views and stale cursor stamps, and verify preview frames retain a clean base image for reprojection.

`sound_picker_tests` covers pure standard waveform selection across pan, palette gamut and preserved waveform color families, stereo channel isolation in Notes and Spectrum, incremental channel caches, preview metadata, idempotent pan blending, history, stereo-preserving conversions, project v10 round trips, trims, and palette-only worker invalidation. Preferences round-trip the chosen color-vision mode and brush pan. Native GUI smoke selects sine on the left, square on the right, triangle at center, and exercises adapted palettes in its waveform screenshots. Simulations and feedback from users with color-vision differences remain necessary for perceptual evaluation; these tests do not certify universal color distinguishability.

Barrel coverage checks every pairwise interval, duplicate landmark identity, genuine sine/square oscillator output, full stereo range, snap thresholds/disable, projection inversion, nonselectable caps, back-facing label culling, frame-rate-independent flick decay, and preservation of view versus sound state. Project tests retain explicit weights through editable v10 saves, conversion, history and trims. Color tests check retained waveform hue families, finite/gamut-safe anchors, and palette independence from pan. Preferences round-trip explicit weights and rotation options. Native GUI smoke flicks the knob, toggles both options, selects sine/square directly, verifies near-landmark snapping and unchanged document/audio, and captures `smoke-barrel.bmp`. The existing two-cycle preview remains above the barrel.

`pan_overlay_tests` reconstructs the supplied icon alpha exactly, checks fixed-size/aspect icon geometry under independent time/pitch zoom and window dimensions, verifies left/center/right and diagonal motion at six pixels per second, checks seamless phase wrap, and verifies blank/preview/clean-base masks. Animation visits immutable fields without requesting new worker frames. The normal GUI smoke screenshots include the animated overlay; the documented UI performance run includes its CPU geometry cost. The animation is presentation state and does not affect audio, project data, or Undo.

Live-cursor regressions simulate continuous pointer movement against a deliberately stale worker frame. They require nonempty current-position geometry on every frame through pressure changes, tiny/maximal diameters, hard and fully feathered brushes, with bounded work and matching pressure/falloff. Palette tests require stronger anchor saturation in normal and adapted modes while retaining waveform color identities. The native GUI smoke and performance runs exercise the independent current-pointer footprint over the clean asynchronous canvas.

For the transition-heavy chevron benchmark, run `.\build\Release\SpectralSketchbook.exe --pan-performance-test` from the repository root after the normal README build. It fills the view with many changing pan blends, exercising all 17 direction bins rather than only centered strokes. Its forced-redraw phase also exercises a maximum-size live brush preview. Compare UI canvas time and FPS separately from background raster timing. `pan_overlay_tests` covers asynchronous mesh generation, throttled cache reuse, correct motion vectors, clean-base/preview isolation, and an all-direction stress field. Native smoke verifies immediate SDL cursor restoration on panel entry, window leave, Select, and resize gestures outside the canvas, while retaining normal brush behavior inside it.

Uniform preview tests verify fixed icon geometry for both the live brush tip and panel swatch through tiny/default/maximal radii and left/center/right/diagonal pan. The uniform path is bounded to the current clip and never scans the document mask. Canvas-boundary native smoke also exercises a captured resize gesture after leaving the canvas; it requires a visible native cursor and no stuck brush footprint.

Captured-picker regressions project outside points on every side/corner back onto the valid barrel surface, test continuing pan movement along an outside side, and exercise native mouse/pen drags above/below and outside corners. Release outside must stop selection, and moving the captured picker over the canvas must never paint or queue audio.

Sampler regressions verify density-weighted pan/waveform across visible layers, hidden-layer exclusion, empty/out-of-range sampling, mouse and native pen one-shot/continuous input, release-Alt-with-contact painting suppression, and Ctrl+Alt resize priority even with Sample selected. GUI smoke clicks the actual eyedropper toolbar button and verifies tool activation without document/audio/history edits. Preferences round-trip the fourth (Sample) binding, which defaults to unbound to preserve existing customized shortcuts.

`selection_tests` checks reversed selection drags, edge adjustments, Ctrl-move/drop, before-zero clamping and cancellation; waveform/pan density mixing, overlapping moves, gap deletion, crop-to-zero, extending paste, layer isolation, stereo retained PCM and baseline mixing, imported source bounds, erased-source preservation, cross-mode stereo paste, cancellation, and one-step Undo/Redo for destructive actions. Native GUI smoke draws/resizes mouse selections, moves with Ctrl without hardness changes, exercises Ctrl+C/X/V and both footer buttons through the background worker, verifies exact history restoration, and checks pen release outside the canvas. It captures `smoke-selection.bmp`.

Selection-preview responsiveness tests compare coalesced worker pixels and pan with a real move, preserving other layers, require unchanged document snapshots, and verify return-to-origin and cancel restoration without a document revision. Native smoke waits for the live dragged frame, verifies unchanged document data before Enter while temporary audio updates, captures `smoke-selection-moving.bmp`, and requires the I-shaped cursor to replace the native arrow over the canvas except when the supplied hand indicates Ctrl movement or pan.

Move-loss regressions repeatedly move isolated paint between fractional column positions and back, requiring unchanged stored data, exercise the last selected cell with full waveform/pan/phase metadata, check energy conservation, and move isolated stereo PCM repeatedly with bit-for-bit sample preservation. Native smoke verifies Brush, Erase and Sample dismiss selection without changing document data.

Floating-selection checks require immutable original snapshots, independently composed move/paste frames, no replacement/resizing on plain clicks, and cancel restoration. Native GUI smoke verifies release leaves the move floating, Enter creates one exact Undo step, Escape discards a move/paste, Space starts playback while floating, and supplied open/closed hands appear for selection movement and ordinary pan. `smoke-selection-moving.bmp` includes the animated marquee, right-side hint and closed-hand cursor. Temporary audition may update PCM, but must not change document data/history before Enter.

`lasso_tests` verifies concave polygon/scanline agreement, freeform input and two-axis movement, clipping at frequency edges, mask-preserving cut/copy/paste, mix/phase/pan/layer isolation, exact Undo/Redo and cancellation. Retained-audio tests require source plus remainder to reconstruct the original samples, octave transposition at constant duration, native-Hz Spectrum shifts and preserved stereo channel levels. Preferences tests round-trip the fifth tool and migrate conflicting legacy S bindings. Native GUI smoke activates S, traces a polygon, exposes Delete Selection while hiding Keep Selection, moves in both axes, exercises Ctrl+D on normal/vertical/floating/pasted selections, copies/cuts/pastes the mask, commits with Enter and verifies exact Undo/Redo. It captures `smoke-lasso.bmp`. Button and keyboard lasso deletion must produce identical documents and each undo in one step.

`retained_edit_tests` reproduces the converted-blue erase/repaint failure in both display density and stereo audio. It requires full brush takeover without erasing first, independent partial source/paint amplitudes, identical preview/storage behavior, idempotent repeated stamps, unchanged source snapshots, exact Undo/Redo, mask-preserving trims/moves/conversions, v11 round trips, rejected-invalid-save safety, v10 compatibility, and unchanged row placement/audio when growing converted canvases. Cache regressions also verify repeated unchanged erasing stays a no-op.

Floating Delete tests cover original interval/mask holes, overlapping destinations, layer isolation, one-step Undo/Redo and discarding a pasted float after a cut. Native GUI smoke exercises the Delete key on a floating vertical move, the enabled Delete Selection button on a two-axis floating lasso, and Delete on a floating paste.

`instrument_tests` checks audible Bass/Kick/Pluck synthesis, timeline onset, percussion decay, pressure amplitude, barrel stereo isolation, event-density-independent retriggering, immutable history sources, Undo/Redo, exact stereo sound through all three mode switches, incremental cache invalidation, v12 project and preference round trips, trims, selection copies, Clear, and consecutive queued instrument gestures. Manual audition should check bass slides, kick punch/click, bright/dark waveform blends, spectral erasing and tail length with speakers/headphones. Instrument panel controls scroll within the same dock, and the crosshair denotes one fundamental rather than a multi-frequency brush footprint.

The GUI smoke test also selects Instrument through the real Mode dropdown, cancels its conversion warning, confirms a second attempt, checks exact retained stereo PCM and the dynamically renamed panel, selects Kick through its preset dropdown, draws with mouse input, and checks one-step Undo/Redo. It captures `smoke-instrument.bmp`.

## Retained-audio live-update regression

`retained_cache_tests` compares cached stereo PCM with the full renderer through painting, waveform/pan/phase changes, retained-coverage-only changes, erasing, Undo/Redo, complete removal of retained sound, growth/trims and all drawing modes. Arbitrary source-filter patches must exactly match the corresponding full-render samples, including FFT overlap at patch boundaries. Work counters require unchanged snapshots to synthesize/filter zero samples and local edits to avoid full-clip work. When `test_samples/probably_complicated.ssk` is present, its dense three-second retained layer is checked directly; a separate cold audio render runs while queued strokes and a normal paint canvas (Spectrogram off) publish independently. `file_tests` checks cancellable project opening prepares stereo caches and transfers them into playback for the first edited frame.

After the README build, benchmark a specific project from the repository root:

```powershell
.\build\Release\performance_bench.exe test_samples/probably_complicated.ssk
```

This reports cold/unchanged stereo renders, four live-size edits, recomputed tone/source sample counts, and maximum error against full synthesis. Initial measurements on the development Windows machine reduced this fixture's small stereo updates from about 4.55 seconds to 77-110 ms; unchanged renders took about 0.13 ms. These are workload-dependent observations, not timing assertions. The first project-open render and document-wide invalidations still require full work; the completed opening caches are retained for subsequent edits.

`sample_dump_tests` reproduces the invalid-sample save rejection and verifies diagnostic export still writes all unsaved layers, retained references, stereo source PCM, playback data, NaN payload bits, integer phases and above-one grid coordinates without mutating snapshots. It covers Unicode destinations, completed-file markers, cancelled overwrite preservation, write errors and temporary-file cleanup. GUI smoke clicks Debug > Dump Sample Values, writes `smoke-sample-values.txt` asynchronously, and verifies the document is unchanged. Native dialog checks (`file_tests.exe --dialogs`) include the diagnostic save dialog.

`instrument_palette_tests` exercises all fifteen voices and every exposed parameter at both ends of its range, requiring audible changes, finite output and complete tooltip metadata. It checks deterministic noise, density-independent gestures, open/closed hat tail differences, high-pitch partial limits, barrel pan, preset preference round trips, exact project PCM and stereo-preserving mode switches for every voice. The instrument guide provides manual audition starting points for acoustic-like variations; listening remains necessary to assess their musical quality.

`instrument_pitch_tests` measures spectral peaks at 220/440/880 Hz for every pitched preset (with optional modulation disabled), checks substantial spectral-band movement for all noise-based presets, rejects flat low/high hat tuning ranges, and exercises actual Wind/Clap stroke workers at two heights through full, zoomed and scrolled pitch views on a selected child layer. This covers the fixed-band Clap/hat/noise regression that same-pitch preset tests could not detect.

`retained_trim_tests` covers colored retained Notes/Spectrum/Instrument sources trimmed at fractional column positions, tail-to-zero, head-to-zero, and combined selection crops. Every result must have zero density on silent padded reference cells, save/reopen successfully, preserve stereo PCM exactly through serialization, and leave original shared references untouched. A separate fixture reproduces `Invalid retained canvas colors` with a legal sine density of 1 on amplitude 0 and requires the diagnostic dump to identify its cross-field violation and row/column.

## Stroke-only project regression

For the five-second 1–2 kHz Notes/Spectrum benchmark, build and run `stroke_performance_bench` as described in the [performance report](stroke-synthesis-performance.md). It covers all four Notes waveforms and a blend, centered/panned output, painting versus synthesis, cache reuse, local/full edits, project reconstruction, and isolated envelope/pan optimization probes. The probes validate finite output, sample counts and maximum differences; they are excluded from the application. Timing results are observations rather than timing assertions in CTest.

`stroke_project_tests` uses the application serializer and checks exact reconstructed canvas/stereo output across all 27 instrument engines, tool switches, phase seeds, canonical worker brush input, time deletion/copy/paste/moves, head/tail trims, partial erasing, lasso extraction/removal/movement, layers, shared geometry and clear. Dense smooth instrument input must reduce to its envelope endpoints before both live synthesis and saving. File-size budgets guard against accidental rendered payloads. Corruption, unsupported raw grids, atomic failure, old-format rejection and cancellation are covered.

Historical grid/PCM persistence assertions in older DSP tests use `tests/GridProjectIO.*`, a test-only codec. They protect existing synthesis/cache behavior but do not provide application compatibility with old files. `file_tests` opens a newly generated stroke project through the actual background audio/cache preparation path.

## Notes envelope optimization and RAM sampler

`notes_envelope_tests` compares production output with `tests/ReferenceNotes.h`, a frozen pre-optimization renderer excluded from the app. Coverage includes all four bases, a four-way blend, legacy timbres, center/extreme/intermediate pan, layer/per-cell phase seeds, silent residual densities, varying pan and colors, local cached erasing, dense rows exercising the approximation budget, retained-source additions/erasing, fractional trims, exact save/reopen and cancellation. Output must be finite, have the same sample count and remain within 3e-6 of the reference.

`process_memory_tests` validates native resident-byte queries and asynchronous publication by the sampler. The GUI smoke screenshots include the new bottom-left RAM readout; sampler queries never run on the input thread.

Integration validation passed all 26 Windows test suites and the GUI smoke test. A separate Linux Release core build passed `notes_envelope_tests`, `process_memory_tests`, and `stroke_project_tests`.


### Single-preset stroke lists

With the local transcription and an unused output stem, run the following in PowerShell.

```powershell
.\build\Release\stroke_performance_bench.exe --score test_samples/yamaca-c3-studio-grand.txt "Studio Grand" build/c3-check 10
```

The final argument trims the project to ten seconds. Omit it to keep full releases. The tool paints through the same path as **Stroke list...**, saves a stroke-only project, checks both channels after reopening and writes a separate WAV. The score contains only note events. The recording is unnecessary for replay. Stroke project tests cover invalid rows, cancellation and rebuilding a layer. GUI smoke exercises Example, Add strokes and Undo.

See the [third C3 evaluation](c3-evaluation-v3.md) for the current Studio Grand comparison. Palette tests compare midrange sidebands over four held windows and check exact treble preservation. GPU comparisons exercise a midrange glide and the preceding engine with a treble glide and barrel mix.

### Grand piano checks

Use a Release build. From the repository root run the following commands, choosing an unused .ssk filename. The comparison command refuses to overwrite an existing project.

```powershell
.\build\Release\stroke_performance_bench.exe 7 piano
.\build\Release\stroke_performance_bench.exe 3 piano cuda
.\build\Release\stroke_performance_bench.exe 3 piano opencl
.\build\Release\stroke_performance_bench.exe --piano-comparison build/Piano-comparison.ssk
```

The comparison plays the same six gestures on Classic Piano at zero seconds, Concert Grand at three seconds and Studio Grand at six seconds. It saves 18 editable strokes, reopens them and compares both channels exactly. Try replacing one original stroke with Warm Grand, undoing, redoing and reopening the saved result. The stroke project test also changes the middle voice of a pedal chord under a later spectral erase and checks the recorded path, seed, original branch and both replayed channels.

The instrument benchmark reports voice generation and full painting with both channels synthesized. A level note and a continuous pitch glide exercise steady and changing oscillator frequencies. Explicit GPU runs include backend transfers. See the [performance report](stroke-synthesis-performance.md) for measured results.

### Reference texture comparison

Run `.\build\Release\stroke_performance_bench.exe --piano-texture build/Piano-texture` with an unused output stem. It creates a stroke project and verifies that both audio channels reconstruct exactly before writing a separate 48 kHz stereo WAV. The three five-second sections use identical gestures and velocities with Dry Grand, Concert Grand and Studio Grand. All pitches and times are defined in the benchmark. No reference WAV is required to run it. The chord approximates the register of the opening in `test_samples/yamaca-c3.wav`, without reproducing the performance. Compare at similar listening levels.
