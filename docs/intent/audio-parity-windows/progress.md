# Audio Parity (Windows): Progress

- Working under rev: 1
- Worker: one cloud session (Linux; Windows checked on CI)
- Current step: milestone 7 (formats)

## Acceptance

| Item | Verdict | Evidence |
| --- | --- | --- |
| M1 palette tabs | green | run 47527478801 |
| M2 meeting data | built, tests pass | run 47532057961 (`meeting_json_round_trips_with_the_mac`, store tests ok) |
| M3 recorder | fix pushed | run 47532057961 failed: dispatcher lost after another test stopped its own; fixed in e94ac9c |
| M4 transcription | fix pushed | same cause as M3 |
| M5 Meetings window | built, tests pass | run 47532057961 (`meetings_window_snapshots`, editor tests ok) |
| M6 audio gallery | pushed | 907663c; `audio_library_*` pass on Linux (52 checks) |

## Steps

- S1 (2026-12-05): branch `intent/audio-parity-windows` made from `origin/feature/boya-neo-recorder` (dee96aa). Read both
  handoffs, `Launcher.swift`, `LauncherTests.swift`, `Palette.swift`, and the Windows palette and command table.
- S2: M2 meeting.json contract, MeetingStore, settings rows.
- S3: M3 recorder (process loopback + mic, two tracks on one clock), M4 SAPI transcription.
- S4 (b8fdc26): M5 Meetings window, transcript editor, Open audio to edit. Self-test runner reports crashes per test.
- S5 (907663c): M6 audio gallery (pure `audio_library.cpp`, store labels, gallery grid, multi-select, batch rename).
- S6 (e94ac9c): a test's UI dispatcher now hands back to the previous one; that was why the recorder and transcription
  tests timed out on CI (their RunOnUi work was dropped), which also slowed the video-editor tests after them.
