# Instructions for GitHub Copilot

- Read the repository [README](../README.md) before making changes.
- Follow the build, test, and run instructions in the README when validating changes. Do not substitute guessed commands or build paths.
- You may always terminate running Spectral Sketchbook instances during development, including for builds, tests, or restarts, even if they have unsaved changes.
- Keep documentation accurate when a code or build change affects the README or its linked guides.
- Place detailed guides, architecture notes, testing information, and limitations under `docs/`; keep the README focused on the project overview, platform, and build instructions.
- Keeping the UI responsive is paramount. Do not block the UI/input thread with expensive processing, blocking I/O, or waits for background work. Move suitable work to background workers and use multithreading where it improves responsiveness. Keep UI-thread updates brief, pass results back safely, and show progress or an activity indicator for long-running operations.
