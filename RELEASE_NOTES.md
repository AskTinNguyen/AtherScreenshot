# Ather Screenshot 0.0.2 (Windows and macOS)

**Get it on Windows:** download `AtherScreenshot-Setup-0.0.2.exe` below and run it. Pick **INSTALL** (per user, no admin rights) or **Run without installing**.
- **Earlier 0.0.2:** if you have the 0.0.2 build from earlier, the app offers this update by itself, or right away with "Check for updates…" in the tray.
- **0.0.1:** copies of 0.0.1 need this one download. After that, updates come in the app.
- **SmartScreen:** the exe isn't code-signed yet, so SmartScreen asks once: **More info › Run anyway**.

**Get it on macOS:** download `AtherScreenshot-0.0.2-macOS.dmg` below (macOS 14 or later, Apple silicon and Intel), open it and drag Ather Screenshot to Applications.
- **Gatekeeper:** the app isn't notarized yet, so open it once, then allow it in System Settings › Privacy & Security › **Open Anyway**.
- **Updates:** from 0.0.2 on, the Mac app updates itself too ("Check for updates…" in the menu bar or the palette). Run it from Applications, not from the disk image.
- **Controllers:** on the Mac, Xbox, PlayStation and MFi controllers work directly.

## Coming in the next update (Windows)

- Settings opens again if its window was hidden, including a first launch from a hidden background process.
- An isolated Done/Stop can save an open report when returned as low-confidence dictation. Add bounded local voice diagnostic metadata without recording descriptions or audio in the diagnostic log.
- Show the mic/controller badge only while recording. Add Microphone gain (dB) in Recording Settings for narration and bug voice.wav, default 0 dB, with soft limiting on boosted mic peaks. SAPI recognition and Windows volume are unchanged.
- Show explicit live/quiet microphone and controller connection/input indicators. Prefer stop commands over dictation and accept a low-confidence explicit stop for an open report.
- Compare system XInput readers for neutral background input and enlarge the recorded controller by 50%, within small-frame bounds.
- Say "bug" to start a voice bug report and "done" to save it (old stop aliases still work). Settings and live hints show the shorter commands.
- Loop playback now reaches the exact end of a finished sequence, avoiding intermittent stops at the last selected clip.
- Clipboard writes initiated without a visible window use a persistent hidden owner; failed clipboard clears are handled before publishing image, text or file data.
- Controller recordings follow the active controller instead of an idle first slot; short button/trigger taps stay visible for 120 ms.
- Bug voice has a persistent microphone/signal/recognition panel and elapsed **BUG STARTED** badge. Failed streams reconnect, rejected commands explain what happened, and Settings offers **Restart listener** after changing the default input. Speech stays local; Windows Vietnamese transcription is unchanged.

## What's new in this update (Mac, build 0.0.2.17): window layouts

Arrange windows the way Magnet does, without another app running.

- **Drag to snap:** drag a window to an edge for a half, a corner for a quarter, the top to maximize, or along the bottom for thirds and two thirds. A preview shows where it will land. Drag it away and its old size comes back; hold ⌥ to drag without snapping.
- **Shortcuts:** ⌃⌥ with the arrows for halves, ↩ maximize, C center, ⌫ restore, and ⌃⌥⌘ ← → for the previous or next display. Quarters, thirds and two thirds are letters on ⌃⌥⇧. None of the capture shortcuts changed.
- **Menus:** "Arrange window" in the menu bar, a new **Windows** tab in the ⌘K palette (so ⌘1–6 switch tabs), and a row of layouts when the pointer rests on a window's green button.
- **Your own layouts:** draw the area and the trigger areas on a grid, give it a shortcut, and reorder the list, separately for landscape and portrait displays. Four columns, sixths and eighths are ready-made. Save them to a file for another Mac.
- **Coming from Magnet:** import your layouts and shortcuts in one click, or switch to Magnet's default keys. While Magnet or another window manager runs, these layouts pause.
- **Settings › Windows:** gaps between windows, how close to an edge a drag snaps, and apps to leave alone.
- **For scripts and agents:** `AtherScreenshot snap left`, `atherscreenshot://snap?left`, and the agent tools `list_window_layouts` and `arrange_window`.
- **Needs Accessibility** (System Settings › Privacy & Security). Until it's allowed, nothing changes; if you already allowed it for QuickPrompts, it works right after the update. Settings › Windows turns it off.

