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

## Meeting recorder (milestone 3)

**D7. Meeting settings live in settings.ini under `[Meetings]`, with the Mac's key names.**
- **What:** `MeetingSystemAudio`, `MeetingMicrophone`, `MeetingApp`, `MeetingMicDevice`, `MeetingTranscribe`,
  `MeetingConsentShown`, `MeetingHUDOrigin`, with the Mac's defaults (both sources on, every app, the default microphone,
  transcribe on). `1`/`0` for on/off, as every other Windows setting.

**D8. "Others' sound from" holds an exe name on Windows (`Zoom.exe`), where the Mac holds a bundle id.**
- **Why:** Windows has no bundle ids; the exe name is what stays the same between runs. The setting isn't shared between
  machines, so the two spellings never meet.
- **How:** one app's sound is that process tree's (WASAPI process loopback, Windows 10 2004 and later: Zoom, Teams and
  browsers run several processes). Every app's sound is every process but this one, like the Mac's
  `excludesCurrentProcessAudio`, so toasts and playback in Ather never land in the meeting. On Windows older than 2004
  "all apps" falls back to the speakers' loopback (Ather's own sounds included) and one app's sound isn't offered.

**D9. A lost device is replaced, not dropped.** A disconnected microphone switches to the default one, as on the Mac.
When the speakers change (headphones plugged in), loopback follows the new default instead of stopping "others" (the
Mac stops them): on Windows that's the common case mid-call, not a failure.

**D10. The bar's position is stored as `{x, y}` in Windows screen pixels** (top-left corner). Same key as the Mac, its
own coordinates; a position no longer on any screen is ignored.

**D11. Marking a moment flashes the flag; it plays no sound.** The Mac plays a soft "Tink". The quieter choice: a sound
in the middle of a call is heard by you only, but it's still a distraction, and the bar already shows the count.

**D12. Two tracks on one clock.** Each track is padded with silence up to the recording clock every 10 ms (loopback sends
nothing at all while nobody talks), the same way screen recordings keep sound in step. Paused time is left out of both.

**D13. Calls are noticed from Windows' microphone privacy records.** The Mac asks Core Audio which processes read the
microphone; Windows keeps the same fact in `HKCU\…\CapabilityAccessManager\ConsentStore\microphone` (an app is using it
while its `LastUsedTimeStop` is 0). Polled every 3 s, as on the Mac; no sound is read. On by default (`MeetingDetect`),
like the Mac. Known apps by exe name (Zoom, Teams classic, Slack, Chrome, Edge…) and by package (new Teams, WhatsApp).

## Transcription (milestone 4)

**D14. Transcripts use Windows' own speech recognition (SAPI dictation) on this PC.** Nothing is sent anywhere, as on the
Mac, and nothing extra is installed. `MeetingLanguage` picks the recognizer by language; "Same as the system" uses
Windows' default recognizer. The transcript records `Windows speech recognition on this PC` as its engine.

**D15. Vietnamese (and any language without a Windows recognizer) fails with a clear message rather than falling back.**
- **Why:** Windows ships desktop dictation for a handful of languages (English, French, German, Spanish, Japanese,
  Chinese, …); there is no Vietnamese recognizer, and Windows' newer speech engine only listens to a live microphone, not
  to a file. Falling back to English would produce confident nonsense.
- **What the owner sees:** "Windows has no speech recognizer for Vietnamese on this PC, and meetings are never sent to a
  server. Pick another language…" kept on the meeting, shown once as a toast.
- **Owner decision needed:** transcribing Vietnamese on Windows needs an on-device engine shipped with the app (for
  example whisper.cpp with a model file). That is a third-party dependency, so it was not added. See findings.md.

**D16. No summaries on Windows.** The Mac's summary uses Apple Intelligence on the device; Windows has no local model the
app may use without a dependency, and sending meetings to a server is not allowed. The `MeetingSummarize` setting is not
shown on Windows; summaries the Mac wrote into a shared meeting.json are kept and shown.

## Audio gallery (milestone 6)

**D17. The gallery's view state uses the Mac's key names** (`AudioGallerySort`, `AudioGalleryOpen`), kept in the
Meetings window's own `meetings.ini [View]` beside its placement, not in settings.ini: they are window state, not
settings.

**D18. The Summary filter only shows when some meeting has a summary.** Windows writes none (D16), so the row would
always be empty; meetings summarized on a Mac still get it.

**D19. Clicking a tag pill in the header filters by that tag.** One click to "show me everything tagged client"; the tag
picker (T or "+ Tag") is where tags are added and removed.

## Formats (milestone 7)

**D20. "Save the recording as" lives in the Export menu**, as on the Mac: M4A, WAV, FLAC (only when Windows' FLAC
encoder and container can be created, checked once by writing a moment of silence), and the recorder's original when
there is one. WAV is written by the app itself (16-bit PCM, streamed), M4A through the AAC encoder already used for
recordings. The file is revealed in File Explorer when done.

**D21. A recorder's Opus original that Windows can't decode falls back to the meeting's own audio.** Windows only
decodes Opus with the optional Web Media Extensions; meeting.m4a is the same recording, so saving still works.

## Clean-up (milestone 8)

**D22. "Clean up the sound" on Windows has no noise removal.** The Mac's chain includes Apple's on-device voice
isolation; Windows has no offline voice-isolation API, and a model would be a third-party dependency. Windows runs the
rest of the Mac's chain (version 3): rebuilt clipped peaks, the recorder's start click muted, rumble filter and tone,
compressor, limiter, softened "s" sounds and breath pops, and one gain for speech near -18 dBFS with peaks below
-1 dBFS. So the menu says "Clean up the sound (even out levels, soften harsh sounds)" rather than promising noise
removal. Owner decision if noise removal matters on Windows: ship an on-device model (for example RNNoise, small and
BSD-licensed); see findings.md.

**D23. The chain is computed twice instead of buffered.** The Mac renders into a temporary float file, measures, then
applies one gain. Windows runs the same deterministic chain again for the second pass (and a third, quick pass for the
declip peak), so an hour-long meeting needs no gigabyte-sized temporary file.

**D24. The compressor and limiter are approximations of Apple's.** Apple's DynamicsProcessor (threshold -26 dB,
headroom 8 dB) and PeakLimiter have no published curves; Windows uses a 3:1 compressor above -26 dBFS with the same
attack and release, and a limiter at 0.95 with the Mac's 8 ms attack and 60 ms release. The final gain sets the level,
so the difference is in how dense loud passages sound, not in loudness.

**D25. `MeetingEnhance` is a setting** ("Enhance exported audio", on), as on the Mac, where it is the agent export's
default. The Export menu offers both "Edited audio, enhanced" and "Edited audio", as on the Mac.
