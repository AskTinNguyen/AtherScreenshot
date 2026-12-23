# Window Snapping: Progress

- Working under rev: 1
- Worker: the orchestrator session itself (the owner was away); a separate reviewer agent checked the diff
- PR: https://github.com/AskTinNguyen/AtherScreenshot/pull/29
- Current step: done (squash-merged as e1efbd5)
- Next step: none. Published as Mac build 0.0.2.17 (2026-12-15)

## Acceptance

| Item | Verdict | Evidence |
| --- | --- | --- |
| A1 | met | `WindowSnapTests.testNeighboursMeetExactly`, `testGapIsTheSameEverywhere`; live: all 15 positions, `proof/live-results.txt`, and with a gap of 8 in `proof/live-results-gap-8.txt` |
| A2 | met | `testTriggerAreas`; live: 10 drags with posted mouse events, `proof/live-1…5*.png` |
| A3 | met, next/previous display in part | Center, restore and "dragged away" live (`proof/live-6-dragged-away-old-size.png`). Moving between displays is checked by arithmetic only (`testCenterMoveAndInside`): this Mac has one display |
| A4 | met | 9 shortcuts pressed, green-button menu and run-by-name live; `testMenu`; `proof/ui-palette-windows.png`, `proof/live-10-green-button-pointing.png` |
| A5 | met | `testSavedAndReadBack`, `testAFileThatCantBeReadIsKept`, `testHandEditedFile`, `testDrawingAreas`; `proof/ui-layouts-*.png`. The file dialogs weren't clicked through |
| A6 | met | `testMagnetImport` (made-up file). The owner's setup, read only, into a temporary folder: 28 landscape layouts with their shortcuts and areas (not committed) |
| A7 | met | `testStates`; `proof/ui-layouts-paused.png`, `ui-layouts-needs-access.png`. Not tried with Magnet really running |
| A8 | met | `testAgentTools`; `arrange_window` by name and by rectangle live. Links go through the same question as every other command |
| A9 | met | `xcrun swift test`: "Executed 271 tests, with 35 tests skipped and 0 failures". `testDefaultShortcutsAreValidUniqueAndFree`: no default layout shortcut is one of the app's |

## Steps

- S1: baseline, Magnet's model read from its website and the installed copy; spec and decisions.
- S2: model, engine, editor, settings, menu, palette, command line, agent tools.
- S3: live check (`--snap-check`). Found and fixed: F-1, F-2, the old size coming back away from the pointer, and macOS's late
  second move when both tile.
- S4: an independent review found 10 issues, all fixed: a slow resize of a snapped window could count as a move; Magnet
  starting or quitting could go unnoticed; switching shortcut sets overwrote shortcuts the person had changed; Center Two
  Thirds snapped away from any edge; an agent naming one of two stacked windows could move the other; an unresponsive app
  could hold up a drag; Ather Screenshot's own windows didn't snap when dragged, fixed-size ones were stretched and closed
  ones kept their memory; ⌥ pressed just before letting go was ignored.
- S5: after the fixes, four live runs in a row: 62 passed, 0 failed (two with a gap of 8). With the agent checks added: 65
  passed, 0 failed.

- S6: two findings from the automated review on the pull request, both fixed with tests: thirds keep their layout when a window
  moves between a landscape and a portrait display (`testTheSameLayoutOnTheOtherOrientation`), and deleting every layout
  survives a restart (`testDeletingEveryLayoutStays`). `xcrun swift test`: 273 tests, 0 failures.

## Residual risk

- More than one display and a portrait display: arithmetic and pictures only.
- macOS's own edge tiling was exercised through ⌥-drags, not by turning the setting on.
- Windows that macOS won't let Accessibility move (some system dialogs) stay put, with a message.

## Release

`./build.sh publish` → "Published the Mac side of v0.0.2 (build 0.0.2.17)". Downloaded again from the release: macos 0.0.2.17,
size and sha256 f136c158…3b3960 match latest.json, the signature is valid, windows is still 0.0.2.16.
