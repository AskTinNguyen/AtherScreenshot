# Handoff: Windows feature parity with the Mac (palette tabs, Meetings, audio gallery, voice recorder)

You're bringing the Mac app's newer features to the **Windows** build of Ather Screenshot: C++20 with Win32, GDI+, WIC,
Media Foundation and WinRT, in `src/`, built with `build.bat` and tested with `test.bat`. Write each feature the Windows
way; don't port the Swift line by line.

The Mac work is on branch `feature/boya-neo-recorder` (written 2026-12-05). The Mac is ahead on four things:

1. **Command palette tabs:** Recent · Capture · Record · Audio · Prompts & AI, with pinned rows while something records.
2. **Meetings:** record a call's sound, transcribe it on the device, edit the audio by editing the text, clean it up and
   export it.
3. **Audio gallery:** every recording as a card you can tag, star, rename, filter and sort.
4. **Boya Notra Neo voice recorder:** recordings come in over Bluetooth and become meetings. This one already has its own
   detailed handoff, [HANDOFF-windows-neo-recorder.md](HANDOFF-windows-neo-recorder.md); this document says where it
   fits.

## Ground rules

- **The Swift code is the reference.** Read it in `macos/Sources/AtherScreenshot/`. When this document and the Swift
  disagree, the Swift is right. Its tests (`macos/Tests/AtherScreenshotTests/`) say what has to hold; mirror them in
  `src/*_tests.cpp` / `test.bat`.
- **One exe, no third-party dependencies.** Ask the owner before adding any library (libopus, Whisper, an LLM runtime…).
- **Settings** go in `%APPDATA%\AtherScreenshot\settings.ini`, with the same key names as the Mac (`MeetingLanguage`,
  `RecorderAutoCollect`, `RecorderDeviceID`, …).
