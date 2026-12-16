# Limitations and future work

This prototype has no stereo editing or general lossless waveform editing yet. Pause and scrubbing can click. Longer/dense clips take more RAM and longer to synthesize; projects are uncompressed, and the grid, PCM, worker snapshots, and history are held in memory. Sample positions use signed 32-bit indices (roughly 13.5 hours at 44.1 kHz); practical clip length is constrained by memory and CPU much earlier. Live updates are asynchronous, not sample-accurate recording. The playhead tracks the callback's submitted sample position and can lead the speakers by a device buffer. A missing audio device leaves the editor usable and displays its error. The canvas uses fixed pitch/time resolution, so extremely small brushes can fall between cells.

Imported-audio erasing is an approximate spectral edit and can blur around selection boundaries. Fresh drawings use additive waveform synthesis and sound tonal/synthetic by design. Legacy WinTab-only pen input is not implemented. Pen tilt, barrel buttons, and eraser-end detection are extension points.

The audio callback currently uses atomically published shared PCM snapshots. Atomic shared pointers may internally lock and release snapshots on the callback thread, so this is not a hard real-time guarantee. A preallocated PCM buffer pool and incremental synthesis are possible future improvements.

## Dependencies and redistribution

The application fetches [SDL3](https://github.com/libsdl-org/SDL/tree/release-3.2.18) (zlib license) and [Dear ImGui](https://github.com/ocornut/imgui/tree/v1.91.9b) (MIT) at pinned revisions. MP3 import/export is optional and uses a separately installed [FFmpeg](https://ffmpeg.org/) executable, which is not bundled. `build.ps1 -Publish` includes required runtime DLLs and copies the SDL3 and Dear ImGui license files alongside the executable for redistribution.
