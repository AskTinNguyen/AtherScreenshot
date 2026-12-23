# Audio Parity (Windows): Palette Tabs, Meetings, Audio Gallery and the Boya Notra Neo on Windows

- Rev: 1
- Status: active
- Area: Platform (Windows parts of App, Recording, Gallery)
- Owner: AskTinNguyen
- Skill: `none`
- Branch: `intent/audio-parity-windows` (from `feature/boya-neo-recorder`)
- Started: 2026-12-05

## Goal

Bring the Windows build (C++20, Win32, `src/`) to parity with the Mac's newer features, written the Windows way:

1. The command palette's tabs (Recent · Capture · Record · Audio · Prompts & AI) with pinned rows while something runs.
2. Meetings: record a call's sound (WASAPI loopback + microphone), transcribe it on the device, edit the audio by
   editing the text, clean it up and export it. Same `meeting.json` and folder contract as the Mac.
3. The audio gallery: every recording as a card you can tag, star, rename, filter and sort.
4. The Boya Notra Neo voice recorder over Bluetooth LE; its recordings become meetings.
5. The agent tools with the Mac's names and schemas, and one-click Connect for AI apps.

The plan is [HANDOFF-windows-audio-parity.md](../../HANDOFF-windows-audio-parity.md) (milestones 1–11) and
[HANDOFF-windows-neo-recorder.md](../../HANDOFF-windows-neo-recorder.md) (milestone 9). The Swift in
`macos/Sources/AtherScreenshot/` is the reference; its tests say what must hold.

## Rules

- One exe, no third-party dependencies (ask the owner before any). `build.bat` stays warning-free.
- Same settings keys and the same meeting folder / `meeting.json` contract as the Mac.
- `src/version.h` unchanged; nothing published, tagged or released; nothing pushed to `main`; no recordings committed.

## Verification

This session runs on Linux, so it can't run MSVC. Every milestone is pushed to this branch, where
`.github/workflows/check.yml` runs `build.bat`, `test.bat` and the snapshots on GitHub's Windows runner. A milestone is
done only when that run is green and its tests are in. Locally, the pure C++ parts (models, codecs, DSP) are also built
and tested with g++ and the Win32 code is syntax-checked with mingw-w64 before each push (see findings.md).

## Acceptance

| # | Milestone | Done when |
|---|---|---|
| A1 | Palette tabs | Tab tests pass; the snapshot shows the strip |
| A2 | Meeting data and store | A Mac `meeting.json` round-trips in meaning; unknown keys kept |
| A3 | Meeting recorder | Ctrl+Alt+M records both sources to the folder layout |
| A4 | Transcription | A recording gets `transcript.md` / `.json` with word times |
| A5 | Meetings window and editing | Cut words, remove fillers and pauses, export edited audio |
| A6 | Audio gallery | Filter, sort, tag, star and batch-rename tests pass |
| A7 | Formats | M4A, WAV (and FLAC if available) are written and read back |
| A8 | Clean-up | `clean.m4a` is written; "Use the original sound" switches back |
| A9 | Boya Notra Neo | Codec tests; BLE link, collector and setup; recordings become meetings |
| A10 | Agent tools and Connect | Same tool names and schemas as the Mac |
| A11 | README and RELEASE_NOTES | Each feature's "(Mac)" label gone or explained |
| A12 | Manual checks | findings.md lists the hardware checks the owner must do by hand |
