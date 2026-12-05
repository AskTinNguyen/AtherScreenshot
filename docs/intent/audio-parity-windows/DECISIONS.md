# Audio Parity (Windows): Decisions Made on Your Behalf

Each entry says what I chose, why, and how to change it. The spec is [prompt.md](prompt.md).

## Palette (milestone 1)

**D1. Search matches word by word.**
- **What:** a query is split into words; every word must match the title (the fuzzy match Windows already had: runs and
  word starts score more), or the start of a word in the keywords, the hint or the tab's name. Scores add up; recently
  run commands get a small boost; pinned rows come first. A one-word query scores exactly as before.
- **Why:** the Mac's search is word by word, and "audio meeting" has to find Meetings through the tab name. The old
  Windows search joined the words into one string, which can't use the tab name.
- **Change it:** `PaletteModel::Score` in `src/palette_model.cpp`.

**D2. The recently run list is the palette's, kept in settings.ini.**
- **What:** `[Palette] PaletteMRU` holds the keys of the last 12 commands run from the palette, separated by `|`
  (command keys are the `[Hotkeys]` names, recent files are `recent:<file name>`). Commands run by a shortcut or the tray
  don't change it, as on the Mac (UserDefaults `PaletteMRU`).
- **Why:** the Recent tab and the opening tab follow what you picked in the palette; the old in-memory list of 5 ids was
  lost at every restart and couldn't name a file.
- **Change it:** `MainPaletteOptions` and `LoadPaletteMru` in `src/main.cpp`.

**D3. Ctrl+1…9 jump to a tab; Tab switches tabs only while the search is empty.**
- **Why:** with text typed, Tab keeps moving the selection as before, so nothing a Windows user relied on changed.

## Meeting data (milestone 2)

**D4. meeting.json is written the way the Mac writes it.**
- **What:** keys sorted, two-space indent, `"key" : value`, dates as `2026-12-05T05:56:00Z` (whole seconds: the Mac's
  `.iso8601` decoder rejects fractions and would fall back to "now"), ids as uppercase UUIDs, and every field of each
  marker, cut, output and summary (the Mac decodes those all-or-nothing, so a missing field would drop the whole list).
- **Unknown keys:** top-level keys this version doesn't know are kept and written back unchanged. Unknown keys *inside*
  a line, marker or cut are not kept: lines are rewritten by every transcription anyway, and the Mac has none today.
- **Change it:** `MeetingToJson` / `MeetingFromJson` in `src/meeting.cpp`.

**D5. Dates in exports are written one way, not the Windows locale's.**
- **What:** "5 Dec 2026, 14:03" in transcript.md and the text export; folder names `yyyy-MM-dd HH-mm <title>` in local
  time, as on the Mac. Folder names also replace `* ? " < > |` (not allowed on Windows) with `_`.
- **Why:** the files travel between a Mac and a PC; one readable format beats two locales.

**D6. The palette's Recent tab lists the 3 newest meetings.** Until the Meetings window lands (milestone 5) a meeting row
opens the meeting's folder.
