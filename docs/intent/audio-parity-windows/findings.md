# Audio Parity (Windows): Findings

What was checked, how, and what the owner must still check by hand.

## How the work is checked

- **CI (the Windows gate):** every milestone is pushed to `intent/audio-parity-windows`; `.github/workflows/check.yml`
  runs `build.bat` (MSVC /W4, warning-free), `test.bat` (the self-tests) and the snapshot tools on `windows-latest`.
  The self-test log and the snapshots (`ATHER_TEST_OUT`) are the run's artifact. Run ids are in progress.md.
- **Locally (Linux):** the pure C++ files (palette model, meeting model, audio library, Neo codec, DSP) are compiled with
  g++ and their `ATHER_TEST`s run with a small harness, under AddressSanitizer. The Win32 files are syntax-checked with
  mingw-w64 (`x86_64-w64-mingw32-g++ -fsyntax-only`). Neither replaces the CI run.

## Manual checks for the owner

(Filled in as milestones land.)
