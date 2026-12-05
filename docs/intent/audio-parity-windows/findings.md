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

CI has no microphone, speakers, Bluetooth or call apps, so these need a real PC. Each says what to do and what to see.

1. **Mic plus loopback in a real call.** Join a Zoom or Teams call with a second person, press `Ctrl+Alt+M`, talk both
   ways for a minute, mark a moment (`Ctrl+Alt+Shift+M`), pause and resume once, then stop. Expect: the bar's two meters
   move; the meeting folder has `tracks\others.m4a`, `tracks\you.m4a` and `meeting.m4a` in sync (a clap lines up);
   the transcript says **You** and **Others** on the right lines; your voice coming back through the speakers isn't
   repeated as an Others line.
2. **One app's sound.** Settings › Meetings › Others' sound from: `Zoom.exe` (or Teams). Play music in a browser during
   the call. Expect only the call in `others.m4a`.
3. **Call detection.** With "Offer to record when a call starts" on, start a call. Expect "Record this meeting?"; when the
   call ends, the offer to stop.
4. **A Vietnamese recording.** Settings › Meetings › Transcript language: Tiếng Việt, record a short Vietnamese
   conversation (or Open audio to edit… with one). Expect the audio kept and the message that Windows has no Vietnamese
   recognizer on this PC (D15), shown once, nothing sent anywhere. Then "Transcribe again in" English on an English
   recording works.
5. **Meetings window.** Play, click a word to jump, select and Delete to cut, Clean up (fillers, repeats, pauses),
   Export edited audio (plain and enhanced), Save the recording as WAV and FLAC, Clean up the sound and Use the original
   sound. Listen: the cleaned-up sound is even, not pumping; cuts have no clicks.
6. **A real Boya Notra Neo over Bluetooth.**
   - On a PC with no recorder set up: Settings › Voice recorder › Set up. Recorder on, USB unplugged, Boya app closed.
     Expect it listed (closest first with the signal bars), Connect, then a test recording you make on the device
     arrives within seconds as a meeting, transcribed, with `recorder.ogg` next to `meeting.m4a`.
   - Opus: if the PC lacks the Web Media Extensions, expect the meeting to keep `recorder.ogg` and say what to install
     (try on a clean Windows install or a PC where they were removed).
   - Pause collecting (palette `neo`, or the tray): the Boya phone app can connect again. Resume: collecting continues.
   - Walk out of range for a minute and back: it reconnects by itself ("Not nearby · keeps trying" meanwhile).
   - A recording the Neo offers twice (power cycle before the Boya app syncs) is collected once.
   - Settings › Voice recorder › Recorder microphone 18 dB: the next recording is quieter; the recorder keeps it.
   - Palette "Record on Boya Notra Neo": its red light comes on; run it again to stop, the recording arrives.
   - Restart Ather Screenshot: collecting resumes by itself.
7. **Palette keys.** `Ctrl+Alt+K`: Tab / Shift+Tab and `Ctrl+1…5` switch tabs while the search is empty; typing searches
   all tabs; while a meeting records, Stop, Mark and Pause are on top of every tab; the recorder commands never are.
8. **One-click Connect.** With Claude Code or Cursor installed: Settings › AI agents › Connect. Expect "Allow AI agents"
   on, a `.ather-backup` beside the config, and the app lists `ather-screenshot` after its restart. Disconnect removes
   only that entry.

## Open questions for the owner

- **Vietnamese on Windows** (D15) needs an on-device speech engine shipped with the app (for example whisper.cpp and a
  model file): a third-party dependency, so not added.
- **Noise removal on Windows** (D22) needs an on-device model (for example RNNoise): also a dependency, not added.
- **Summaries on Windows** (D16) need a local model or a server; neither is allowed by the rules, so none.
