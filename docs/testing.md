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
- Horizontal zoom checks cover the original default, zoom direction, playhead anchoring (including time zero, negative views, and offscreen playheads), time-coordinate round trips, range clamps, and preference round trips. Timeline tests verify painting at time zero after negative panning and that wholly negative strokes cannot edit or grow the clip. GUI smoke verifies the Default scale button and captures the dark pre-track area; it also uses native pen events to drag the zoom slider and activate 1x reset, verifies canvas data/playback do not change, and writes `smoke-zoom.bmp`.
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
