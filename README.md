# Spectral Sketchbook

Spectral Sketchbook is a desktop audio instrument for drawing and editing sound in independent layers on a time-versus-pitch canvas, with musical Notes, direct-energy Spectrum, and gesture-based Instrument drawing modes and a mixed-audio spectrogram view.

* Current goals are prototyping, nailing sample creation feel/output.
* Follow-up may include clip arrangement and more track controls for organizing produced samples into longer tracks.

Development of this project is AI assisted.

## Repository contents

- `src/` — the C++ application, audio engine, spectral processing, and project/preferences I/O.
- `tests/` — core, audio, import, project, and GUI-related tests.
- `test_samples/` — audio fixtures used by tests.
- `build.ps1` and `CMakeLists.txt` — Windows build helper and CMake project.
- `docs/project-format.md` — the `.ssk` project file format.
- [GPU audio processing](docs/gpu-audio.md) — backend selection, runtime requirements, coverage, and validation.

## Platform

The supported desktop targets are Windows x64 and Linux x64, built with C++20. The application uses SDL3 and Dear ImGui, fetched at pinned revisions during CMake configuration. Windows builds use Visual Studio 2022 or newer with **Desktop development with C++**, a Windows SDK, Git, and CMake 3.24 or newer. Linux builds use GCC in an x64 WSL 2 distribution with CMake 3.24 or newer, `pkg-config`, and development files for an SDL3 display backend and at least one audio backend. On Ubuntu/WSL, install ALSA and PulseAudio support with `sudo apt-get install libasound2-dev libpulse-dev`. The first configure requires internet access. Windows Ink pen input is supported; FFmpeg on `PATH` is optional and required only for MP3 export. Projects use the new stroke-only format; legacy project files and audio import are unsupported.

## Build, test, and run

From the repository root in PowerShell:

```powershell
.\build.ps1 -Run
```

The script configures and builds the Release application, runs the test suite, and starts the app. If CMake is not installed but Python is available, the script can use the Python CMake package; install it with `python -m pip install cmake`.

To build and copy the distributable executable into `publish/`, run:

```powershell
.\build.ps1 -Publish
```

The script still runs the Windows test suite, then builds and tests the Linux x64 app in WSL. It writes the Windows package to `publish/windows-x64/` and the Linux package to `publish/linux-x64/`, including the executable and license files. The Windows build statically links the MSVC runtime, so it does not need the MSVC runtime DLLs.

## Drafting a release

`VERSION` starts at `0.1`. From a clean checkout of the GitHub default branch, run one of:

```powershell
.\draft-release.ps1 -Minor
.\draft-release.ps1 -Major
```

The script builds and tests both x64 targets, packages them into `publish/SpectralSketchbook-v<version>-win-x64.zip` and `publish/SpectralSketchbook-v<version>-linux-x64.zip`, increments the version (`-Major` resets the minor number to zero), commits and pushes the version update, and attaches both ZIPs to a draft GitHub release with generated notes. It requires WSL 2 and GitHub CLI (`gh`) authenticated with access to the repository.

## License

Original Spectral Sketchbook code is licensed under the [MIT License](LICENSE). Third-party libraries and the statically linked MSVC runtime retain their respective license terms; see [dependency and redistribution notes](docs/limitations.md).

If the repository has moved or been renamed, the script preserves an outdated build directory as `build.backup-<unique-id>` and configures a fresh `build/`. You can delete the backup after the new build succeeds. The fresh configure downloads dependencies again.

To run the steps separately:

```powershell
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\SpectralSketchbook.exe
```

For DSP tests without downloading the GUI dependencies, configure with `-DSPECTRAL_SKETCHBOOK_CORE_ONLY=ON`.

## More documentation

- [User guide](docs/user-guide.md) — controls, audio workflows, projects, and preferences.
- [Waveform, stereo, and display colors](docs/timbre.md) — the rotating barrel picker, color-vision settings, stereo pan, and stored timbres.
- [Architecture](docs/architecture.md) — design map and implementation notes.
- [Keyed instrument fitting](docs/keyed-instrument-workflow.md) - automated presets, stroke reconstruction, listening tests and spectral comparisons.
- [Testing and validation](docs/testing.md) — test commands, coverage, and smoke-test requirements.
- [Limitations](docs/limitations.md) — current constraints and future extension areas.
- [Project format](docs/project-format.md) — `.ssk` binary format and compatibility rules.
