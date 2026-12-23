# Audio Parity (Windows): Log

## L-1 (2026-12-05, rev 1, intent)

> Bring the Windows build of Ather Screenshot (C++20/Win32 in `src/`, `build.bat`, `test.bat`) to feature parity with
> the Mac app's newer features.
>
> Setup: 1. You start on `main`. Fetch and check out `origin/feature/boya-neo-recorder`. It holds the Mac reference code
> and the handoffs. 2. Create `intent/audio-parity-windows` from it and work only there.
>
> Your plan is `docs/HANDOFF-windows-audio-parity.md`. Read it fully first, then `docs/HANDOFF-windows-neo-recorder.md`
> (its milestone 9). Do the milestones in order: palette tabs, then meeting data, recorder, transcription, Meetings
> window and editing, audio gallery, formats, clean-up, Boya Notra Neo, agent tools, docs. The Swift in
> `macos/Sources/AtherScreenshot/` is the reference. Its tests in `macos/Tests/AtherScreenshotTests/` say what must
> hold; mirror them in the Windows self-tests. Keep records in `docs/intent/audio-parity-windows/` (prompt.md,
> DECISIONS.md, progress.md, log.md, findings.md), the way `docs/intent/meeting-recorder/` does.
>
> Verification: you can't run MSVC yourself. Pushing to `intent/**` runs `build.bat`, `test.bat` and the snapshots on
> GitHub's Windows runner. Push after each milestone and read the run with `gh`. A milestone is done only when that run
> is green and its tests are in. Commit at each milestone.
>
> Rules: One exe, no third-party dependencies (ask before any). Same settings keys and the same meeting
> folder/`meeting.json` contract as the Mac. `build.bat` stays warning-free. Don't change `src/version.h`, and don't
> publish, tag or release. Never push to `main` or merge anything. Never commit recordings.
>
> Done: every milestone is green on CI, and `findings.md` lists the hardware checks the owner must do by hand (mic plus
> loopback in a real call, a Vietnamese recording, a real Neo over Bluetooth, palette keys). Push the branch and report
> what's done, what was decided for the owner, and what's left.

Class: intent. The background said the owner wants parity written the Windows way, flagged that background Neo
collecting must never be pinned on every tab, and tests hardware by hand.
