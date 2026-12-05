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