## What's new in this update (Windows, build 0.0.2.16): Meetings, the voice recorder and one-click AI apps

Windows catches up with the Mac's audio features. Everything happens on your PC; nothing is uploaded. Meeting folders
are the same on both, so a meeting recorded on one opens on the other.

- **Record a meeting:** press **Ctrl+Alt+M** during a Zoom, Teams, Meet or Slack call, and again to stop. Everyone else (what Windows plays, from all apps or only the call's program) and you (your microphone) are recorded on separate tracks. A small bar shows the time and a level for each, with Mark (**Ctrl+Alt+Shift+M**), Pause, Stop and Discard. When a call app starts using the microphone, a notification offers to record.
- **Transcript with who spoke:** made on your PC with Windows speech recognition, each line marked **You** or **Others**. Vietnamese has no Windows recognizer: such recordings keep their audio and say they can't be transcribed here, rather than guessing.
- **Meetings window and audio gallery:** search, play with the waveform, edit the audio by editing the text (cut words, remove filler words, repeats and long pauses), export the edited audio and transcript. Tag, star, rename and filter recordings, one or many at once.
- **Clean up the sound:** rebuilds clipped peaks, mutes a recorder's start click, softens harsh "s" sounds and pops, filters rumble and brings speech to even loudness. The original is kept. (Windows has no on-device voice isolation, so background noise stays.)
- **Save a recording as M4A, WAV or FLAC**, or a voice recorder's original file.
- **Boya Notra Neo voice recorder:** set it up once (Settings › Voice recorder › Set up). The PC lists the recorders nearby, closest first, and a test recording proves yours works; then each recording you stop on it arrives as a meeting over Bluetooth, transcribed and cleaned up. "Collect recordings from Boya Notra Neo" in the palette or the tray pauses it so the Boya app can connect.
- **Connect your AI apps in one click:** Settings › AI agents connects Claude, Claude Code, Codex and ChatGPT, Antigravity and Cursor, keeping a backup of each app's config.
- **Agent tools for meetings and the recorder:** the Mac's 15 tools, from `start_meeting_recording` to `collect_from_recorder`.
- **Command palette tabs:** Recent, Capture, Record, Audio and Prompts & AI, opening on the one you used last; Ctrl+1–5 switch. While something records, its stop, pause and mark controls sit on top of every tab.

## What's new in this update (Mac, build 0.0.2.16): audio gallery, voice recorder, audio formats and one-click AI apps

- **Audio gallery:** every meeting, opened audio file and voice-recorder recording as cards with their waveforms (Meetings › Audio gallery). Label them with tags, give them 1–5 stars, rename one or a batch at once ({n}, {name}, {date}, {length}), filter by stars, tags, source, date, length, transcript, summary, edits or cleaned-up sound, and sort by date, title, length or stars. ⌘- and ⇧-click select several; right-click, or 0–5, T and ⌫ in the gallery, act on all of them. The sidebar list filters and sorts the same way, and a meeting's stars and tags sit under its title.
- **Boya Notra Neo voice recorder:** connect it once (Meetings › Connect a voice recorder…). The Mac finds the recorders nearby, closest first, so you pick yours, and a test recording proves it. Then every recording you stop on it lands in Meetings within seconds over Bluetooth, transcribed on your Mac, with the original file kept. Only your recorder is used; pause it from the Meetings sidebar to hand it back to the Boya app.
- **Clean up the sound:** one click (Clean up › Clean up the sound) removes background noise with Apple's on-device voice isolation, evens out levels and brings speech to podcast loudness. Clipped peaks are rebuilt first, so a loud voice sounds less crunchy; harsh "s" sounds and breath pops are softened, a recorder's start click is muted, and a little of the room is kept so voices sound natural. Voice recorder recordings get it automatically. The original is always kept, and **Use the original sound** switches back.
- **Control the voice recorder from the Mac:** start and stop a recording on it, turn its own noise reduction on or off, and see its battery and free space.
- **Voice recorder mic level:** lower the Neo's microphone to 18 dB when your voice clips (Settings › Meetings, or the sidebar card); the app suggests it when a recording clips.
- **Save a recording as M4A, WAV or FLAC** (or a voice recorder's original file) from Export.
- **Connect your AI apps in one click:** Settings › AI agents connects Claude, Claude Code, Codex and ChatGPT, Antigravity and Cursor, with a backup of each app's config.
- **New agent tools:** `organize_meeting` (rename, star and tag recordings, one or many), `list_meetings` filters (tags, stars, source, date) and sorting, `recorder_status`, `collect_from_recorder`, `save_meeting_audio`, `clean_up_sound` and `record_on_recorder`.
- **Vietnamese transcripts:** recordings in Vietnamese (and other languages Apple's long-form recognizer doesn't have) are transcribed with Apple's on-device dictation model instead of failing. **⋯ › Transcribe again in** redoes one recording in another language without changing your setting.
- **Command palette tabs:** ⌘K now has five tabs: Recent (the commands you ran last, your newest captures and recordings), Capture, Record, Audio and Prompts & AI. It opens on the one you used last (⇥ or ⌘1–5 switch). While a recording or meeting is running, its stop, pause and mark controls sit at the top of every tab. Typing still searches everything at once; tabs without a match fade.
- **Fixed:** opening a short meeting while a longer one was on screen could close the app.

## Earlier update (Mac, build 0.0.2.15): Meetings, a meeting recorder and audio editor

Record a call's sound, get a transcript that says who spoke, and edit the audio by editing the text. Everything happens on
your Mac; nothing is uploaded. The Mac app is at build 0.0.2.15; Windows stays at build 0.0.2.13.

- **Record a meeting:** press **⌃⌥M** during a Zoom, Meet, Teams, Slack or FaceTime call, and again to stop. Everyone else (system audio, from all apps or only the call's app) and you (your microphone) are recorded on separate tracks. A small floating bar shows the time and a level meter for each, with Mark (**⌃⌥⇧M**), Pause, Stop and Discard.
- **It offers when a call starts:** when a meeting app starts using the microphone, a notification asks "Record this meeting?", and when the call ends it offers to stop. Turn it off in Settings › Meetings.
- **Transcript with who spoke:** after you stop, the meeting is transcribed on your Mac, each line marked **You** or **Others** with its time. Lines your microphone only picked up from the speakers are dropped as echo.
- **Summary and outputs:** with Apple Intelligence (macOS 26 or later), a summary, key points, decisions and action items are written on your Mac; **Create** writes a follow-up email, show notes, key quotes or highlights.
- **Meetings window** (menu bar › Meetings…): search every meeting by title, notes or what was said; play it with its waveform and marked moments; read the transcript, summary and your notes.
- **Edit the audio by editing the text:** click a word to play from it, ⇧-click to select, and ⌫ cuts it. **Clean up** removes filler words (um, uh…), repeated words and long pauses in one click. **Play the edit** skips what you cut. Your recording is never changed.
- **Export:** the edited audio (`edited.m4a`, with **Enhance** for even, clearer sound) and the transcript as Markdown, text, subtitles (SRT) or JSON.
- **Any audio:** "Open audio to edit…" (or drop a file on the Meetings window) brings in podcasts, voice memos or a video's sound for the same transcript, clean-up and export.
- **For AI agents:** each meeting keeps a `transcript.json` with every word's time, and new tools let agents record meetings, read transcripts, clean up and cut the audio, and export it (`start_meeting_recording`, `get_meeting`, `edit_meeting`, `export_meeting`, `import_audio` and more).
- **Files:** each meeting is a folder in `Meetings` in your captures: `meeting.m4a` (to share), one track per source, `transcript.md` and `transcript.json`.
- **Consent:** let people know you're recording; in many places it's required.

## Earlier update (Mac, build 0.0.2.14): safer connections for AI agents

AI agents (MCP) connect more safely, and nothing changes in how you set them up. The Mac app is at build 0.0.2.14;
Windows stays at build 0.0.2.13 until its 0.0.2.14 is published.

- **The token stays home:** the `--mcp` connection your agent starts no longer sends the agent token. It proves itself with a one-time code, and it ignores any answer that doesn't come from Ather Screenshot. Another program on the same port (another user's, on a shared computer) learns nothing it can use and can't answer for the app.
- **You always see it:** the "AI agent connected" notice also shows when an agent takes screenshots or records without introducing itself first.
- **Links can't let agents in:** an `atherscreenshot://` link or another app can no longer turn on "Allow AI agents" or copy the agent setup (which holds the token). Do those from the menu, the command palette or Settings.
- **Windows: drive paths only:** the agent tools that open a file take only paths on this PC's drives, like `C:\…`, so an agent can't be steered into connecting to another computer with your Windows sign-in. If your captures folder is a `\\server\share` path, map it to a drive letter for agents.

## Earlier update (Windows, build 0.0.2.13): scale and turn pen strokes

The stroke you just drew with the Pen is selected right away, so you can size and turn it. The Mac app stays at build
0.0.2.9.

- **Scale:** drag a corner of the selected stroke. It keeps its shape; hold Shift to stretch it freely.
- **Turn:** drag the round handle above it to rotate it around its middle; hold Shift for 15° steps.
- **Keep drawing:** with the pen on, a drag anywhere else draws the next stroke, as before. With the pen off, click a stroke's line to select it and get the same handles.
- **Fix:** a stroke set to last 1 frame no longer shows on the next frame too after the video finishes loading.

## Earlier update (Windows, build 0.0.2.12): why a video won't open

When a video can't be opened on Windows, the app now says exactly why and what to do, instead of only "Can't open
this video". The Mac app stays at build 0.0.2.9.

- **10-bit or 4:2:2 H.264** (what many Sony, Canon and Panasonic cameras record, and some DaVinci Resolve or Premiere exports) and **ProRes**: Windows has no decoder for these. Export or convert the video to 8-bit H.264 (4:2:0) or HEVC to open it here.
- **HEVC, AV1, VP9:** these need Microsoft's free extension from the Microsoft Store; the message names which one.
- **Where it shows:** opening a video in the editor, adding a clip or a video on top, Compress, and the gallery's large preview.

## Earlier update (Windows, build 0.0.2.11): Pen in the video editor

Circle things on the video by hand, as quickly as you'd do it on a screenshot. The Mac app stays at build 0.0.2.9.

- **Draw:** **+ Add › Pen** (or press **P**), then drag on the video. The stroke shows as you draw, in its color and width. Press P or Esc to stop.
- **How long it shows:** **+ Add › Pen lasts:** **1 frame** (only the frame you draw on), ½ s, 1 s or 3 s (the default).
- **Frame by frame:** with 1 frame, circle, press → for the next frame, circle again. New strokes aren't selected, so the next one can follow at once, in the same color and width as the last.
- **Change one:** with the pen off, click a stroke's line to select it (inside its loop doesn't); drag it to move it, set its color, width and Fade or Pop in the inspector, Del deletes it, Ctrl+Z undoes. (From build 0.0.2.13 it can also be scaled and turned.)
- **Where it shows:** in the preview, the saved video and GIF, like the rest of the markup. "Pen lasts" is remembered until the app closes.

## Earlier update (Windows, build 0.0.2.10): MOV videos

MOV videos (from iPhones, Macs and cameras) now work on Windows everywhere MP4 does. The Mac app already opened them
and stays at build 0.0.2.9.

- **What:** open, edit, compress and upload `.mov` files like `.mp4`: from the gallery, the video editor, "Add videos", the upload picker and "Open with" in Explorer.
- **Uploads:** a `.mov` goes up as a QuickTime video (`video/quicktime`), so links play it in the browser where it can.
- **When one won't open:** instead of only "Can't open this video", the message says why: **ProRes** video has no decoder on Windows (convert it to H.264 or HEVC first), and **HEVC**, **AV1** or **VP9** video needs Microsoft's free extension from the Microsoft Store.

## Mac fixes (build 0.0.2.9)

- **QuickPrompts start working as soon as you allow Accessibility.** In 0.0.2.8, triggers didn't expand until the app was restarted if Accessibility was allowed after it started.
- **Your macOS Text Replacements win.** A trigger that is also one of your Text Replacements (System Settings › Keyboard › Text Replacements) is left to macOS instead of being replaced twice; the QuickPrompts window says so, and the picker still pastes it.
- **The video editor opens wide enough for its toolbar,** so the window no longer widens when Flip, Guides or Speed change.

## What's new for the Mac (build 0.0.2.8): QuickPrompts, and the video editor catches up with Windows

The Mac app now has everything Windows got in builds 0.0.2.6 to 0.0.2.8. Each feature works as described in the
sections below; on the Mac, use ⌘ where Windows uses Ctrl.

- **QuickPrompts:** type a trigger and Space in any app, or press **⌃⌥P** to pick one (Windows uses Ctrl+Alt+Space; on the Mac ⌃⌥Space switches keyboards). It needs Accessibility, which the welcome card and Settings › QuickPrompts ask for. Triggers are ignored while an input method such as Vietnamese Telex is on: switch to ABC/U.S. to type one, or use the picker. Same `quickprompts.json` and team file format as Windows.
- **Video editor:** clip bin, picture in picture and split screen, Flip, Loop (⌘L), Guides (G) and the monochrome view, speed per clip and Reverse.
- **Gallery:** move along the thin timeline at the bottom of a video tile to scrub it.

## Earlier update (Windows, build 0.0.2.8): QuickPrompts

Save the prompts and phrases you type again and again, and insert them anywhere by typing a short trigger.

- **Type a trigger, then Space:** in any app, `doitforme` followed by Space turns into your saved prompt, line breaks and all. Only Space expands, so Enter never sends a half-finished message, and triggers match whole words only.
- **Or pick one:** `Ctrl+Alt+Space` lists every prompt; type to search and press Enter to paste it where you were.
- **Team starters:** seventeen built-in prompts, among them `awaypls` and `bedtimepls` (long unattended agent runs), `interiorpls` and `archpls` (concept image sets), `workbackpls` (Working Backwards plan), `doitforme`, `reviewpls` and `bugpls` (a bug report from your last screenshot, with the picture). Turn any off, or duplicate one to change it.
- **Your own and the team's:** palette → "QuickPrompts…" to write your own (saved as you type, with a Try it box), give one its own shortcut, or point everyone at a shared `quickprompts-team.json`. Imports macOS Text Replacements and CSV.
- **Placeholders:** `{cursor}`, `{clipboard}`, `{date}`, `{time}`, `{lastcapture}` and `{lastcapture:image}`, which pastes your last screenshot after the text.
- **Your clipboard stays yours:** prompts are pasted through the clipboard, which gets back what it held, and they stay out of Windows' clipboard history.
- **What it listens to:** a welcome card explains it on first start. To spot triggers the app reads the keys you press, keeps only the last 64 characters in memory, and never saves, logs or shares them. It skips fullscreen games and apps you list. Turn it off in Settings › QuickPrompts; the picker keeps working.

## Earlier update (Windows, build 0.0.2.7)

In the video editor on Windows, each clip now has its own speed, and footage can play backwards (on the Mac from build
0.0.2.8).

### Speed per clip
- **What:** after you split a video, **Speed ▾** sets the speed of just that piece: the selected clip, else the one at the playhead. Speed up the boring part and keep the rest at 1×.
- **All at once:** **Speed ▾ › Every clip at** sets every clip to the same speed.
- **Where it shows:** the saved video, its sound (pitch kept), Save GIF, Copy clip and the preview all follow each clip's speed. The timeline still shows the footage at 1×, and the clip lane marks sped-up or slowed-down clips with `2×`, `0.5×`…

### Reverse: the end becomes the start
- **A clip:** select a clip and press **Reverse** in the toolbar: it plays end to start, picture and sound.
- **The whole timeline:** with no clip selected, Reverse turns the whole video around: the clips in the opposite order, each one backwards, with markup, captions, videos on top and the trim mirrored along with them.
- **Back:** press Reverse again (or Ctrl+Z) to play it forward. Reversed clips show `◀ reversed` on the clip lane.
- **Good to know:** reversing writes the backwards footage to a file in your temp folder first, so a long clip takes a moment; a toast shows how far along it is.

## Earlier update (Windows, build 0.0.2.6)

The video editor on Windows can now build a new video out of pieces, put a second video on top or beside it, and flip
clips (on the Mac from build 0.0.2.8).

### Clip bin: keep the pieces you cut, then arrange them into a new video
- **What:** a **Bin** lane above the clip lane holds clips taken out of the video, so you can put them back or rearrange them instead of losing them. It shows once there's more than one clip, or anything in the bin.
- **Taking out:** press Del on a clip in the clip lane, or drag it up onto the bin. The last clip stays.
- **Putting back:** drag a piece from the bin down to where it should play; a marker shows where it goes. Double-click a piece (or **Add at end**) to put it at the end.
- **For good:** Del on a piece in the bin deletes it. Ctrl+Z undoes every step. The bin is never part of the saved video.

### Picture in picture and split screen
- **Adding:** **Add ▾ › Video on top (picture in picture)…** or **Video side by side (split screen)…**. You can also drag a bin piece to the bottom lane, or drop a video file there.
- **Picture in picture:** drag the box on the video to move it; drag a corner, or use the mouse wheel over it, to resize it. Small, Medium and Large presets.
- **Split screen:** pick the half (left, right, top or bottom); **Fit** shows all of each picture, **Fill** fills each half.
- **On the timeline:** a bar on the bottom lane for each one: drag it to move it in time, drag its ends to trim it.
- **Sound:** videos on top are silent; you hear the main video. Save, Save GIF, Copy frame and the preview all show them the same way.

### Flip a clip
- **Flip ▾** next to Crop flips the selected clip (or video on top) left–right, upside down, or both. Flipped clips show ↔ / ↕ on the clip lane. Markup lying wholly on that clip is flipped with it; the crop stays as it is.

### Loop, guides and a black-and-white view
- **Loop** (next to Play, or Ctrl+L) plays the trim, or the selected clip, over and over.
- **Guides ▾** (or a right click on the video) draws the golden section, rule of thirds, phi grid or diagonals over the preview to check framing; G hides them. **Monochrome view** shows the preview in black and white. Neither is ever saved.

### Gallery: scrub a video without opening it
- Move along the thin timeline at the bottom of a video tile to see its frames; the badge shows where you are (`0:12 / 0:34`).

## Earlier update (Windows and macOS, build 0.0.2.5)

### Copy a clip or a frame, then paste it into Slack
- **Clip:** in the video editor, Shift+drag on the timeline (or press Shift+I and Shift+O) to mark the part you want, then press Ctrl+C (⌘C on the Mac). It's saved as an MP4 in your captures and put on the clipboard, so Ctrl+V in Slack, Teams or Discord attaches it. No more Save, find the file, drag it in. With nothing marked, Ctrl+C copies the clip selected in the clip lane.
- **Frame:** Ctrl+Shift+C (⌘⇧C) copies the frame on screen as a picture, with your crop, captions and markup; so does Ctrl+C when nothing is marked or selected.
- **Plays everywhere:** copied clips are H.264 + AAC MP4s, which play right in Slack and on any PC. Save, Save GIF and Save smaller write what they did before.

### Capture tray: keep capturing, then save the pictures you pick together
- **What:** Capture and annotate (Ctrl+Alt+E, ⌃⌥E on the Mac) no longer opens a new window for every capture. Captures collect in the open editor, in a strip of thumbnails along its bottom edge. Click one to annotate it, switch with Ctrl+Tab (⌃⇥), and each picture keeps its own notes and undo.
- **Saving:** tick the pictures to keep and press **Save selected**. Each is saved as its own PNG in your captures folder and shows up in the gallery. Done saves the ticked ones and closes. Closing with pictures that aren't saved asks first.
- **Every capture:** set After capture to "Open in editor" to collect every capture this way. Settings › **Collect captures in one editor** turns it off.

### Bug reports by voice: "bug start" … "bug stop"
- **What:** while you playtest with the screen recorded, say "bug start", describe the bug, then say "bug stop" (or press `Ctrl+Alt+B` / `⌃⌥B` to start and again to stop). You get one folder per bug: the screenshot with what you said written on it, a clip from 10 seconds before the bug with captions (cut when the recording stops), your narration as `voice.wav`, the game's logs from the paths you set, and `bug.md` / `bug.json`. "Copy last bug report" puts it on the clipboard for Slack.
- **Privacy:** listening is off until you turn on Settings › Bug reports › Listen for "bug start" / "bug stop". Speech is recognized on your computer. On the Mac, "Transcribe Vietnamese with Apple's servers" is a separate opt-in: it writes the narration down on the Mac when the Mac knows Vietnamese, and sends only the narration to Apple when it doesn't.

### Fixed
- **Windows, PCs without a graphics card that encodes video:** recordings and saved videos showed every frame one frame late (the picture a frame behind the sound, and the last frame out of reach in frame review). New files are right; recordings made before keep the offset.

## Earlier update (Windows and macOS, build 0.0.2.4)

### AI agents can take screenshots and record for you
- **What:** Claude Code, Codex and other AI agents that speak MCP can now use Ather Screenshot: take screenshots of the screen, a display, a window or a region; record gameplay to MP4 or GIF and mark moments while it runs; look back through a recording frame by frame or as one contact sheet; read text on screen; and find, tag and rate captures in the gallery. They can also change capture settings and run any palette command.
- **Playtesting:** ask your agent to record the game while it plays and to mark every bug it sees. Its markers are saved next to the video as review notes, and on Windows the video editor shows each one on its frame.
- **Turning it on:** it's off until you turn on Settings › AI agents › **Allow AI agents (MCP)**. Then run **Copy AI agent setup (MCP)** from the command palette and paste it into your agent. For Claude Code that's one `claude mcp add` line.
- **Privacy:** only programs on this computer that hold a private token from your settings folder can connect, and requests from web pages are refused. A notification shows when an agent connects. Agents can see your screen, so allow only agents you trust.
- **Every tool:** see [docs/AI-AGENTS.md](docs/AI-AGENTS.md).

### Compress a video or picture to fit a size
- **Two clicks:** right-click a capture in the gallery › Compress › Under 30 MB, 8 MB (Discord), 25 MB (email), 50 MB or any size you type. Pictures offer 2, 1 and 5 MB. Or use "Compress a picture or video…" in the palette for any file. While editing a video, Save smaller (in Save ▾ on Windows, next to Save GIF on the Mac) saves your edit to fit the size.
- **What you get:** a smaller copy next to the original (`<name>_small.mp4` or `.jpg`); the original stays as it is. Videos are H.264 MP4s that play in every chat app and browser, sized from the length so they land just under the limit (re-made a bit smaller if they don't). Pictures become JPEGs.

## Earlier update (macOS, build 0.0.2.3)

### Saving videos is about twice as fast, GIFs about 9 times
- **How much:** on an M4 Max, a 20-second 3K recording saves in about 2 s instead of 3.6 s, also with captions, callouts, blur and zoom; a 1080p one in 0.7 s instead of 1.5 s; a 2-minute 3K recording in about 15 s instead of 27 s. GIFs save in under half a second instead of 2.5 to 4.5 s.
- **How:** videos are saved as HEVC, longer ones in two pieces on the Mac's video encoders at once and then joined without re-encoding. GIFs are made in one pass, straight from your edits, in a few parts at once.
- **What you get:** your edits look exactly as before, as close to the original as the old files or closer. Files are often smaller; a busy short clip can come out bigger, because it keeps more detail.
- **HEVC:** the saved MP4s play in QuickTime, Safari and current browsers. On Windows they need Microsoft's HEVC Video Extensions; some older players and sites may not take them.
- **GIFs:** the same size and length as before. During a fast zoom a frame can sit a moment earlier or later than before.

## Earlier update (Windows, build 0.0.2.3)

### Review recordings frame by frame, with notes
- **Every frame:** ←/→ now step exactly one frame of the video, also in 60 fps recordings (before, a step skipped every other frame). The readout under the video shows `0:12:37 · frame 757 · 60 fps`; Ctrl+G goes to a frame or a time; J/K/L play backward and forward at 0.25×, 0.5× or 1× without skipping frames; zoom the timeline down to single frames and the video up to 8× to see every pixel.
- **Notes:** press M to leave a note on the frame on screen (Note, Issue, Question or Looks good; resolved or open; pinned to a spot). They're kept next to the video in `<video>.notes.json`, listed beside the video, and copied as text with one click.
- **Review video:** Save ▾ › Save review video (Ctrl+Alt+S) makes an MP4 for the other team: a summary card, the timecode and frame number in the corner, and each note's frame held for 3 seconds under its note. A notes list and a contact sheet picture are saved next to it.
- **Saving is unchanged:** Save and Save GIF make exactly the same videos as before.

## Earlier update (Windows, build 0.0.2.2)

### Saving videos is much faster
- **How much:** saving from the video editor is about 36 times faster than before. A 20-second 1440p recording saves in about a second instead of half a minute; with captions, callouts, blur and zoom, in about 1.5 s instead of more than a minute. A 5-minute 1080p recording saves in about 7 s.
- **GIFs:** about 25 to 45 times faster too.
- **How:** the video is decoded on the graphics card, the frames are drawn on all your processor's cores, only the parts your edits change are redrawn, and longer videos are encoded in pieces on several hardware encoders at once, then joined without re-encoding.
- **What you get is the same:** your edits look exactly as before. Without a graphics card that encodes video, saving still works the usual way.
- **Crops:** a saved crop can sit one pixel up or left of where you dragged it, so its colors go to the encoder as they were recorded.

## What's new in 0.0.2

### Updates from inside the app
- **Checking:** Ather Screenshot looks for a new version a minute after it starts and then once a day, and tells you once when there is one. "Check for updates…" in the tray menu or the palette checks right away.
- **Installing:** click the notification, or **Update to version …** in the tray. The new version downloads in the background (about 3 MB), is checked (size, SHA-256 and the version inside it), swapped in, and the app restarts. Settings, saved captures and the gallery stay. If anything goes wrong, you keep the version you have.
- **When it waits:** it waits while you record, select a region, run a scrolling capture or have an editor open. It asks before closing pinned screenshots.
- **Turning it off:** use Settings › Updates. It only ever downloads from this repository's GitHub releases.

### Your game controller in recordings
- **Turning it on:** use **Show game controller** (Settings › Recording, or the palette) to draw a connected controller in a corner of the video, like OBS's Input Overlay. Nothing is drawn while no controller is connected.
- **What it shows:** the sticks move, triggers fill and buttons light up as you play: a white controller with orange-lit sticks and colored A/B/X/Y.
- **Settings:** choose the corner, and the **opacity** (10–100%) so the game shows through.
- **Controllers:** works with Xbox-style (XInput) controllers. PlayStation controllers work through Steam Input or DS4Windows.

### Edit pictures and videos from anywhere
- **Explorer:** right-click a picture or video › **Edit with Ather Screenshot**, or use **Open with**. You can also use "Open a picture or video to edit…" in the tray. Videos open in the video editor.
- **Your files stay as they were:** edits are saved as new files in your captures.
- **Phone videos** recorded sideways now show upright everywhere: preview, saved video and thumbnails.
- **More formats:** MP4, MOV, M4V, WMV, AVI and MKV, also in the gallery's import.

### Join several videos into one
- **Adding clips:** in the video editor, **Add › Video clip…** (Ctrl+O) or drop video files on it to add them after the current clip. Videos of a different shape get black bars.
- **The clip lane:** a clip lane appears once there are two or more clips. Drag a clip to reorder it, and drag a selected clip's edges to trim it.
- **Splitting:** **S** splits at the playhead, so you can cut out a middle part. A clip's row also has Earlier, Later and Remove.
- **Your edits follow:** captions, callouts, blur and zoom move with the footage they're on. Undo covers all of it, and auto captions work across the clips.

### Fixes and polish
- **Clip lane:** fixed a crash when pressing Delete or Undo while dragging a clip. Fixed a clip's left edge being impossible to grab, and the playhead knob being taken over by the clip lane.
- **Video editor:**
  - Very short clips no longer stretch past their file when you click an edge.
  - Undo during playback keeps your place.
  - Auto captions land on the right footage even if you rearranged clips while they ran.
- **Unreadable files:** a video the PC can't decode (for example HEVC without the Windows extension) is refused when you add it, instead of breaking the whole edit. Sound that can't be decoded no longer saves as a silent track.
- **Preview:**
  - Plays straight through a split of the same video.
  - Skips a clip that can't play.
  - Shows non-square-pixel video the same way as the saved file.
- **Gallery:** existing phone videos are measured again once, so they get upright tiles.
- **Controller overlay:** costs less per frame, and ignores presses made while a recording is paused.

## Checksums

`SHA256SUMS.txt` lists the SHA-256 of the setup exe and the portable zip.