- **Same files on disk as the Mac.** A Meetings folder copied between a Mac and a PC must open on both (see "Data
  contract").
- **Keep `build.bat` warning-free.**
- **Don't change the version** (`src/version.h`), and don't publish, tag or release anything. Don't push to `main`.
- **Never commit the owner's recordings.**
- **Product philosophy:** hide controls until they're needed and give one good default instead of a set of options. When
  unsure, pick the quieter option.

## How to work

- **Branch:** `intent/audio-parity-windows`. Pushes to `intent/**` run the Windows build, self-tests and snapshots on
  GitHub's Windows runner (`.github/workflows/check.yml`). That's your only Windows machine, so push often and read the
  run's artifact.
- **Records:** keep `docs/intent/audio-parity-windows/` the way `docs/intent/meeting-recorder/` is kept:
  - `prompt.md`: the spec.
  - `DECISIONS.md`: every call you make for the owner, each with why and how to change it.
  - `progress.md` and `log.md`.
  - `findings.md`: what you checked and how.
- **What CI can't check:** Bluetooth, microphones and real speech can't be tested on the runner. Write those checks down
  in `findings.md` as a manual test list for the owner, and design the code so the logic underneath is unit-tested
  without hardware.
- **Order:** do the milestones in order. Each ends with tests and a green CI run. Commit at each milestone.

## Milestones

| # | Milestone | Mac reference | Done when |
|---|---|---|---|
| 1 | Palette tabs | `Launcher.swift`, `Palette.swift`, `LauncherTests.swift` | Tab tests pass; the snapshot shows the strip |
| 2 | Meeting data and store | `Meeting.swift`, `MeetingTests.swift` | A Mac `meeting.json` round-trips byte for byte in meaning |
| 3 | Meeting recorder | `MeetingRecorder.swift`, `MeetingHUD.swift`, `MeetingDetector.swift` | Ctrl+Alt+M records both sources to the folder layout |
| 4 | Transcription | `MeetingTranscribe.swift` | A recording gets `transcript.md` / `.json` with word times |
| 5 | Meetings window and text-based editing | `MeetingsWindow.swift`, `MeetingEdit.swift` | Cut words, remove fillers and pauses, export edited audio |
| 6 | Audio gallery | `AudioLibrary.swift`, `AudioGallery.swift`, `AudioLibraryTests.swift` | Filter, sort, tag, star and batch-rename tests pass |
| 7 | Save as other formats | `AudioConvert.swift` | M4A, WAV (and FLAC if available) play in Windows Media Player |
| 8 | Clean up the sound | `SoundCleanup.swift` | `clean.m4a` is written; "Use the original sound" switches back |
| 9 | Boya Notra Neo | [HANDOFF-windows-neo-recorder.md](HANDOFF-windows-neo-recorder.md) | Its milestones 0–6, with recordings becoming meetings |
| 10 | Agent tools and one-click Connect | `MeetingAgent.swift`, `Agent.swift`, `AgentClients.swift`, `AgentTests.swift` | Same tool names and schemas as the Mac |
| 11 | README and RELEASE_NOTES (Windows parts) | | Each feature's "(Mac)" label is gone or explained |

Milestone 1 doesn't depend on the others, so it's a good first green build.

## 1. Palette tabs

Windows has `src/palette.cpp` (542 lines). Give it the Mac's design: a model that decides everything, and a palette that
only draws it.

- **Tabs:** Recent · Capture · Record · Audio · Prompts & AI. App commands (Settings, updates, launch at startup, About,
  Quit) are on no tab; they're found by searching.
- **One table decides each command's tab and order.** See `Area.layout` in `Launcher.swift`. A test checks every command
  is placed exactly once.
- **Pinned rows** sit on top of every tab, only while something you started is running:
  - Stop and Pause, while a screen recording runs.
  - Record meeting (stop), Mark moment and Pause meeting, while a meeting records.
  - Start/stop recording on the Neo, while the Neo itself records.
  - When nothing runs, Stop/Pause recording and Mark/Pause meeting are hidden.
  - **Never pin background collecting from the Neo.** With auto-collect on, it runs all the time, so it would sit on
    every tab. The owner flagged this on the Mac; the fix and its test are in `Launcher.swift` and `LauncherTests.swift`.
- **Recent tab:** the last 6 commands run (search-only ones included, vanished ones skipped), then the 5 newest captures,
  then the 3 newest meetings. Until milestone 2 there are no meetings; leave that part out until then.
- **Opening tab:** the tab of the last thing run. With nothing run yet, Capture, never an empty Recent.
- **Search:** typing searches every item as one ranked list (same scoring as today, plus the tab's name). Pinned matches
  come first. Tabs with no match fade.
- **Keys:** Tab / Shift+Tab switch tabs when the search is empty; Ctrl+1…5 jump to a tab; clicking a tab works.
- **Opt-in:** other palettes (QuickPrompts, pickers) pass no tabs and keep today's behaviour, most recently used first.
- **Recent capture rows** need their own ids (`recent:<file name>`). The Mac had them all sharing `"recent"`, which broke
  ranking.

## 2. Meeting data contract

A meeting is a folder: `<captures folder>\Meetings\<yyyy-MM-dd HH-mm> <title>\`.

| File | What it is |
|---|---|
| `meeting.json` | The source of truth. Keys: `format, id, title, created, duration, app, hasOthers, hasYou, micName, markers, lines, notes, summary, transcript, transcriptError, transcriptEngine, language, summaryError, cuts, names, outputs, imported, cleanSound, cleanVersion, tags, rating` |
| `meeting.m4a` | Both sources mixed (the file people share) |
| `tracks\others.m4a`, `tracks\you.m4a` | Each source on its own |
| `transcript.md`, `transcript.json` | Notes for people, and word-by-word for AI agents |
| `edited.m4a`, `edited.md` | After an edit is exported |
| `clean.m4a` | The cleaned-up sound (milestone 8) |
| `recorder.ogg` | A voice recorder's original bytes (milestone 9) |

- **Exact field types:** see `Meeting.swift`.
- **Dates:** ISO 8601.
- **Unknown keys:** keep any key you don't know when you rewrite the file.
- **Ratings:** `rating` is 0–5 and is clamped when read.
- **Tags:** `tags` is a list of strings compared without case. A tag already used elsewhere keeps the spelling it has
  there.
- **Voice recorder recordings:** whether a meeting came from the recorder isn't saved. It's worked out when the folder is
  read: the folder holds `recorder.ogg`.
- **While recording:** use a hidden `.recording-<id>` folder, renamed only once saved.
- **Renaming:** renaming a meeting renames its folder, unless the folder is in use (being mixed, cleaned or collected).
  In that case only the title changes. See `MeetingStore.useFolder` and `rename`.
- **Deleting:** moves the folder to the Recycle Bin.

## 3. Recorder

- **Others:** WASAPI loopback, from all apps or one app (Settings › Meetings). Windows 10 2004+ supports per-process
  loopback (`AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK`).
- **You:** WASAPI capture from the chosen microphone.
- **Echo:** a line the microphone only picked up from the speakers is dropped as echo (see `MeetingTranscribe.swift`).
- **Keys:** Ctrl+Alt+M starts and stops; Ctrl+Alt+Shift+M marks a moment. The CLI names are `meeting`, `mark` and
  `meetings`.
- **Floating bar:** a level meter per source, Mark (with a count), Pause, Stop and Discard (Discard asks first). It
  remembers its position and is left out of captures (`WDA_EXCLUDEFROMCAPTURE`).
- **Call detection:** when a call app starts using the microphone, offer to record. Mac: `MeetingDetector.swift`. On
  Windows, the CapabilityAccessManager registry keys show which apps use the mic. If that's unreliable, note it in
  DECISIONS and skip the offer.

## 4. Transcription

- **Engine:** on-device only. Windows has `Windows.Media.SpeechRecognition` (already used for video auto-captions in
  `src/videoedit*`). Check what it gives for long files and word timing. Write down what you chose and its limits.
- **Languages:** the language comes from `MeetingLanguage` (default: the system language). It never translates.
  - **Vietnamese must work.** On the Mac, Apple's long-form recognizer has no Vietnamese, so it falls back to the
    dictation model. Check which Windows speech languages are installable and what happens when one is missing: say what
    to install, don't fail silently.
- **Transcribe again in:** redoes one recording in another language without changing the setting. The agent tool
  `transcribe_meeting` takes a `language` too.
- **Speakers:** "You" (microphone) and "Others" (system audio). They can be renamed per meeting.
- **Summary:** the Mac uses Apple's on-device model. Windows has nothing equivalent on every PC; Windows AI APIs (Phi
  Silica) exist only on Copilot+ PCs. Show the summary only where a local model is available; otherwise hide it. Never
  send audio or text to a server.

## 5. Meetings window and text-based editing

- **Layout:** sidebar list (search, filters, sort) and a detail pane. The detail pane shows the waveform with cuts and
  markers, the player (±15 s, 0.75–2×), the transcript, the summary and notes.
- **Editing by text:** select words to cut them. Remove filler words and long pauses. Export the audio and notes with the
  cuts left out and re-timed (Markdown, text, SRT or JSON).
- **The Mac crash to avoid:** a view read a shared word array by an index that was stale after switching meetings. Draw
  from the meeting you're showing, not from an index into a list that can change (`WordChip` fix in
  `MeetingsWindow.swift`).

## 6. Audio gallery

Port `AudioLibrary.swift` as pure, unit-tested C++. Then draw it.

- **Filter:**
  - text
  - tags (must have all of them)
  - untagged
  - at least N stars
  - source: recorded meetings, voice recorder, opened files
  - date: today, last 7 days, last 30 days, last 12 months
  - length: under 5 min, 5–30 min, over 30 min
  - has a transcript, summary, edits or cleaned-up sound
  - Each filter that's set shows as a chip under the search field, with a way to clear it.
- **Sort:** newest, oldest, title (A–Z), longest, shortest, most stars.
- **Actions:**
  - Star toggles: it gives 1 star unless all are starred, then clears.
  - Rate 0–5, add tags, remove a tag.
  - Rename or delete a tag everywhere.
  - Batch rename from a template: `{n}` (zero-padded to the batch size), `{name}`, `{date}` (yyyy-MM-dd), `{length}`
    (12m, 1h 05m).
- **Grid:** cards with the waveform, length, stars and tags. The tag row always takes its space so cards line up.
- **Selection:** Ctrl- and Shift-click select several. Right-click, or 0–5, T, Enter and Delete, act on all of them.
- **Sidebar list:** it follows the same filters and sort.

## 7–8. Formats and clean-up

- **Formats:** M4A (AAC) and WAV through Media Foundation's Sink Writer, and FLAC only if its encoder MFT can be created.
  No MP3 and no AIFF.
- **Saving safely** (from `AudioConvert.swift`):
  - Never overwrite a file the meeting uses (`meeting.m4a`, `clean.m4a`, `edited.m4a`, `recorder.ogg`,
    `meeting.json`, …). Add " (saved)" on a clash instead.
  - Refuse when the source and destination are the same file.
  - Write to a temporary name, then replace.
- **Clean up the sound:** rebuild clipped peaks, mute a recorder's start click, soften "s" sounds and breath pops, filter
  rumble, even out levels and reach podcast loudness (peaks below −1 dB). See `SoundCleanup.swift` for the stages and
  numbers.
  - **Noise removal:** the Mac uses Apple's voice isolation. Windows has no offline voice-isolation API, so ship the
    other stages and note the gap in DECISIONS.
  - **Output:** write `clean.m4a` and set `cleanSound`. Playback, transcription and export then use it; "Use the
    original sound" switches back.

## 9. Boya Notra Neo

Follow [HANDOFF-windows-neo-recorder.md](HANDOFF-windows-neo-recorder.md). Since Meetings now comes first (milestones
2–5), do its phase A and phase B together: each collected recording becomes a meeting and is transcribed. New recordings
get "Clean up the sound" automatically unless it's turned off.

## 10. Agent tools

Use the same names and argument schemas as `MeetingAgent.swift`, in the order its tests pin:

- `start_meeting_recording`, `stop_meeting_recording`, `add_meeting_marker`
- `list_meetings`, with filters (tags, min_stars, source, since) and sort
- `get_meeting`
- `organize_meeting`: rename, star, add/remove tags, rename/delete a tag, for one id or many
  - It needs exact ids, or an exact title only one recording has. It never falls back to "the latest".
- `edit_meeting`, `export_meeting`, `transcribe_meeting` (with `language`), `import_audio`
- `save_meeting_audio`, `clean_up_sound`
- `recorder_status`, `record_on_recorder`, `collect_from_recorder`

Add them to the agent instructions text, as `Agent.swift` does.

## When you're done

Every milestone is green on CI, and `docs/intent/audio-parity-windows/findings.md` lists the manual checks for the owner:

- mic plus loopback in a real call
- a Vietnamese recording
- Bluetooth with a real Neo
- palette keys

Leave the branch for the owner to review. Don't merge it.
