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
- Brush tests cover exact drag-distance diameter mapping, the 1/1024 px bounds, all four hardness directions, hardness clamping, and the softer feather. GUI smoke also exercises native pen Ctrl+Alt/Alt gestures and verifies they leave canvas data unchanged; it writes `smoke-resize.bmp` and `smoke-hardness.bmp` for preview inspection. The preference file retains internal radius/softness fields for compatibility with earlier versions; existing settings keep their original shape, while larger sizes and the extra softness range now persist too.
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

Waveform-panel smoke uses band-relative pointer coordinates so picking works at any panel width, exercises Full range and Reset View through View, and uses the compact main-toolbar sliders. Preference tests round-trip Waveform visibility. Minimum-size screenshots show all three panels, the fitted four-band picker and full-width plot, and the filename/status header.

Layer-row smoke double-clicks a title, types a replacement and confirms it, verifies rename undo/redo preserves phase, saves/reloads the name, and adjusts only that layer's Volume. Mute assertions verify other layers remain unchanged. Picker checks verify contiguous four-band geometry and space reserved for the waveform plot. Core history tests cover phase independence across renaming.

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

`sound_picker_tests` covers pure standard waveform selection across pan, palette gamut and luminance separation, centered neutral colors in adapted modes, stereo channel isolation in Notes and Spectrum, incremental channel caches, preview metadata, idempotent pan blending, history, stereo-preserving conversions, project v9 round trips, trims, and palette-only worker invalidation. Preferences round-trip the chosen color-vision mode and brush pan. Native GUI smoke selects sine on the left, square on the right, triangle at center, and exercises adapted palettes in its waveform screenshots. Simulations and feedback from users with color-vision differences remain necessary for perceptual evaluation; these tests do not certify universal color distinguishability.
