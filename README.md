# Spectral Sketchbook

Spectral Sketchbook is a desktop audio instrument for drawing and editing sound on a time-versus-pitch canvas. 

* Current goals are prototyping, nailing sample creation feel/output.
* Follow-up may include layer and track features for organizing produced samples into longer tracks.

Development of this project is AI assisted.

## Repository contents

- `src/` — the C++ application, audio engine, spectral processing, and project/preferences I/O.
- `tests/` — core, audio, import, project, and GUI-related tests.
- `test_samples/` — audio fixtures used by tests.
- `build.ps1` and `CMakeLists.txt` — Windows build helper and CMake project.
- `docs/project-format.md` — the `.ssk` project file format.

## Platform

The supported desktop target is Windows, built with C++20. The application uses SDL3 and Dear ImGui, fetched at pinned revisions during CMake configuration. Building requires Visual Studio 2022 or newer with **Desktop development with C++**, a Windows SDK, Git, and CMake 3.24 or newer. The first configure requires internet access. Windows Ink pen input is supported; FFmpeg on `PATH` is optional and required only for MP3 import/export.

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

The script still runs the test suite, then writes `publish/SpectralSketchbook.exe`, its required runtime DLLs, and dependency license files.

## Drafting a release

`VERSION` starts at `0.1`. From a clean checkout of the GitHub default branch, run one of:

```powershell
.\draft-release.ps1 -Minor
.\draft-release.ps1 -Major
```

The script builds and tests the distributable, including required runtime DLLs and dependency license files, then increments the version (`-Major` resets the minor number to zero), commits and pushes the version update, and creates a draft GitHub release with generated notes and all files in `publish/` attached. It requires GitHub CLI (`gh`) authenticated with access to the repository.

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
- [Color and waveform blending](docs/timbre.md) — the RGB picker, cyan triangle mapping, and stored timbres.
- [Architecture](docs/architecture.md) — design map and implementation notes.
- [Testing and validation](docs/testing.md) — test commands, coverage, and smoke-test requirements.
- [Limitations](docs/limitations.md) — current constraints and future extension areas.
- [Project format](docs/project-format.md) — `.ssk` binary format and compatibility rules.
