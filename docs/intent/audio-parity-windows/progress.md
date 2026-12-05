# Audio Parity (Windows): Progress

- Working under rev: 1
- Worker: one cloud session (Linux; Windows checked on CI)
- Current step: milestone 9 (Boya Notra Neo)

## Acceptance

| Item | Verdict | Evidence |
| --- | --- | --- |
| M1 palette tabs | green | run 47527478801 |
| M2 meeting data | green | run 47533911410 (`meeting_json_round_trips_with_the_mac`, store tests) |
| M3 recorder | green | run 47533911410 (`meeting_recorder_records_two_tracks_on_one_timeline`) |
| M4 transcription | green | run 47533911410 (`meeting_transcribes_each_track_into_lines`) |
| M5 Meetings window | green | run 47533911410 (`meetings_window_snapshots`, editor tests) |
| M6 audio gallery | green | run 47533911410 (`audio_library_*`, gallery snapshot) |
| M7 formats | green | run 47533911410 (`audio_convert_*`) |
| M8 clean-up | green | run 47533911410 (`sound_cleanup_*`); 215 tests, 0 failed, no warnings |

## Steps

- S1 (2026-12-05): branch `intent/audio-parity-windows` made from `origin/feature/boya-neo-recorder` (dee96aa). Read both
  handoffs, `Launcher.swift`, `LauncherTests.swift`, `Palette.swift`, and the Windows palette and command table.
- S2: M2 meeting.json contract, MeetingStore, settings rows.
- S3: M3 recorder (process loopback + mic, two tracks on one clock), M4 SAPI transcription.
- S4 (b8fdc26): M5 Meetings window, transcript editor, Open audio to edit. Self-test runner reports crashes per test.
- S5 (907663c): M6 audio gallery (pure `audio_library.cpp`, store labels, gallery grid, multi-select, batch rename).
- S6 (e94ac9c): a test's UI dispatcher now hands back to the previous one; that was why the recorder and transcription
  tests timed out on CI (their RunOnUi work was dropped), which also slowed the video-editor tests after them.
- S7 (14f7d5a): M7 Save the recording as M4A/WAV/FLAC.
- S8 (630342a): M8 sound clean-up and enhanced export; also fixed M7's include order. Run 47533911410 green.
