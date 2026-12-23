<h1 align="center">AtherScreenshot</h1>

<p align="center">
  <b>Capture. Mark up. Find. Edit video.</b><br>
  A tiny, native screenshot and screen-recording app for <b>macOS</b> and <b>Windows</b>.<br>
  No sign-in, no bloat, no dependencies.
</p>

<p align="center">
  <a href="#download">Download</a> ·
  <a href="#features">Features</a> ·
  <a href="#default-shortcuts">Shortcuts</a> ·
  <a href="#guide">Guide</a> ·
  <a href="#build-from-source">Build</a> ·
  <a href="macos/README.md">macOS docs</a>
</p>

<p align="center">
  <a href="marketing/AtherScreenshot-hype.mp4"><img src="marketing/hype-preview.gif" alt="AtherScreenshot in 60 seconds" width="720"></a>
  <br>
  <a href="marketing/AtherScreenshot-hype.mp4"><b>▶ Watch the 60-second video (with sound)</b></a>
</p>

## Download

Version **0.0.2** for macOS and Windows. Both update themselves from inside the app. [What's new in 0.0.2](RELEASE_NOTES.md): updates from inside the app, your game controller in recordings, editing any picture or video, and joining videos into one.

| Platform | Download | Size | Requirements |
|---|---|---|---|
| **macOS** | [**AtherScreenshot-0.0.2-macOS.dmg**](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/AtherScreenshot-0.0.2-macOS.dmg) | 4.0 MB | macOS 14+, Apple silicon and Intel |
| **Windows** | [**AtherScreenshot-Setup-0.0.2.exe**](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/AtherScreenshot-Setup-0.0.2.exe) | 2.8 MB | Windows 10/11, x64 |
| Windows (portable) | [AtherScreenshot-0.0.2-portable.zip](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/AtherScreenshot-0.0.2-portable.zip) | 1.3 MB | Windows 10/11, x64, no install |

Checksums: [macOS](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/SHA256SUMS-macOS.txt) · [Windows](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/SHA256SUMS.txt) · All files are on the [v0.0.2 release page](https://github.com/AskTinNguyen/AtherScreenshot/releases/tag/v0.0.2); earlier ones on [v0.0.1](https://github.com/AskTinNguyen/AtherScreenshot/releases/tag/v0.0.1).

**First launch.** The builds aren't signed yet, so your OS asks once:

| | What to do |
|---|---|
| **macOS** | Drag the app to Applications and open it once. Then go to System Settings › Privacy & Security › **Open Anyway**. Allow Screen Recording when asked. |
| **Windows** | When SmartScreen says "Windows protected your PC", click **More info › Run anyway**, then **INSTALL**. Installing is per-user and needs no admin. See [INSTALL.md](INSTALL.md). |

## Features

| | |
|---|---|
| 📸 **Capture** | Region, window, full screen, scrolling pages, delay timer, screen ruler, color picker, OCR text, and auto-redaction of emails, keys and card numbers |
| ✏️ **Annotate** | Arrows, shapes, text, steps, highlighter, blur and pixelate, spotlight, magnifier, crop and styled export |
| 🎞️ **Capture tray** | Keep capturing into one editor: a strip of thumbnails along its bottom, each picture with its own notes and undo, and the ones you tick saved together |
| 🧩 **Compose** | Drop screenshots into screenshots, extend the canvas for notes, and make collages in one key |
| 🎥 **Record** | MP4 with system audio and mic, or GIF; follows a window; shows clicks, keystrokes and your game controller |
| 🎬 **Edit video** | Trim, crop, speed, join several videos, auto captions, callouts, emoji, blur, zoom and title cards, with animations (fade, pop, slide, typewriter); any video, not just your recordings |
| 🎙️ **Meetings** | Record a call's sound (Zoom, Meet, Teams, Slack…): everyone else and you on separate tracks. A transcript that says who spoke, marked moments, and (on the Mac) a summary with action items, all made on your computer. Edit the audio by editing the text: cut words, remove filler words and long pauses, export clean audio and notes. A Boya Notra Neo voice recorder's recordings arrive as meetings over Bluetooth ([how](#meetings)) |
| 🐞 **Bug reports** | On Windows, say "bug", describe the bug, say "done". On Mac, use "bug start" and "bug stop". You get one folder with the screenshot and what you said on it, a clip of the recording, your narration and the game's logs. Windows shows live voice status and a persistent **BUG STARTED** badge ([how](#bug-reports)) |
| 🔍 **Review video** | Step 60 fps recordings frame by frame, leave notes on exact frames, and save a review video with the notes in it for another team (Windows) |
| 📋 **Copy a clip** | Mark part of a video and press `Ctrl+C` (`⌘C`): it's saved as an MP4 and put on the clipboard, ready to paste into Slack. Or copy the frame on screen as a picture |
| 🗂️ **Gallery** | Tags, collections, smart folders, ratings, duplicates, find similar, version stacks and before/after compare |
| 🔎 **Smart search** | Suggested tags, related-word search ("graph" finds charts), dates ("last week") and text inside images |
| ☁️ **Share** | Copy to clipboard, pin to screen, optional upload (Imgur, custom endpoint or S3), and compress a video or picture to under 8, 25 or 50 MB (or any size) for chat apps and email |
| 🪟 **Window layouts** | On the Mac: drag a window to an edge or corner, press a shortcut or pick from a menu, and it takes a half, third, quarter or any area you draw. Imports your Magnet setup ([how](#window-layouts-mac)) |
| 💬 **QuickPrompts** | Type a short trigger and Space in any app, e.g. `doitforme`, and it becomes your saved prompt or phrase; or pick one from a list with `Ctrl+Alt+Space` (`⌃⌥P` on the Mac). Team starters built in, team prompts from a shared file, your last screenshot pasted along when you want ([how](#quickprompts)) |
| ⌨️ **Automate** | Command palette, rebindable shortcuts, command line and `atherscreenshot://` links |
| 🤖 **AI agents** | Claude Code, Codex and other MCP clients can take screenshots, record gameplay with markers, review videos frame by frame and search the gallery ([setup](#ai-agents-mcp)) |

OCR, tags and search run on your computer. Upload is off until you set it up. Auto captions are transcribed on the device too; on a Mac without on-device speech recognition, macOS uses Apple's servers.

## Default shortcuts

| Action | macOS | Windows |
|---|---|---|
| Command palette (every command) | `⌃⌥K` | `Ctrl+Alt+K` |
| Capture region | `⌃⌥4` | `PrintScreen` |
| Capture all displays / current display | `⌃⌥3` / `⌃⌥⇧3` | `Ctrl+PrintScreen` / `Ctrl+Shift+PrintScreen` |
| Capture active window | `⌃⌥W` | `Alt+PrintScreen` |
| Capture and annotate | `⌃⌥E` | `Ctrl+Alt+E` |
| Scrolling capture | `⌃⌥S` | `Ctrl+Alt+S` |
| Capture and upload | `⌃⌥U` | `Ctrl+Alt+U` |
| Capture gallery | `⌃⌥H` | `Ctrl+Alt+H` |
| Record MP4 / GIF (press again to stop) | `⌃⌥5` / `⌃⌥G` | `Shift+PrintScreen` / `Ctrl+Alt+PrintScreen` |
| Bug report: start / stop | `⌃⌥B` | `Ctrl+Alt+B` |
| Record meeting audio: start / stop / mark a moment | `⌃⌥M` / `⌃⌥⇧M` | `Ctrl+Alt+M` / `Ctrl+Alt+Shift+M` |
| Insert a QuickPrompt (pick from the list) | `⌃⌥P` | `Ctrl+Alt+Space` |
| Window: left / right / up / down half | `⌃⌥←` `⌃⌥→` `⌃⌥↑` `⌃⌥↓` | (Windows Snap) |
| Window: maximize / center / restore | `⌃⌥↩` / `⌃⌥C` / `⌃⌥⌫` | (Windows Snap) |

macOS reserves `⌘⇧3/4/5`, so the Mac defaults use `⌃⌥`. In the gallery and editors, `Ctrl` on Windows replaces `⌘` on the Mac.

Everything is configurable in the **Settings** window (palette → "Settings", or the tray menu):
- **Searchable:** type to filter the settings.
- **Saved instantly:** every change applies right away, no restart.
- **Reset:** right-click any setting to reset it.
- **Shortcuts:** click a shortcut field and press the keys (Esc cancels, Backspace clears). A shortcut already used by another command moves over to the new one. A shortcut taken by another app or Windows shows a warning on its row.

Values are stored in `%APPDATA%\AtherScreenshot\settings.ini` on Windows, and in UserDefaults (`com.ather.screenshot`) under the same key names on the Mac.

## Guide

This guide describes the Windows app. The Mac app works the same way; its docs and permissions are in [macos/README.md](macos/README.md), and the differences are listed under [Platform differences](#platform-differences).

### Capturing

- **Region selector:** click snaps to the window or monitor under the cursor, drag selects a region, `Space` takes the monitor, `Ctrl+A` takes everything, arrows nudge 1 px (`Shift` = 10 px), `Esc` or right-click cancels.
- **Scrolling capture:** select the scrollable area. The app scrolls it with the mouse wheel and stitches the frames, keeping sticky headers and footers only once. It stops at the end, on `Esc`, or after `[Scrolling] MaxFrames`.
- **Screen ruler:** drag to measure W × H, length and angle (`Shift` snaps). Drag again for a new measurement; `C` copies it.
- **Auto-redact:** "Capture region with auto-redact", or `AutoRedact=1` for every capture. It runs OCR and pixelates emails, IPs, API keys/tokens/JWTs, card numbers (Luhn-checked) and phone numbers. It can only redact what Windows OCR reads; it skipped a line of repeated `1111` digits in testing, so check important redactions.
- **File names:** `FileNameTemplate` with `{yyyy} {MM} {dd} {HH} {mm} {ss} {ms} {app} {window} {w} {h}`. `AskForName=1` prompts after each capture; "Rename last capture…" renames afterwards.

### Annotation editor

Open it with `Ctrl+Alt+E`, by clicking the capture toast, from the gallery, from a pin's menu, with "Open a picture or video to edit…", or with `AtherScreenshot.exe edit <file>`. Pictures and videos from anywhere work too: the installer adds Ather Screenshot to Explorer's "Open with" and an "Edit with Ather Screenshot" item to the right-click menu (videos open in the video editor). Edits are saved as new files in your captures; the original is never changed.

| Key | Tool |
|---|---|
| `V` | Select: drag to move, `Delete` removes, `Ctrl+D` duplicates |
| `A` `L` `R` `E` `P` | Arrow, line, rectangle, ellipse, pen (`Shift` snaps) |
| `H` `T` `N` | Highlighter, text, step numbers |
| `B` `X` | Blur, pixelate |
| `S` | Spotlight: dims everything outside the areas you drag |
| `M` | Magnifier: drag from a detail to where the 2× bubble goes |
| `C` | Crop |
| `K` | Canvas: add space around the screenshot |
| `I` | Insert image |
| `1`–`8`, `[` `]`, wheel | Color, size |

Other shortcuts:
- `Ctrl+Z`/`Ctrl+Y` undo/redo, `Ctrl+C` copy, `Ctrl+S` save, `Ctrl+P` pin, `Enter` Done (copy + save + close).
- `Ctrl+R` auto-redact (adds editable pixelate boxes).
- `Ctrl+E` styled export: gradient backdrop, padding, rounded corners and a shadow.
- `Ctrl+Shift+C` / `Ctrl+Shift+V` copy or paste annotations between editors.
- `Ctrl+Tab` / `Ctrl+Shift+Tab` (or `Ctrl+PageDown` / `Ctrl+PageUp`) go to the next or previous picture of a capture tray.
- `Ctrl+K` lists every editor command.

#### Capture tray

Take many screenshots without saving each one: they collect in one editor, in a strip of thumbnails along its bottom edge.
- **Which captures join:** Capture and annotate (`Ctrl+Alt+E`), and every capture when After capture is "Open in editor". To collect every capture, set Settings › Capture › After capture to **Open in editor**. With an editor open, the next capture joins it instead of opening a new window, and becomes the picture you're editing.
- **What doesn't join:** a picture opened from the gallery, from Explorer or from the capture notification opens in its own window. So does a collage, and so do recordings.
- **The strip:** it shows from two pictures on. Click a thumbnail to open that picture; the one you're editing has a lime outline. The wheel scrolls the strip when it's full.
- **Each picture keeps its own notes:** annotations, step numbers, crop, added space, undo and redo all stay with their picture. Tool, color and size stay with the window.
- **Ticks:** new captures come ticked. Untick the pictures you don't want to keep.
- **Marks:** a white dot means the picture has changes that aren't saved. "✓ Saved" means it's in your captures folder. × removes a picture (it asks first if the picture has changes).
- **Save selected (n):** saves every ticked picture that isn't saved yet, each as its own PNG in your captures folder, with its notes. They join the gallery with the app and window they came from. `Ctrl+S`, `Ctrl+C`, `Ctrl+P` and styled export still act on the picture you're editing.
- **Done (`Enter`):** saves the ticked pictures, copies the current one and closes. It asks first if a picture that isn't ticked would be lost.
- **Closing:** closing the window with pictures that aren't saved asks first: **Save selected and close**, **Close without saving** or **Cancel**.
- **Limits:** a tray holds up to 100 pictures. The next capture opens a new window. Pictures in a tray aren't kept after you quit, so save the ones you want.
- **Turning it off:** turn off Settings › Capture › **Collect captures in one editor** (`[Editor] Tray=0`) to get one window per capture again.

#### Editor extras

- **Insert image (I):** drop a screenshot from the gallery or Explorer onto the editor, paste one with `Ctrl+V`, or press I to pick from recent captures.
  - It becomes a layer: drag to move, drag a corner to resize (`Shift` for free resize), and `Ctrl+]` / `Ctrl+[` to bring it forward or send it back.
  - Right-click it for rounded corners, shadow, border, opacity and actual size.
  - Blur and pixelate apply to layers too. Everything is flattened when you save.
- **Canvas (K):** drag any edge to add space around the screenshot (`Alt` moves both sides), or use Space below, Space right and Even margin.
  - The space is filled with the screenshot's edge color, white, black or transparent (saved as a 32-bit PNG).
  - Text wraps at the canvas edge, so notes in the margin stay on the image.
- **Collage (`Ctrl+G` in the gallery):** select two or more screenshots and press Collage.
  - Choose a layout (auto, grid, row, column, feature), gap, margin, background, corners, shadow and size (fit, 1920 px wide, square).
  - Drag one screenshot onto another to swap them; everything else in the editor works on top.
- **Saved results join the gallery:**
  - Edits are tagged "edited" and keep the original's metadata.
  - Collages are tagged "collage" and keep the tags and collections their screenshots share.
  - Both list the screenshots they include.

### Recording

Select a region, or use "Record a window", which follows one window wherever it moves, even when it's covered. A 3-2-1 countdown runs first (click it to cancel). The control bar has Pause/Resume, Stop and Discard. The bar, frame and countdown never appear in the video.

- **Capture:** frames come from Windows.Graphics.Capture (GPU), falling back to GDI for regions that span monitors or when `GpuCapture=0`.
- **MP4:** H.264 with the hardware encoder when available, plus AAC audio of the system sound (`RecordSystemAudio`) and/or the microphone (`RecordMicrophone`), mixed and kept in sync. Pauses are cut out.
- **GIF:** per-frame palettes; identical frames are merged.
- **Click and keystroke overlay:** click ripples (`ShowClicks`) and a keystroke pill (`ShowKeys`, off by default because it would show anything you type, including passwords).
- **Game controller overlay:** with "Show game controller" on (`ShowGamepad`), a connected Xbox-style (XInput) controller is drawn in a corner of the video, like OBS's Input Overlay: a white controller whose sticks move, triggers fill and buttons light up as you use them. Pick the corner with `GamepadCorner` and how visible it is with "Controller opacity" (`GamepadOpacity`, 10–100%). Enable it before starting the recording. With several controllers, the overlay follows deliberate activity instead of staying on an idle first controller. Brief button and trigger presses remain visible for at least 120 ms, so the highlight is readable; its visual duration is not precise release-time telemetry. Nothing is drawn while no controller is connected. PlayStation controllers show up when Steam Input or DS4Windows presents them as XInput.
- When a recording finishes, the file is copied to the clipboard so you can paste it into chats.

### Meetings

Record a meeting's sound, then read, clean up and share it. Everything happens on your computer: nothing is uploaded.
This section describes the Mac; [On Windows](#meetings-on-windows) below lists what differs there.

- **Record:** press `⌃⌥M` during a call (or "Record meeting audio" in the menu bar or palette), and again to stop.
  - **Others:** what the call plays (system audio), from all apps or only one (Settings › Meetings › Others' sound from).
  - **You:** your microphone, any input you pick.
  - **The bar:** a small floating bar shows the time and a level meter for each source, with Mark (`⌃⌥⇧M`), Pause, Stop and Discard. It never appears in screenshots or recordings.
  - **Calls:** when Zoom, Teams, Slack, FaceTime, Webex, Discord or a browser starts using the microphone, a notification offers to record (Settings › Meetings › Offer to record when a call starts). When the call ends, it offers to stop.
  - **Consent:** let people know you're recording; many places require it.
- **What you get** (`<captures>/Meetings/<date time> <title>/`):
  - `meeting.m4a`: both sources mixed, to share.
  - `tracks/others.m4a` and `tracks/you.m4a`: one source each.
  - `transcript.md`: notes with the summary, action items, marked moments and the transcript.
  - `transcript.json`: the same for AI agents, word by word.
- **Transcript:** made on the Mac after you stop (macOS 26+: Apple's long-form speech recognizer, or its dictation model for languages the long-form one doesn't have, such as Vietnamese; earlier: on-device recognition). It's in the language set in Settings › Meetings › Transcript language (your Mac's language by default); it doesn't translate. To redo one recording in another language: ⋯ › Transcribe again in. Each line says who spoke: **You** (microphone) or **Others** (system audio); rename either per meeting. A line your microphone only picked up from the speakers is dropped as echo.
- **Summary** (Apple Intelligence, macOS 26+): a summary, key points, decisions and action items, written by the on-device model. **Create** writes a follow-up email, show notes, key quotes or highlights.
- **Meetings window** (menu bar › Meetings…): every meeting, searchable through titles, tags, notes and transcripts, filtered and sorted like the audio gallery (below). The selected one shows its waveform with cuts and markers (click to jump), the player (±15 s, 0.75–2×), the transcript, the summary and your notes.
- **Edit the audio by editing the text:**
  - Click a word to play from it, ⇧-click to select a stretch, and `⌫` cuts it (struck through); `⌫` on cut words brings them back. `⌘Z` undoes.
  - **Clean up:** remove filler words (um, uh…), repeated words ("the the") and long pauses (over 1 s become 0.4 s).
  - **Trim:** cut the start or end at the playhead.
  - **Play the edit:** the player skips what you cut, so you hear the result. The recordings themselves are never changed.
- **Export:**
  - **Edited audio:** `edited.m4a`, joined with short fades. **Enhance** adds a rumble filter, gentle compression and even loudness.
  - **Transcript:** Markdown, text, SRT or JSON, with the cuts left out and re-timed, or in full.
- **Audio gallery** (Meetings sidebar › Audio gallery): every recording as a card with its waveform, length, stars and tags.
  - **Label and star:** right-click › Add tags… (or `T`), Rate (or `0`–`5`), Star. Tags and stars are saved in each meeting's `meeting.json`, so they move with its folder. Rename or delete a tag everywhere from the filter panel.
  - **Rename:** one recording (also renames its folder), or several at once with a template: `{n}` number, `{name}` current title, `{date}`, `{length}`.
  - **Filter and sort:** the filter button by the search field narrows to stars, tags (all of them), untagged, source (recorded meetings, voice recorder, opened files), date, length, transcript, summary, edits or cleaned-up sound; the arrows sort by date, title, length or stars. The sidebar list follows the same filters.
  - **Several at once:** ⌘-click and ⇧-click select several, in the list or the gallery; right-click (or the gallery's toolbar) tags, rates, renames, shows in Finder or moves them all to the Trash. Double-click or `↩` opens one.
- **Any audio:** "Open audio to edit…", or drop a file on the Meetings window: podcasts, voice memos or a video's sound get the same transcript, clean-up and export.
- **Save the recording as:** Export › Whole recording as M4A, WAV (for audio editors), FLAC (lossless) or, for a voice recorder's meeting, its original `.ogg` file. MP3 isn't offered: macOS has no MP3 encoder.
- **Clean up the sound:** Clean up › **Clean up the sound** rebuilds peaks the recorder cut off (clipping), mutes a recorder's start click, softens harsh "s" sounds and breath pops, removes background noise and room sound with Apple's on-device voice isolation, filters rumble, evens out levels and brings speech to an even, podcast-like loudness (peaks stay below −1 dB). It's saved as `clean.m4a` next to the recording, which is then played, transcribed and exported. **Use the original sound** switches back; the original is never changed. Voice isolation needs macOS 13 or later (the higher-quality model, macOS 15); it can't add back detail a recording never had, such as the high frequencies the Neo's low bitrate leaves out.
- **Voice recorder (Boya Notra Neo):** its recordings come in over Bluetooth and become meetings, transcribed like any other.
  - **Set up once per Mac:** Meetings sidebar › **Connect a voice recorder…** (or Settings › Meetings, or "Collect recordings from Boya Notra Neo" in the palette). Turn the recorder on, unplug its USB cable (on USB it switches Bluetooth off) and close the Boya app on your phone (the Neo talks to one device at a time). The Mac lists every Neo it finds, closest first, so in an office you pick yours (hold it next to the Mac); a short test recording proves it works.
  - **Only yours:** the Mac remembers that one recorder and leaves other Neos alone. Each Mac sets up its own.
  - **Then:** while Ather Screenshot runs, each recording you stop on the Neo lands in Meetings within seconds. The original file is kept next to it as `recorder.ogg`. A recording the Neo offers again isn't collected twice.
  - **Cleaner sound:** new recordings get **Clean up the sound** automatically (turn it off in Settings › Meetings).
  - **Mic level:** if your voice sounds crunchy (clipped), lower the recorder's microphone from 24 dB to 18 dB in Settings › Meetings or the sidebar card's menu; it's set on the recorder itself, so it fixes new recordings at the source. When a recording clips, Ather Screenshot offers this once.
  - **Control it from the Mac:** the sidebar card's menu (or "Boya Notra Neo: start / stop recording on it" in the palette) starts and stops a recording on the Neo; its red light shows it's recording, and the recording lands in Meetings when it stops. Some firmware doesn't keep recordings started over Bluetooth: if nothing arrives, the app says so, and the Record button on the device always works. Settings › Meetings also turns the Neo's own noise reduction on or off (best left off with Clean up the sound) and shows its mic level, battery and free space.
  - **The sidebar card** shows what it's doing; its switch pauses collecting so the Boya app can connect again, and its menu checks now, sets up another recorder or forgets this one.
  - **Limits of the device:** over Bluetooth the Neo hands over only new recordings that the Boya app hasn't synced; older ones come from the Boya app (Share › Export) through "Open audio to edit…". Its USB-C port carries no files.
- **AI agents:** `start_meeting_recording`, `stop_meeting_recording`, `add_meeting_marker`, `list_meetings` (filters: tags, stars, source, date; sorting), `get_meeting`, `organize_meeting` (rename, star, tag, one or many), `edit_meeting`, `export_meeting`, `transcribe_meeting`, `import_audio`, `save_meeting_audio`, `clean_up_sound`, `recorder_status`, `record_on_recorder` and `collect_from_recorder` (see [AI agents](#ai-agents-mcp)).

#### Meetings on Windows

The same meetings, folders and `meeting.json` as on the Mac (a meeting folder copied between them opens on both), with these differences:

- **Shortcuts and menus:** `Ctrl+Alt+M` starts and stops, `Ctrl+Alt+Shift+M` marks a moment. "Meetings (recordings, transcripts, audio editor)" is in the tray and the palette's Audio tab; Settings › Meetings has the options.
- **Others' sound:** what Windows plays (loopback), from every app but Ather Screenshot, or only one program's sound (Settings › Meetings › Others' sound from, e.g. `Zoom.exe`).
- **Calls:** noticed from Windows' own record of which apps use the microphone; only which app uses it is read, never any sound.
- **Transcript:** Windows speech recognition on this PC, in the languages Windows has a recognizer for (English, French, German, Spanish, Japanese, Chinese and a few more). **Vietnamese isn't one of them:** a Vietnamese recording keeps its audio and says it can't be transcribed on this PC, rather than guessing in another language. Nothing is sent to a server.
- **No summary:** Windows has no on-device model for it. A summary the Mac wrote into a shared meeting is shown.
- **Clean up the sound** runs the same chain except voice isolation (Windows has no on-device noise removal): rebuilt peaks, the start click muted, rumble filtered, boxiness, "s" sounds and pops softened, even, podcast-like loudness.
- **Save the recording as:** M4A, WAV, FLAC (when Windows' FLAC encoder is there, as on Windows 10 and 11) or a voice recorder's original `.ogg`.
- **Voice recorder:** set it up in Settings › Voice recorder › **Set up**, or with "Collect recordings from Boya Notra Neo: start / stop" in the palette (which also pauses and resumes collecting; the tray shows it too). The PC needs Bluetooth. Recordings are decoded with Windows' own Opus decoder (the Web Media Extensions, preinstalled on most PCs; free in the Microsoft Store); without it, the original `recorder.ogg` is kept and the meeting says what to install. The recorder's mic level is in Settings › Voice recorder › Recorder microphone. There is no sidebar card and no switch for the Neo's own noise reduction on Windows yet.

### Bug reports

For playtests on Windows: while the game is recorded, say "bug", describe the bug, then say "done". Ather Screenshot makes one folder for the bug, and you keep playing.

- **Start and stop (Windows):** say "bug" and "done", or press `Ctrl+Alt+B` once to start and again to stop ("Bug report: start / stop" in the palette). "Bug cancel" throws the bug away. A bug left open stops itself after 2 minutes. A short "Bug started" / "Bug saved" notification shows each step without taking focus from the game.
- **Listening is opt-in:** turn on Settings › Bug reports › **Listen for "bug" / "done"** (`[Bugs] VoiceCommands`). It keeps the microphone open while it's on, and the tray icon's tooltip says so. Windows speech recognition does the listening on this PC; nothing is uploaded. The shortcut works with listening off, but then nothing you say is written down.
- **If a save command is hard to recognize:** pause, say "Done" or "Stop" on its own, then pause again. An isolated save command can finish an open report even when Windows returns it as low-confidence dictation. To prevent false starts from game audio or speech, voice start now asks for two standalone "Bug" utterances within 2.5 seconds; the first shows a confirmation hint and does not save anything. The keyboard shortcut still starts immediately. Low-confidence starts and commands inside descriptions keep the normal guard. Local `bug-voice-diagnostics.log` in the app support folder records input/language and recognition metadata, up to about 64 KB; it contains no audio or description text. This helps distinguish an engine rejection from an app filter, but does not guarantee recognition of every voice/accent.
- **Voice status (Windows):** while recording, a persistent, click-through panel shows the recognizer's input name and language, a microphone-level meter, and the last recognized or rejected phrase. With no signal, check the Windows default input; after changing it, use **Retry bug voice input → Restart listener** in Settings or **Restart bug voice listener** in the command palette. A disconnected/failed recognition stream shows **Reconnecting** and retries with bounded backoff. Low-confidence commands are shown with a repeat/shortcut hint instead of silently disappearing. The panel reports the recognition input; `voice.wav` and recording narration use the Windows default capture device, which may differ from a SAPI-selected input.
- **Live input indicators (Windows):** the panel explicitly shows **MIC LIVE** with the current percentage, or **MIC quiet**. New speech shows **Recognizing speech** even after a previous command. During recording, with **Show game controller** enabled, the same panel shows the connected XInput slot, current buttons/triggers/sticks, or how long it has been idle. Disconnected and connected-without-input are separate states. The panel is excluded from recordings; the controller drawn into the video is 50% larger than before (330 px at 100% DPI, capped in small frames).
- **Saving by voice:** command recognition has priority over dictation. An explicit "done" command can save an already open report even at low confidence; low-confidence starts and commands found in incidental dictation still keep the confidence guard. "Heard: done" followed by **SAVING BUG** confirms acceptance. The recording continues; its evidence clip is exported when recording ends.
- **Recording-only HUD and microphone gain (Windows):** the mic/controller badge appears when capture begins, remains available while paused, and disappears when recording stops, fails, or is discarded. Turn off Settings › Recording › **Show status badge** (`[Recording] ShowStatusBadge=0`) to hide the entire badge, including bug started/saving messages. This takes effect immediately and keeps voice commands and the controller overlay in video enabled. The default is on. Settings › Recording › **Microphone gain (dB)** adjusts microphone narration and bug `voice.wav` from 0 to +20 dB for new captures/reports. The default is **0 dB (unchanged)**; +6 dB is about 2×. Boosted mic peaks use a soft limiter; game/system audio, Windows input volume and SAPI's recognition input are unchanged. Gain does not repair already clipped or noisy input.
- **Xbox USB / Bluetooth and Steam Input:** the recorder and live monitor use the same background-compatible XInput reader, comparing the system legacy reader when the primary result is neutral. They keep independent tap history. If Steam Input hides or remaps the device so both Windows readers return no activity, the panel reports connected-without-input; a game responding to the controller alone does not prove an external recorder can read it. Physical USB/Bluetooth and the owner's Steam Input setup still need a manual check.
- **Bug badge (Windows):** During recording, **BUG STARTED** and elapsed time stay visible until you save or cancel the bug; saving remains visible while evidence is written. The panel does not activate or intercept the game window and is excluded from recordings. Speak the English command clearly, pause, then describe the issue; an installed English recognizer is needed for these commands. This does not add Vietnamese transcription support on Windows. The hotkey remains available when speech is not understood.
- **What's in the folder** (`<captures>\Bugs\<date time> <first words>\`):
  - `bug.png`: the screenshot from "bug" with a bar along the bottom: `BUG · date time · app`, then what you said (up to 6 lines).
  - `screenshot.png`: the same screenshot without the bar. It shows what's being recorded, or else the monitor with the game.
  - `clip.mp4`: with a recording running, from 10 s before "bug" (`[Bugs] PreRollSeconds`) to "done", with what you said as captions. A recording can't be read while it runs, so the clip is made when you stop it; until then `bug.md` says "Clip: when the recording stops". Pauses are left out of the times, as in the recording.
  - `voice.wav`: what the microphone heard between "bug" and "done", so nothing is lost, also in a language Windows can't write down.
  - `logs\`: the game's logs (below).
  - `bug.md` for people and `bug.json` for tools: the title (the first sentence), time, app and window, what was said with each word's time, the recording and the bug's place in it, and the files.
- **Game logs:** Settings › Bug reports › **Game log paths** (`[Bugs] LogPaths`) takes files, folders or wildcards separated by `;`, with environment variables, e.g. `%LOCALAPPDATA%\MyGame\Saved\Logs\*.log`.
  - At "done" each file named is copied, also while the game is still writing it.
  - From a folder or wildcard come the files changed in the last 30 minutes, or the newest one if none was (at most 20).
  - A log over `[Bugs] LogMaxMB` (20 MB) keeps only its end, and `bug.json` says so. A path that matches nothing is listed in `bug.md`.
- **In the recording:** each bug is also an Issue note over its stretch of the recording (`<video>.notes.json`), so the video editor shows it on its frames.
- **Sharing:** "Copy last bug report" puts `bug.png`, `clip.mp4`, `bug.md` and up to 10 logs on the clipboard as files, ready to paste into Slack. Click "Bug saved" to open the bug's folder, or use "Open bug reports folder". The pictures and the clip show in the gallery tagged `bug`.

### Video editor

Opening a video (from the gallery, the "Recording saved" notification, Open recent in the palette, "Open a picture or video to edit…", or Explorer) opens a small editor instead of a player. MP4, MOV, M4V, WMV, AVI and MKV work; phone videos recorded sideways show upright.

- **Trim:** drag the yellow handles on the timeline, or press I and O at the playhead.
- **Join videos:** Add ▾ › Video clip… (Ctrl+O), or drop video files on the editor, to add them after the selected clip. Clips play back to back; videos of another shape get black bars.
  - Once there's more than one clip, a clip lane shows above the timeline: click a clip to select it, drag it to reorder, and drag a selected clip's edges to trim it.
  - S splits the clip at the playhead (then remove a middle part, or reorder the halves). The selected clip's row has Split, Earlier, Later and Remove (Del).
  - Markup and captions move with the footage they're on; undo covers clip changes too.
- **Crop:** press C and drag on the video; pick Free, 16:9, 4:3, 1:1 or 9:16 to keep a shape.
- **Speed** 0.5–4× (audio keeps its pitch) and **Mute**. The speed is per clip: split a video and set the speed of just that piece (the selected clip, else the one at the playhead); Speed ▾ › Every clip at sets them all.
- **Reverse** plays footage end to start, sound too: the selected clip, or with no clip selected the whole timeline (its end becomes its start, markup and captions mirrored with it). Reverse again to go back.
- **Captions:**
  - T adds one at the playhead. Type in the field, drag it on the timeline to move it or its edges to retime it, and choose top, middle or bottom.
  - **Auto captions** transcribes the speech on this PC with Windows speech recognition and splits it into short captions.
  - If no recognizer is installed for your language, it says so and points to Settings › Time & language › Speech.
- **Markup (Add ▾):**
  - Kinds: text, speech bubbles, emoji (quick picks; Win+. in the field for any other), arrows, boxes, ellipses, step numbers, blur or pixelate (to hide private info for a stretch of time), zoom (smoothly zooms into a box, shown while playing) and full-screen title cards.
  - Each item has its own bar on the timeline: drag to move, drag its edges to retime.
  - On the video, drag to move and drag the handles to resize.
  - Shortcuts: A arrow, R box, E emoji, N step, X blur, Z zoom.
- **Animation:** one menu per item.
  - "Auto" picks a sensible style for the kind: arrows and boxes draw on, emoji and bubbles pop, text slides up, title cards fade.
  - Or choose Fade, Pop, Scale, Slide up, Wipe, Blur in, Draw on or Typewriter, which plays in and out.
  - Optional while on screen: Pulse, Bounce, Shake or Ping.
  - Advanced: a different exit, and apply to all items of the same kind.
  - ▶ replays the item.
- **Captions ▾** sets captions for the whole video: look (pill, outline or bar), animation, size (five steps), text color, box or outline color, and highlighting the spoken word (auto captions). The same style controls show when a caption is selected.
- **Placing captions:** drag a caption on the video to place it anywhere; Top, Middle and Bottom snap it back to a preset.
- **Preview:** the preview and the export use the same frame renderer, so what you see is what's saved. While paused, the selected item is shown fully rather than mid-animation, so a new caption is visible at the playhead.
- **Frame by frame (for reviewing recordings, 60 fps too):**
  - ←/→ step exactly one frame at the clip's own rate (each frame's own time, read from the file), and show that very frame; Shift+←/→ a second; Home/End the first and last frames of the trim.
  - The readout under the video shows the frame on screen as `0:12:37 · frame 757 · 60 fps` (minutes, seconds and the frame within the second, then the frame number from the start). Ctrl+G (or a click on the readout) goes to a frame number, a timecode or a time.
  - J/K/L: L plays, L again cycles the preview speed 0.25× → 0.5× → 1×; J plays backward; K pauses. Slow and backward playback show every frame in turn. The preview speed never changes the edit or what Save writes.
  - Ctrl+wheel over the timeline (or Ctrl+= and Ctrl+−) zooms in around the playhead, down to a tick per frame with frame numbers; the wheel or dragging an empty lane pans; Ctrl+0 fits the trim.
  - The wheel over the video magnifies it 1×–8× around the cursor, with sharp pixels from 2×; right-drag pans; F or a double-click fits it again. It's only for looking: crop and export don't change.
- **Review notes:**
  - M (or Add ▾ › Review note) adds a note on the frame on screen. Type its text; pick its kind: Note, Issue, Question or Looks good; mark it Resolved; click the video to pin the spot it's about; "Range to here" makes it run to the frame at the playhead.
  - Notes show as colored flags on the timeline and in a list beside the video (All or only Open notes); click one, or press [ and ], to go to its frame. Undo covers them.
  - Your name on notes is Windows' display name until you type another in a note's "by" field; it's remembered.
  - Notes are kept next to the video as you go, in `<video file name>.notes.json` (plain JSON other tools can read), so they're there next time you open it, also when the video is joined with others or trimmed. The video itself is never changed, and notes are never part of Save.
  - **Copy** in the notes list copies them as text, one line each: `0:12:37 (frame 757), Tin: [Issue] Muzzle flash missing`.
- **Review video:** Save ▾ › **Save review video** (`Ctrl+Alt+S`) writes `<video> review.mp4` for the other team: a 3-second summary card, then your edit with the timecode and frame number in the corner, and at each note its frame held for 3 seconds (silent) under a card with the note, its kind, author and frame, and its pin. Next to it come `<video> review notes.md` (the same lines as Copy) and `<video> review sheet.png`, a contact sheet with one picture per note to post in a chat.
- **Copy a clip or a frame (to paste into Slack):**
  - Shift+drag on the timeline marks a range: a lime band with its length, `6.2 s · Ctrl+C copies`. Or press Shift+I and Shift+O at the playhead (I and O alone still set the trim). It sits on whole frames inside the trim; drag its edges to change it; Esc or a click outside it clears it. It's only a selection: it isn't undone, saved or part of Save.
  - **Ctrl+C** saves the marked part of your edit (crop, speed, captions and markup, as Save would write it) as an MP4 in your captures, stacked with the original in the gallery, and puts the file on the clipboard. Ctrl+V in Slack, Teams, Discord or Explorer attaches it. A toast says how long and how big it is; click it to see the file.
  - With nothing marked, Ctrl+C copies the clip selected in the clip lane (from its in to its out, inside the trim), or else the frame on screen.
  - **Ctrl+Shift+C** always copies the frame on screen as a picture, at the video's full size (cropped, with its captions and markup), not saved to a file.
  - Both are in Save ▾ too: Copy clip and Copy frame. While you type in a caption or note, Ctrl+C copies that text as usual.
- **Saving:**
  - **Save** (`Ctrl+S`) writes a new MP4 (H.264 + AAC).
  - **Save GIF** (`Ctrl+Shift+S`) writes a GIF (12 fps, at most 960 px).
  - Saving is quick: the video is decoded on the graphics card, frames are drawn on all cores (only the parts your edits change), and longer videos are encoded in two or three pieces at once and joined.
  - The original stays untouched, and the result stacks with it in the gallery.

Space plays, ←/→ step a frame (`Shift`: a second), `Home`/`End` go to the trim's ends, `J`/`K`/`L` play backward, pause and play forward (again: 0.25×, 0.5×, 1×), `Ctrl+G` goes to a frame or time, `M` adds a note, `[`/`]` go to the previous and next note, `Ctrl+wheel` or `Ctrl+=`/`Ctrl+−` zoom the timeline (`Ctrl+0` fits the trim), the wheel over the video magnifies it (`F` fits), `Del` deletes the selected item, `Ctrl+Z` undoes, `Ctrl+S` saves, `Ctrl+Shift+S` saves a GIF, `Ctrl+Alt+S` saves a review video (in the editor it wins over the scrolling-capture shortcut), `Shift`+drag on the timeline or `Shift+I`/`Shift+O` mark a range, `Ctrl+C` copies it as a clip (with no range: the selected clip, else the frame), `Ctrl+Shift+C` copies the frame, `Esc` clears the range, then leaves crop, then deselects, then closes.

### Compress to a smaller file

Make a smaller copy of a video or picture that fits a chat app's or email's limit, in two clicks:

- **Gallery:** right-click › **Compress** › Under 30 MB, 8 MB (Discord), 25 MB (email) or 50 MB, or **Other size…** to type one. For pictures the sizes are 2, 1 and 5 MB. Several selected files are compressed one after another. Also in the gallery's action palette.
- **While editing a video:** Save ▾ › **Save smaller** (Windows), or the **Save smaller** menu next to Save GIF (Mac) › Under 30, 8, 25 or 50 MB, or Other size…. It saves the edit (trim, crop, speed, captions, markup) as a new MP4 in your captures that fits the size.
- **Any file:** the palette's "Compress a picture or video…" picks files first.
- **Where it goes:** next to the original as `<name>_small.mp4` or `<name>_small.jpg` (`_small-2` and so on if that's taken). The original is never changed, and in the gallery the copy stacks with it.
- **Videos** become H.264 + AAC MP4s, which play in every chat app and browser. The bit rate is worked out from the size and the length (90% of the size, leaving room for the file's own overhead, with 96 kbps for the sound). Videos wider than 1920 px are scaled down (never up). When the size leaves little room, they go down to 1280 or 854 px so they still look clean. If one still comes out too big, it's made again a bit smaller, at most twice. A size too small for the length is refused with a hint to trim the clip first.
- **Pictures** become JPEGs at 85% quality, then lower, then smaller, until they fit. Transparency turns white.
- **Already small enough:** a file already under the size is left alone.
- The size you pick is remembered for next time (`[Compress] CompressVideoMB` and `CompressPictureMB` in settings.ini; the same names in UserDefaults on the Mac).

### Capture gallery

`Ctrl+Alt+H`. An Eagle-style library for everything in the captures folder. Metadata lives in `%APPDATA%\AtherScreenshot\library.json`, in the same format as the Mac app's, and image features in `features.bin`. The image files are never modified.

- **Organize:**
  - Tags (T) and collections (F, or drag captures onto a collection). A capture can be in several collections, and a collection can add tags automatically to everything dropped into it.
  - Smart folders save the current search and filters as a live folder.
  - Star ratings (1–5, 0 clears), comments, and batch rename (`{n} {name} {date} {app}`).
  - Duplicates finds identical or near-identical captures, with "keep newest, trash the rest".
- **Search:**
  - Text matches the file name, OCR text, tags, comments, source app and window title.
  - Filters cover type, tags (all/any/untagged), rating, color, shape (landscape, portrait, square, panorama, long page), minimum dimensions, date, file size and source app.
  - **Find similar** is a reverse image search on a perceptual hash plus a color and structure fingerprint.
- **Layout:**
  - The window is just your captures under one toolbar (scope menu, search, filters, view options).
  - Filter chips appear only while a filter is active, and an action bar floats in while something is selected.
  - The sidebar (`Ctrl+B`) and the details inspector (`Ctrl+I`) stay hidden until you ask for them.
- **Browse:**
  - Justified, grid or list layout; `Ctrl+=` / `Ctrl+−` change the thumbnail size.
  - Sort by date, name, size, dimensions, rating or random (shuffle).
  - The inspector shows tags, rating, comment, collections, the color palette (click a color to search by it), info and OCR text.
  - Space opens a full-window preview with zoom, playback for GIFs and videos, ←/→ navigation and a slideshow.
  - Drag captures out to other apps, or drop files in to import them.
- **Suggested tags:**
  - Each capture gets suggestions from its source app, the text in it, its shape and colors (code, terminal, error, chat, email, design, web, receipt, login, dashboard, mobile, dark…).
  - They're searchable right away.
  - Click one to add it, right-click to stop suggesting it, or turn on Settings › Gallery › Tag captures automatically.
- **Search by meaning:**
  - Words also match related words from a curated screenshot vocabulary: "graph" finds charts, "login" finds sign-in screens.
  - Phrases like "yesterday" or "last week" filter by date.
  - Related matches come after exact ones.
- **Versions:**
  - An edited capture stacks with its original; the badge shows how many versions there are and opens the stack.
  - C compares two captures (or an edit with its original) with a before/after slider or side by side.
- **Indexing:**
  - Dimensions, palette, perceptual hash, image fingerprint and OCR text are computed in the background, and a small progress ring shows in the toolbar.
  - New and moved files are picked up as they appear.
  - Captures remember which app and window they came from.

<details>
<summary><b>Gallery keyboard shortcuts</b></summary>

| Key | Action |
|---|---|
| Space | Preview (←/→ next/previous, Space/Esc close) |
| T / F | Add tags / add to collection |
| 1–5, 0 | Rate / clear rating |
| Enter | Annotate, edit video, or open |
| C | Compare |
| `Ctrl+F` or `/` | Search |
| `Ctrl+A`, `Shift`+arrows, `Ctrl`/`Shift`+click | Select several |
| `Ctrl+C` `Ctrl+T` `Ctrl+P` `Ctrl+R` `Ctrl+U` `Ctrl+O` `Del` | Copy, copy text, pin, rename/batch rename, upload, show in Explorer, Recycle Bin |
| `Ctrl+G` | Make a collage |
| `Ctrl+Shift+S` | Save the filters as a smart folder |
| `Ctrl+I` / `Ctrl+B` | Toggle the inspector / sidebar |
| `Ctrl+/` or `?` | Keyboard shortcuts |
| `Ctrl+K` | All actions |

</details>

### Upload

Set `[Upload] Uploader=` to one of:
- `imgur` + `ImgurClientId`
- `custom`: a multipart POST to `CustomUrl` with optional `CustomHeaders` (`Name: value; Name2: value2`). The link comes from the JSON path `CustomResponseUrl` (e.g. `data.link`), or from the plain-text body if that's empty.
- `s3`: AWS S3, Cloudflare R2, MinIO… signed with SigV4. Uses `S3Endpoint`, `S3Bucket`, `S3Region`, the keys, and an optional `S3PublicUrl`.

The link is copied to the clipboard. You can also set `AfterCapture=upload`.

### Updates (Windows)

From 0.0.2, the Windows app updates itself; earlier versions need one manual download.
- **Checks:** about a minute after it starts and then once a day, it reads `latest.json` from the newest [GitHub Release](https://github.com/AskTinNguyen/AtherScreenshot/releases/latest). Nothing else is sent. Turn this off in Settings › Updates (`[Updates] CheckAutomatically=0`); "Check for updates…" in the tray menu and the palette checks now.
- **Installing:** when there's a newer version, a notification offers it, and the tray menu shows "Update to version …". Click and it downloads the new exe (about 3 MB) in the background, checks its size, SHA-256 and the version inside it, swaps it in and restarts. Settings, captures and the gallery stay; there's no installer window and no admin prompt. It waits while you're recording or have an editor open.
- **Safety:** it only downloads over HTTPS from this repository on GitHub, and if anything fails it keeps the version you have and offers the download page instead.

### QuickPrompts

Save the prompts and phrases you type again and again, and insert them anywhere by typing a short trigger.

- **Type a trigger, then Space:** in any app (a chat with Claude or ChatGPT, Slack, an editor, a terminal), type `doitforme` and press Space. The trigger turns into the saved prompt, line breaks and all. Only Space expands: Enter, Tab and punctuation leave the word as typed, so a trigger can never send a half-finished message. `redoitforme` doesn't fire: triggers match whole words only.
- **Or pick one:** `Ctrl+Alt+Space` (`⌃⌥P` on the Mac, where `⌃⌥Space` switches keyboards) lists every prompt (most used first); type to search by trigger, title or text and press Enter to paste it where you were. The picker works even with typed triggers off.
- **Team starters:** seventeen prompts come built in, ready for the team:
  - **Agent runs:** `awaypls` (away for 8 hours, full autonomy until it's done and proven), `bedtimepls` (overnight run that keeps an HTML decision log), `doitforme` (do the task end to end and report back), `planpls`, `reviewpls`, `testpls`, `commitpls`.
  - **Art and games:** `interiorpls` (an interior design rendering album), `archpls` (50 architecture exploration images), `playtestpls`, `bugpls` (a bug report from your last screenshot, picture attached), `fixthispls`.
  - **Planning and writing:** `workbackpls` (Amazon Working Backwards into a living plan), `explainpls`, `shorterpls`, `vienpls` (Vietnamese ↔ English), `standupme`.
  - Words in `[brackets]`, like `[Feature]`, are for you to fill in after pasting. Turn any starter off, or **Duplicate** one to change its text.
- **Your own:** palette → "QuickPrompts…" (or Settings › QuickPrompts, or the tray). **New** starts one; changes save as you type. A prompt has a trigger (2–32 characters, no spaces), a title, the text, tags, and optionally its own shortcut (e.g. `Ctrl+Alt+1`) that pastes it directly. "Save clipboard as a QuickPrompt…" makes one from what you copied. The **Try it** box at the bottom expands triggers right there, so you can test without leaving the window.
- **Placeholders** in the text:

  | Placeholder | Becomes |
  |---|---|
  | `{cursor}` | Where the cursor ends up after pasting |
  | `{clipboard}` | The text on the clipboard |
  | `{date}` `{time}` `{datetime}` `{date:dd/MM/yyyy}` | Today's date and time (`yyyy MM dd HH mm ss`) |
  | `{lastcapture}` | The path of your last screenshot |
  | `{lastcapture:image}` | Pastes your last screenshot as a picture after the text, for AI chats and Slack |

  `{{` and `}}` are literal braces.
- **Team prompts:** **Team file…** (or Settings › QuickPrompts › Team prompts file) points at a shared `quickprompts-team.json` in a synced folder, on a network drive or in a repo. Its prompts show for everyone in a **Team** group and update when the file changes. Prompts that name your studio's own repos, tools or people belong here rather than in the app. Whoever looks after the team's set makes it with **Export… › My prompts as a team file**. If a trigger is used twice, your own prompt wins, then the team's, then the starter.
- **Import:** your macOS Text Replacements (drag them out of System Settings › Keyboard › Text Replacements to get the `.plist`), a CSV (`trigger,text,title`) or a QuickPrompts JSON. Triggers you already have are skipped and listed.
- **How it pastes:** through the clipboard, so long prompts arrive at once and line breaks never act as Enter. What was on your clipboard (text, pictures, files) comes back half a second later, and the prompt is kept out of Windows' clipboard history. Terminals that need it get `Ctrl+Shift+V`.
- **Where it doesn't expand:** Ather Screenshot's own windows, fullscreen apps such as games (Settings › QuickPrompts › Not in fullscreen apps), apps you list in **Never expand in these apps** (exe names, e.g. `KeePass.exe`), and windows running as administrator (Windows doesn't let a normal app type into them).
- **What it listens to:** to spot triggers, the app reads the keys you press (Raw Input, on a thread of its own: it never slows your typing). It keeps the last 64 characters, in memory only, and clears them when you click, switch windows or move the cursor with the keys. They're never saved, logged or given to AI agents. Text typed by other software (Unikey, EVKey, on-screen keyboards) isn't counted, so use triggers made of plain letters, typed with your Vietnamese input method off. The welcome card explains this the first time the app starts; **Expand triggers as I type** (Settings or the QuickPrompts window) turns it off.
- **Files:** your prompts are in `%APPDATA%\AtherScreenshot\quickprompts.json` (Mac: `~/Library/Application Support/AtherScreenshot/quickprompts.json`) (UTF-8, hand-editable; edits are picked up within seconds). A file that can't be read is left alone and copied to `quickprompts.json.bad`.
- **AI agents:** the `list_quick_prompts` tool lets an agent read your prompt library (never what you type).

### Window layouts (Mac)

Arrange windows the way [Magnet](https://magnet.crowdcafe.com) does. (Windows has Snap built in, so this is on the Mac only.) Moving other apps' windows needs Accessibility; until you allow it, nothing changes and no shortcut is taken. If you already allowed it for QuickPrompts, it works right away.

- **Drag** a window and let go when a preview shows where it will land:

  | Drag to | The window takes |
  |---|---|
  | Left or right edge | That half; near the top or bottom of the edge, the upper or lower half of the display |
  | A corner | That quarter |
  | Top edge | The whole display |
  | Bottom edge, left / middle / right | That third; between two of them, two thirds |

  On a portrait display, the bottom edge gives the left and right halves and the side edges give the thirds. From the middle of the bottom edge, slide up a little for the center two thirds.

  Drag it away again and it gets its old size back. Hold `⌥` to drag without snapping.
- **Shortcuts:** `⌃⌥` with an arrow for halves, `↩` maximize, `C` center, `⌫` restore; `⌃⌥⌘←` / `⌃⌥⌘→` move the window to the previous or next display. With `⌃⌥⇧`: `U` `I` `J` `K` quarters, `D` `F` `G` thirds, `E` `R` `T` two thirds.
- **Menus:** "Arrange window" in the menu bar, the palette's **Windows** tab (`⌃⌥K`), or rest the pointer on a window's green button.
- **Your own layouts:** Window layouts… (menu bar, palette or Settings › Windows) lists them for landscape and portrait displays. Draw the area and the trigger areas on a grid, record a shortcut, rename, reorder, hide from the menus. **Add** has four columns, sixths and eighths ready-made.
- **Coming from Magnet?** Setup › **Import from Magnet…** brings your layouts, trigger areas and shortcuts. Setup › **Use Magnet's shortcuts…** puts the letters on `⌃⌥` as in Magnet; five captures that use the same keys (upload, palette, annotate, GIF, OCR) move to `⌃⌥⇧`. While Magnet, Rectangle or another window manager runs, Ather Screenshot's layouts pause so windows aren't moved twice.
- **Settings › Windows:** a gap between windows, how close to an edge a drag snaps, and apps to leave alone.
- **macOS tiles windows too** (macOS 15 and later, System Settings › Desktop & Dock › Windows). If both are on, two previews show and the layout wins; turn one of them off.
- **File:** layouts are in `~/Library/Application Support/AtherScreenshot/window-layouts.json`. Setup › **Save layouts to a file…** and **Open a layouts file…** carry them to another Mac.

### Command line and links

```
AtherScreenshot.exe region|fullscreen|monitor|window|last|scroll|ruler|ocr|color
                    record|gif|recordwindow|stop|pause|history|palette|folder|quit
                    [--pin|--edit|--upload|--redact|--ocr] [--delay N]
AtherScreenshot.exe edit|pin|upload <file>
AtherScreenshot snap <layout>     (Mac: left, "top right", maximize, center, restore…, for the window in use)
start atherscreenshot://region?pin
```

Any `[Hotkeys]` key name works as a command too (e.g. `CaptureRegionPin`). If the app is already running, the command goes to that instance, so you can drive it from AutoHotkey, Stream Deck, scripts, or "Open with".

Commands typed in a terminal run directly. Commands from `atherscreenshot://` links (which any web page can open) or from tools without a console ask for confirmation first. They can never upload, or open, pin or edit files, even when "After capture" is set to upload.

### AI agents (MCP)

AI agents such as Claude Code and Codex can drive Ather Screenshot through the [Model Context Protocol](https://modelcontextprotocol.io): take screenshots while they playtest, record a gameplay session and mark moments in it, look through the recording frame by frame, read on-screen text and find earlier captures. It works the same on Windows and the Mac.

1. Turn on **Settings › AI agents › Allow AI agents (MCP)**, or run "Allow AI agents (MCP)" from the palette. It's off until you do.
2. **One click:** Settings › AI agents lists Claude, Claude Code, Codex and ChatGPT, Antigravity and Cursor (on the Mac under **Connect your AI apps**). **Connect** adds Ather Screenshot to that app's MCP config (keeping a `.ather-backup` of the file and everything else in it) and turns on Allow AI agents; restart the app to finish. **Disconnect** removes only that entry.
   Or run **"Copy AI agent setup (MCP)"** from the palette and paste what fits your agent. For Claude Code:
   ```
   claude mcp add ather-screenshot -- "C:\Users\you\AppData\Local\Programs\AtherScreenshot\AtherScreenshot.exe" --mcp
   claude mcp add ather-screenshot -- "/Applications/Ather Screenshot.app/Contents/MacOS/AtherScreenshot" --mcp
   ```
   For Codex, in `~/.codex/config.toml`:
   ```toml
   [mcp_servers.ather-screenshot]
   command = 'C:\Users\you\AppData\Local\Programs\AtherScreenshot\AtherScreenshot.exe'
   args = ["--mcp"]
   ```
   `--mcp` is a stdio MCP server that passes everything to the running app, and starts it if it isn't running. Clients that connect to a URL can use `http://127.0.0.1:47821/mcp` with the `Authorization: Bearer …` header the copied setup includes.
3. Ask, e.g. *"Record the game window while you play the first level, mark every bug you see, then review the recording and list the bugs with timestamps."*

The tools: meetings and the voice recorder: `start_meeting_recording`, `stop_meeting_recording`, `add_meeting_marker`, `list_meetings`, `get_meeting`, `organize_meeting`, `edit_meeting`, `export_meeting`, `transcribe_meeting`, `import_audio`, `save_meeting_audio`, `clean_up_sound`, `recorder_status`, `record_on_recorder`, `collect_from_recorder`. Windows (Mac): `list_window_layouts`, `arrange_window`. Screen and gallery: `get_status`, `list_windows`, `take_screenshot`, `start_recording`, `add_marker`, `pause_recording`, `stop_recording`, `get_video_frames`, `get_capture`, `read_text`, `list_captures`, `tag_capture`, `configure`, `open_in_editor`, `upload_capture`, `list_quick_prompts` (your QuickPrompts, read-only) and `run_command` (any palette command). Screenshots and recordings are saved in your captures folder and gallery as usual, with the tags and comments the agent gives them; markers are saved as review notes next to the video (`<video>.notes.json`), which the Windows video editor shows on their frames. All of it is in [docs/AI-AGENTS.md](docs/AI-AGENTS.md).

**Privacy:** the server listens on 127.0.0.1 only and needs the private token in your settings folder (`agent-token`, readable only by you), so web pages and other computers can't reach it. It refuses requests from web pages even on this computer. A notification shows when an agent connects. Agents can see your screen and, through `upload_capture`, send files with the uploader you've set up, so allow only agents you trust.

## Platform differences

How the Windows app differs from the Mac app:

- **Shortcuts:**
  - Ctrl replaces ⌘.
  - The gallery sidebar is `Ctrl+B`, because `Ctrl+Shift+S` saves a smart folder.
  - PrintScreen, Pause and ScrollLock work as shortcuts on their own; other keys need Ctrl, Alt or Win.
- **Gallery:**
  - Find similar uses a perceptual hash plus a color and structure fingerprint, because Windows has no built-in image feature print.
  - Related words come from a curated vocabulary only, without an on-device word model.
  - Windows process names (msedge, Code, WindowsTerminal…) count as the matching apps for suggested tags.
  - The library is scanned a few seconds after startup, so the app starts instantly.
  - The window is opaque dark rather than translucent.
- **Video editor:**
  - Auto captions use Windows speech recognition (SAPI dictation), on this PC.
  - The emoji field uses Win+. for the full picker.
  - The selected item shows fully while paused (the Mac version shows its first, faded frame).
  - Frame review (exact frame stepping, the frame readout, J/K/L, timeline zoom, the magnifier, review notes and the review video) is on Windows only for now.
  - Copy clip and Copy frame are in Save ▾ on Windows and in a Copy menu next to Save on the Mac. The Mac's copied clip is H.264 (its Save writes HEVC), and its range snaps to the first clip's frame rate rather than each frame's own time.
- **Recording:**
  - System audio and microphone are mixed into one AAC track (two tracks on the Mac).
  - The game controller overlay reads XInput pads (Xbox and compatible; PlayStation through Steam Input or DS4Windows). The Mac reads Xbox, PlayStation and MFi pads directly.
- **Bug reports:**
  - Windows recognizes "bug" / "done" with Windows speech recognition (a command grammar plus dictation); the Mac uses "bug start" / "bug stop" with on-device speech recognition.
  - Only the Mac offers "Transcribe Vietnamese with Apple's servers" (`CloudVietnamese`, off by default): at "bug stop" it writes `voice.wav` down as Vietnamese on the Mac when the Mac can, and sends it to Apple only when it can't. Windows' offline dictation doesn't know Vietnamese, so Windows bugs keep `voice.wav`.
  - On the Mac, the bug's Issue note is saved with the recording for the Windows video editor (the Mac editor has no review notes yet).
- **QuickPrompts:**
  - The Mac needs Accessibility (Settings › QuickPrompts shows it and has an Allow button) to spot triggers and paste. It clears what it heard while a password field has secure input on.
  - On the Mac, a trigger that is also one of your macOS Text Replacements is left to macOS (it would otherwise be replaced twice); the QuickPrompts window says so, and the picker still pastes it.
  - On the Mac, triggers are ignored while an input method such as Vietnamese Telex is selected, because the keys pressed aren't the text that appears: switch to ABC/U.S. to type a trigger, or use the picker (`⌃⌥P`).
  - The Mac marks the pasted prompt as transient so clipboard managers skip it; Windows keeps it out of clipboard history. Mac full-screen apps (Safari, Xcode…) still expand; only full-screen games are skipped. Excluded apps take bundle ids or app names (`.exe` endings are ignored, so a list shared with Windows works).
- **Meetings:** Windows transcribes with Windows speech recognition (no Vietnamese), writes no summary, and cleans up the sound without voice isolation; see [Meetings on Windows](#meetings-on-windows).
- **Window layouts:** on the Mac only; Windows 11 has Snap built in.
- **Updates:** Windows swaps the exe; the Mac swaps the app bundle, and only from the Applications folder (not from the disk image).

## Build from source

For an optional offline voice experiment, see the [Sherpa keyword trial](tools/sherpa_trial.md). It runs separately from the app; the tested small models did not reliably recognize the owner's live Bug/Done sample and have not replaced SAPI.

**Windows** (Visual Studio with the C++ workload, found automatically through vswhere):

```
build.bat          # release -> build\AtherScreenshot.exe
build.bat debug
```

**macOS** (Xcode or the Command Line Tools):

```
cd macos
./build.sh            # release -> build/Ather Screenshot.app
./build.sh package    # universal DMG and zip in dist/
xcrun swift test
```

### Package for the team (Windows)

```
package.bat            # -> dist\AtherScreenshot-Setup-<ver>.exe, -portable.zip, SHA256SUMS.txt, INSTALL.md
package.bat publish    # also puts them on the GitHub Release v<version> and writes downloads\latest.json
```

- **Shipping an update:** bump the version in `src/version.h`, or for a re-release of the same version raise `ATHER_VERSION_BUILD`/`ATHER_BUILD_STR` (the version people see stays the same; the updater compares the build). Then `set UPDATE_NOTES=One line about what's new`, run `package.bat publish`, and commit and push `downloads\latest.json` (copies before build 0.0.2.1 read it there). Running copies find the update within a day, or right away with "Check for updates…". Binaries live on GitHub Releases, not in the repo.
- **Setup exe:** the exe is its own installer. Run it from anywhere and it offers INSTALL (per-user, no admin), UPDATE, or "Run without installing". Install adds a Start menu shortcut, an optional startup entry, and an uninstall entry in Settings › Apps (which runs `AtherScreenshot.exe --uninstall`). Captures and settings are kept on uninstall.
- **Version:** bump it in `src/version.h`. The exe metadata, the installer and the file names all follow it.
- **Icon:** `res/app.ico` is generated from the vector A⁵ logo in `src/logo.cpp`. Delete the file and `build.bat` regenerates it.
- **Signing:** builds aren't code-signed, so teammates see a SmartScreen "unknown publisher" prompt the first time. With a code-signing certificate, `set SIGN_PFX=…` and `set SIGN_PASSWORD=…` before `package.bat` to sign.
- **Dev builds:** `build\AtherScreenshot.portable` marks the dev build folder as portable, so `build\AtherScreenshot.exe` runs in place without offering to install.


<details>
<summary><b>Project layout (Windows source)</b></summary>

- `src/main.cpp`: commands, hotkeys, tray, capture pipeline, CLI and links.
- **Capture and recording:**
  - `overlay`: region, color picker, ruler
  - `recorder`: MP4/GIF sessions
  - `wgc`: GPU capture
  - `audio`: WASAPI
  - `inputviz`: click and key overlay
  - `scroll`: scrolling capture
  - `capture`
- **Gallery:**
  - `library`: library.json, indexer, folder watching, filters
  - `smart`: suggested tags, related words, dates
  - `gallery_model`: selection, stacks, layouts
  - `gallery`: the window
  - `json`
- **Editors:**
  - `editor`: annotation, image layers, canvas
  - `collage`: layouts
  - `videoedit`: the video model and the frame renderer
  - `videoio`: decode, export, preview playback, speech to text
  - `videoeditor`: the window
  - `textdraw`: DirectWrite text
  - `annot.h`: the shared drawing code
- **UI and output:**
  - `palette`: Ctrl+K and the text prompt
  - `toast`, `pin`, `settingsui`
  - `output`: clipboard, PNG, naming
  - `media`: image and video decoding, MP4/GIF writers
  - `ocr`: text, words, redaction
  - `upload`: Imgur, custom, S3
  - `settings`
  - `mcp`: the MCP protocol, the 127.0.0.1 server and the `--mcp` stdio bridge
  - `agent`: the tools AI agents get
- **Tests:** `AtherScreenshot.exe --selftest [filter]` or `test.bat [--nobuild] [filter]`. Tests use a temporary support folder and never touch `%APPDATA%`.

</details>
