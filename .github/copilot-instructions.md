# Instructions for GitHub Copilot

- Read the repository [README](../README.md) before making changes.
- Follow the build, test, and run instructions in the README when validating changes. Do not substitute guessed commands or build paths.
- You may always terminate running Spectral Sketchbook instances during development, including for builds, tests, or restarts, even if they have unsaved changes.
- Keep documentation accurate when a code or build change affects the README or its linked guides.
- Do not show tooltips over the color picker (waveform/pan surface), including on hover or while dragging. Keep information in the panel's labels and readout instead. Preserve this behavior when redesigning or replacing the picker.
- Place detailed guides, architecture notes, testing information, and limitations under `docs/`; keep the README focused on the project overview, platform, and build instructions.
- Keeping the UI responsive is paramount. Do not block the UI/input thread with expensive processing, blocking I/O, or waits for background work. Move suitable work to background workers and use multithreading where it improves responsiveness. Keep UI-thread updates brief, pass results back safely, and show progress or an activity indicator for long-running operations.
- Projects must remain stroke-only: save gestures, sound recipes, deterministic seeds, and reconstructable edits. Never embed rendered PCM, amplitude/color/pan grids, analyzed spectrograms, thumbnails, or render caches in `.ssk` files. Rendering and acceleration caches belong in memory only. Do not restore legacy project support or audio import without an explicit user request.
- For synthesis performance changes, use the reproducible five-second 1–2 kHz `stroke_performance_bench` workload, compare before/after timings for Notes waveforms and Spectrum with centered/panned output, and verify full versus incremental audio, phase, retained edits, and save/reopen consistency. Keep timing observations in `docs/`; do not trade sound correctness or responsive input for speed.
