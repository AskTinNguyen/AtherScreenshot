# Ather Screenshot for macOS

Native Swift/AppKit port of the Windows app: a menu-bar agent that uses ScreenCaptureKit for capture and recording, Vision for OCR, AVFoundation for MP4, ImageIO for GIF and Carbon for global hotkeys. It has no dependencies, needs macOS 14 or later, and builds to a ~1.6 MB binary.

## Download

[AtherScreenshot-0.0.2-macOS.dmg](https://github.com/AskTinNguyen/AtherScreenshot/releases/download/v0.0.2/AtherScreenshot-0.0.2-macOS.dmg) — macOS 14 or later, Apple silicon and Intel ([all files](https://github.com/AskTinNguyen/AtherScreenshot/releases/tag/v0.0.2)). Later versions install from inside the app (see Updates). Open the DMG and drag Ather Screenshot to Applications. The build is ad-hoc signed, not notarized, so the first launch is blocked: open System Settings › Privacy & Security and click "Open Anyway" (or run `xattr -dr com.apple.quarantine "/Applications/Ather Screenshot.app"`). Then allow Screen Recording when asked.

## Build

```
./build.sh            # release → build/Ather Screenshot.app
./build.sh debug
./build.sh package    # universal arm64 + x86_64, plus dist/*.zip (the update), *.dmg, SHA256SUMS.txt
./build.sh publish    # package, then add the Mac side to the GitHub Release v<version> (needs gh; owner only)
xcrun swift test      # unit tests; ATHER_TEST_OUT=<dir> also renders the editor, palette, toast and settings to PNGs
```

Saving speed: `AtherScreenshot --bench-export <outDir> [tap] <clips…>` exports each clip in the same scenarios as the Windows bench (plain, edits, speed2, captions, light, long, gif) and prints time, frames and how each export ran; `tap` keeps frame hashes for `AtherScreenshot --bench-compare <dirA> <dirB>`. `ATHER_BENCH_ONLY=<scenario>`, `ATHER_ENCODERS=n` and `ATHER_GIF_PARTS=n` narrow or change a run.

Requires Xcode (or the Command Line Tools). The version comes from `../src/version.h`, shared with the Windows build: `ATHER_VERSION_STR` is `CFBundleShortVersionString` (0.0.2) and `ATHER_BUILD_STR` is `CFBundleVersion` (0.0.2.9), which the updater compares. A re-release raises only the build. Builds are ad-hoc signed; set `SIGN_IDENTITY="Developer ID Application: …"` (and `NOTARY_PROFILE` for `package`) to sign and notarize.

## Permissions

- **Screen & System Audio Recording** (required): macOS asks on first capture. Ad-hoc builds get a new signature on every rebuild, so macOS may ask again after rebuilding. Sign with a stable identity to avoid that.
- **Accessibility**: only for scrolling capture (it posts scroll events), for showing keystrokes in recordings, for QuickPrompts (spotting triggers and pasting), and for window layouts (moving other apps' windows).
- **Microphone**: for meeting recordings ("Record me"), when "Record microphone" is on for screen recordings (macOS 15 or later), or for bug reports' voice commands.
- **Speech Recognition**: for meeting transcripts on macOS 14–15 (macOS 26 and later transcribe without asking), for Auto captions, and for bug reports' voice commands when you turn them on.

## Default shortcuts

macOS reserves ⌘⇧3/4/5, so the defaults use ⌃⌥:

| Shortcut | Action |
|---|---|
| ⌃⌥K | Command palette (every command; ⌘K inside closes it) |
| ⌃⌥4 | Capture region |
| ⌃⌥3 / ⌃⌥⇧3 | Capture all displays / current display |
| ⌃⌥W | Capture active window |
| ⌃⌥E | Capture region and annotate |
| ⌃⌥S | Scrolling capture |
| ⌃⌥U | Capture region and upload |
| ⌃⌥T | Capture text (OCR) |
| ⌃⌥H | Capture history |
| ⌃⌥5 / ⌃⌥G | Record MP4 / GIF (press again to stop) |
| ⌃⌥B | Bug report: start / stop |
| ⌃⌥M / ⌃⌥⇧M | Record meeting audio: start / stop, mark a moment |
| ⌃⌥P | Insert a QuickPrompt (⌃⌥Space is macOS's keyboard switch) |
| ⌃⌥← → ↑ ↓ | Window: left, right, upper, lower half |
| ⌃⌥↩ / ⌃⌥C / ⌃⌥⌫ | Window: maximize, center, restore |
| ⌃⌥⇧ U I J K · D F G · E R T | Window: quarters · thirds · two thirds |
| ⌃⌥⌘← / ⌃⌥⌘→ | Window: to the previous / next display |

All shortcuts can be changed in Settings. Settings live in UserDefaults (`com.ather.screenshot`) under the same key names as `settings.ini`, so `defaults write com.ather.screenshot Uploader s3` works.

## QuickPrompts

Type a saved prompt's trigger and Space in any app, or press ⌃⌥P to pick one; palette → "QuickPrompts…" to edit them. Same `quickprompts.json` and team file as Windows (see the main README). Code: `QuickPrompts.swift` (model, matcher, placeholders, starters), `QuickPromptsMac.swift` (key tap and paste), `QuickPromptsUI.swift`.

## Editor extras

- **Insert image (I):** drop a screenshot from the gallery or Finder onto the editor, paste one with ⌘V, or press I to pick from recent captures. It becomes a layer: drag to move, drag a corner to resize (⇧ for free resize), ⌘] / ⌘[ to bring forward or send back, and right-click for rounded corners, shadow, border and opacity. Blur and pixelate apply to layers too. Everything is flattened when you save.
- **Canvas (K):** drag any edge to add space around the screenshot (⌥ moves both sides), or use Space below, Space right and Even margin. The space is filled with the screenshot's edge color, white, black or transparent. Text wraps at the canvas edge, so notes in the margin stay on the image.
- **Rotate (⌘⇧R right, ⌘⇧L left):** turns the picture 90°, or use the toolbar's rotate button (⌥-click turns left). The crop, added space and annotations turn with it; text and step numbers stay upright. With an inserted picture or a collage screenshot selected, only that one turns (also in its right-click menu); click an empty spot with Select to turn the whole picture again. Blur and pixelate boxes belong to the canvas, so check them after turning, moving or resizing a single picture under them.
- **Collage (⌘G in the gallery):** select two or more screenshots and press Collage. Choose a layout (auto, grid, row, column, feature), gap, margin, background, corners, shadow and size (fit, 1920 px wide, square). Drag one screenshot onto another to swap them; everything else in the editor works on top.
- Saved results join the gallery: edits are tagged "edited" and keep the original's metadata; collages are tagged "collage" and keep the tags and collections their screenshots share. Both list the screenshots they include.
- **Capture tray:** captures for the editor (⌃⌥E, or After capture = Open the editor) collect in one editor instead of opening a window each. From two pictures on, a strip of thumbnails runs along the bottom.
  - **Switching:** click a thumbnail, or press ⌃⇥ / ⌃⇧⇥ (⌘} / ⌘{) for the next or previous picture.
  - **Each picture keeps its own notes:** annotations, crop, added space and undo stay with their picture.
  - **Ticks:** new captures come ticked. **Save selected (n)** saves the ticked ones that aren't saved yet. Done saves them, copies the current picture and closes.
  - **Closing:** with pictures that aren't saved it asks: Save Selected and Close, Close Without Saving or Cancel.
  - **Marks:** a white dot means unsaved changes, "✓ Saved" means saved, and × (on hover) removes a picture.
  - **Limits and setting:** up to 100 pictures. Settings › General › **Collect captures in one editor** (`Tray`) turns it off. To collect every capture, set After capture to Open the editor. Files opened from the gallery or Finder, and collages, keep their own windows.

## Video editor

Opening an MP4 (from the gallery, the "Video saved" notification, or Open recent) opens a small editor instead of a player:

- **Trim:** drag the yellow handles on the timeline, or press I and O at the playhead.
- **Crop:** press C and drag on the video; pick Free, 16:9, 4:3, 1:1 or 9:16 to keep a shape.
- **Speed ▾** 0.5–4× (audio keeps its pitch) for the selected clip, else the one at the playhead; **Every clip at** sets them all. The saved video, its sound, Save GIF, Copy clip and the preview follow each clip's speed; the timeline still shows the footage at 1×, and the clip lane marks `2×`, `0.5×`. **Mute** removes the sound.
- **Captions:** T adds one at the playhead; type in the field, drag it on the timeline to move it or its edges to retime it, choose top, middle or bottom and the text size. **Auto captions** transcribes the speech with macOS speech recognition (on this Mac when supported) and splits it into short captions.
- **Markup (Add ▾):** text, speech bubbles, emoji (quick picks or the full emoji picker), arrows, boxes, ellipses, step numbers, blur or pixelate (to hide private info for a stretch of time), zoom (smoothly zooms into a box, shown while playing) and full-screen title cards. Each item has its own bar on the timeline: drag to move, drag its edges to retime. On the video, drag to move and drag the handles to resize. Shortcuts: A arrow, R box, E emoji, N step, X blur, Z zoom.
- **Animation:** one menu per item. "Auto" picks a sensible style for the kind (arrows and boxes draw on, emoji and bubbles pop, text slides up, title cards fade); or choose Fade, Pop, Scale, Slide up, Wipe, Blur in, Draw on or Typewriter, which plays in and out. Optional while on screen: Pulse, Bounce, Shake or Ping. Advanced: a different exit, and apply to all items of the same kind. ▶ replays the item.
- **Captions ▾** sets captions for the whole video: look (pill, outline or bar), animation, size (five steps), text color, box or outline color, and highlighting the spoken word (auto captions). The same style controls show when a caption is selected.
- Drag a caption on the video to place it anywhere; Top, Middle and Bottom snap it back to a preset.
- The preview and the export use the same frame renderer, so what you see is what's saved.
- **Copy a clip or a frame:** ⇧-drag on the timeline (or ⇧I and ⇧O at the playhead) marks a range: a lime band with its length, on whole frames inside the trim; drag its edges to change it, Esc or a click outside clears it. ⌘C saves that part of the edit as an H.264 + AAC MP4 in your captures (stacked with the original) and puts the file on the clipboard, so ⌘V in Slack attaches it. With nothing marked, ⌘C copies the clip selected in the clip lane, or else the frame on screen; ⌘⇧C always copies the frame (PNG and TIFF, at the video's size, with crop, captions and markup). The Copy menu next to Save has both.
- **Save** (⌘S) writes a new MP4 (HEVC, which plays in QuickTime, Safari and current browsers; Windows needs the free HEVC extension); **Save GIF** (⌘⇧S) writes a GIF. The original stays untouched, and the result stacks with it in the gallery.

- **Any video:** open MP4, MOV, M4V or anything else AVFoundation reads (Open With in Finder, the palette's "Open a picture or video to edit…", or `AtherScreenshot edit <file>`). Phone videos stored sideways play, export and show in the gallery upright. A file whose frames this Mac can't decode is refused instead of opening blank.
- **Save smaller** (next to Save GIF): Under 30 / 8 / 25 / 50 MB or Other size… saves the edit (trim, crop, speed, captions, markup) as a new MP4 in your captures that fits the size, the same way Compress does.
- **Compress:** right-click a video or picture in the gallery › Compress › Under 30 / 8 / 25 / 50 MB (pictures: 2 / 1 / 5 MB) or Other size…, or the palette's "Compress a picture or video…". It writes `<name>_small.mp4` (H.264 + AAC, at a bit rate worked out from the size and the length, scaled to at most 1920 px) or `<name>_small.jpg` next to the original, and tries again smaller if it came out over. See "Compress to a smaller file" in the main README.
- **Reverse:** with a clip selected, plays that clip end to start (picture and sound); with none, turns the whole timeline around (clips in the opposite order, each backwards, with markup, captions, videos on top and the trim mirrored). Press it again or ⌘Z to play forward. The backwards footage is written to `ather-reversed/` in the temp folder first, with a progress toast; reversed clips show `◀ reversed`.
- **Flip ▾** (next to Crop) mirrors the selected clip (or video on top), else the clip at the playhead: left–right, upside down, or both. Markup lying wholly on that clip flips with it; the crop stays. The clip lane shows ↔ / ↕.
- **Clip bin:** with more than one clip (or anything in it) a Bin lane sits above the clip lane. ⌫ on a clip, or dragging it up, takes it out (the last clip stays); drag a piece back down to where it should play (a marker shows where), double-click it or use Add at end; ⌫ in the bin deletes it. ⌘Z undoes each step; the bin is never saved.
- **Videos on top:** Add ▾ › Video on top (picture in picture)… or Video side by side (split screen)…, a bin piece dragged to the bottom lane, or a video dropped there. Drag the box to move it; drag a corner or scroll over it to size it (Small, Medium, Large in its row). A split takes the left, right, top or bottom half, Fit or Fill. Its bar on the bottom lane moves it in time; its ends trim it. Videos on top are silent; Save, Save GIF, Copy clip, Copy frame and the preview all draw them.
- **Loop** (next to Play, or ⌘L) plays the selected clip, or the trim, over and over.
- **Guides ▾** (or a right click on the video): golden section, rule of thirds, phi grid, diagonals, Show all; G hides them and brings them back. **Monochrome view** shows the preview in black and white. Neither is ever saved.
- **Join videos:** Add ▾ › Video clip… (⌘O) or drop videos on the editor to add them after the selected clip. Any shape works: each clip is fitted into the first video's frame with black bars. With two or more clips a clip lane appears above the thumbnails: click selects a clip, drag reorders it, and drag a selected clip's edge to trim it. The clip row offers Split at playhead (S), Earlier, Later and Remove. Captions and markup stay on their footage when clips move, split or go.

Space plays, ⌘L loops, G guides, ←/→ step a frame (⇧ a second), S splits, ⌫ takes a clip to the bin, ⇧-drag or ⇧I/⇧O mark a range, ⌘C copies it (or the selected clip, or the frame), ⌘⇧C copies the frame, ⌫ deletes the selected item, ⌘Z undoes, Esc cancels a drag, then clears the range.

## Meetings

⌃⌥M records a call's sound: system audio (everyone else; ScreenCaptureKit, audio only, optionally one app) and the microphone (you; AVCaptureSession, any input) as two AAC tracks that start at the same host time, mixed at Stop into `meeting.m4a`. Then each track is transcribed on the Mac (`SpeechTranscriber` on macOS 26+, else on-device `SFSpeechRecognizer` in 55 s pieces), merged into lines per speaker with echo removed, and summarized by the on-device Apple Intelligence model when available (`FoundationModels`, weak-linked). The Meetings window plays it, shows the transcript as an editor (click a word, ⇧-click, ⌫ cuts; Clean up removes fillers, repeats and long pauses; Play the edit skips cuts) and exports `edited.m4a` (10 ms fades, optional Enhance) and transcripts. Cuts are a list in `meeting.json`; the audio files are never changed. `transcript.json` is rewritten with every save for agents. Code: `Meeting.swift` (model, store, transcript lines, exports, waveform), `MeetingRecorder.swift`, `MeetingTranscribe.swift` (speech, AI, pipeline), `MeetingEdit.swift` (cuts, clean-up, export, Enhance, transcript.json), `MeetingsWindow.swift`, `MeetingHUD.swift`, `MeetingDetector.swift` (call detection, settings rows), `MeetingAgent.swift` (MCP tools). Decisions: `docs/intent/meeting-recorder/DECISIONS.md`.

## Window layouts

Magnet-style window snapping; what it does is in the main README under "Window layouts (Mac)". Layouts are rectangles on a 24 × 12 grid (12 × 24 on portrait displays). Code: `WindowSnap.swift` (geometry, trigger areas, defaults, Magnet import, the file), `WindowSnapMac.swift` (Accessibility, drags, preview, green-button menu), `WindowLayoutsUI.swift` (editor). Drags are followed with AppKit event monitors that only listen, so a drag is never delayed; the window server says whether a window really moves with the pointer.

Checked with real windows by `open -n "build/Ather Screenshot.app" --args --snap-check <dir>`: it opens test windows over a plain backdrop, posts mouse and key events, and writes `results.txt`. It waits until the Mac has been idle for 30 seconds, uses the mouse for about a minute, and only ever presses on its own windows.

## Bug reports

For playtests, as on Windows (see "Bug reports" in the main README): say "bug start", describe the bug, say "bug stop", or press ⌃⌥B to start and again to stop. Each bug becomes a folder in `Bugs` in your captures: `bug.png` (the screenshot with what you said on a bar), `screenshot.png`, `clip.mp4` from 10 s before "bug start" (cut when the recording stops, H.264, with captions), `voice.wav`, the game's logs, `bug.md` and `bug.json`. "Copy last bug report" and "Open bug reports folder" are in the palette.

- **Listening** (Settings › Bug reports › Listen for "bug start" / "bug stop", `VoiceCommands`) is off by default. It asks for the Microphone and Speech Recognition once, recognizes on this Mac only, and the menu-bar menu says "Listening for “bug start”" while it's on. A Mac without on-device recognition says so, and ⌃⌥B still works.
- **Game log paths** (`LogPaths`): files, folders or wildcards separated by `;`, e.g. `~/Library/Logs/MyGame/*.log`. `~`, `$NAME` and `%NAME%` are expanded.
- **Transcribe Vietnamese with Apple's servers** (`CloudVietnamese`, off by default, Mac only): at "bug stop", `voice.wav` is transcribed as Vietnamese on this Mac when it can do that on the device, and only otherwise sent to Apple's speech recognition (just `voice.wav`). What comes back becomes the description and the captions. If that fails, the bug keeps what was recognized on the Mac, and `bug.json` says why. With it off, nothing is ever sent.

## Game controller in recordings

Settings › Recording › Show game controller (or "Show game controller in recordings" in the palette) draws the first connected controller into a corner of recordings: sticks, triggers, bumpers, D-pad, face buttons and View/Menu light up as you use them. Xbox, PlayStation (shown as ✕○□△) and MFi pads work through the GameController framework. It's only in the video, never on screen, and nothing is drawn while no controller is connected. The corner and opacity settings appear once it's on.

## Updates

The app checks the GitHub Release a minute after launch and then daily (Settings › Updates), or now with "Check for updates…". A new build is announced once; click the notification, or "Update to version …" in the menu-bar menu. It never installs during a recording, a capture or with an editor open, and asks before closing pinned screenshots. The download must come from this repository over HTTPS and match its size, SHA-256, bundle id, build and signature. The app then quits, a helper swaps the bundle and relaunches it. If anything fails, the current version keeps running and the download page is offered. Run from Applications: a copy started from the disk image can't replace itself.

## Capture gallery (⌃⌥H)

An Eagle-style library for everything in the captures folder. Metadata lives in `~/Library/Application Support/AtherScreenshot/library.json` (feature prints in `features.plist`); the image files are never modified.

- **Organize:** tags (T), collections (F, or drag captures onto a collection). A capture can be in several collections, and a collection can add tags automatically to everything dropped into it. Smart folders save the current search and filters as a live folder. Also star ratings (1–5, 0 clears), comments, batch rename (`{n} {name} {date} {app}`), and Duplicates (identical or near-identical captures, with "keep newest, trash the rest").
- **Search:** text (file name, OCR text, tags, comments, source app, window title), plus filters for type, tags (all/any/untagged), rating, color, shape (landscape, portrait, square, panorama, long page), minimum dimensions, date, file size and source app. **Find similar** is a reverse image search using Vision feature prints.
- **Layout:** the window is just your captures under one floating toolbar (scope menu, search, filters, view options). Filter chips appear only while a filter is active, and an action bar floats in while something is selected. The sidebar (⌃⌘S) and the details inspector (⌘I) are hidden until you ask for them.
- **Browse:** justified, grid or list layout; pinch or ⌘+/⌘− for thumbnail size. Sort by date, name, size, dimensions, rating or random (shuffle). The inspector shows tags, rating, comment, collections, color palette (click a color to search by it), info and OCR text. Space opens a full-window preview with zoom, playback for GIFs and videos, ←/→ navigation and a slideshow. Drag captures out to other apps, or drop files in to import them.
- **Suggested tags:** each capture gets suggestions from its source app, the text in it, its shape and colors (code, terminal, error, chat, email, design, web, receipt, login, dashboard, mobile, dark…). They're searchable right away; click one to add it, right-click to stop suggesting it, or turn on Settings › Gallery › Tag captures automatically.
- **Search by meaning:** words also match related words (on-device word model plus a screenshot vocabulary: "graph" finds charts, "login" finds sign-in screens), and phrases like "yesterday" or "last week" filter by date. Related matches come after exact ones.
- **Versions:** an edited capture stacks with its original; the badge shows how many versions there are and opens the stack. C compares two captures (or an edit with its original) with a before/after slider or side by side.
- **Indexing:** dimensions, palette, perceptual hash, feature print and OCR text are computed in the background; a small progress ring shows in the toolbar. Captures remember which app and window they came from.

| Key | Action |
|---|---|
| Space | Preview (←/→ next/previous, Space/Esc close) |
| T / F | Add tags / add to collection |
| 1–5, 0 | Rate / clear rating |
| ↩ | Annotate or open |
| ⌘F or / | Search |
| ⌘A, ⇧-arrows, ⌘/⇧-click | Select several |
| ⌘C ⌘T ⌘P ⌘R ⌘U ⌘O ⌘⌫ | Copy, copy text, pin, rename/batch rename, upload, show in Finder, Trash |
| ⌘⇧S | Save the filters as a smart folder |
| ⌘I / ⌃⌘S | Toggle the inspector / sidebar |
| ⌘+ ⌘− | Thumbnail size |
| ⌘/ or ? | Keyboard shortcuts |
| ⌘K | All actions |

## Differences from Windows

- In the editor, ⌘ replaces Ctrl (⌘Z, ⌘C, ⌘S, ⌘P, ⌘R redact, ⌘E styled export, ⌘K commands). Single-key tools, 1–8 colors, `[` `]` sizes and ↩ Done are unchanged. The capture tray switches pictures with ⌃⇥ / ⌃⇧⇥ (as on Windows) or ⌘} / ⌘{ (Ctrl+PageDown / Ctrl+PageUp on Windows).
- History became the capture gallery above (⌘⌫ moves to Trash, ⌘O shows in Finder).
- System audio and microphone are recorded as two AAC tracks instead of one mixed track.
- A recorded region that spans displays is clamped to the display under its center.
- The game controller overlay reads Xbox, PlayStation and MFi pads directly (Windows uses XInput: Xbox and compatible pads).
- Bug reports listen with on-device speech recognition (Windows uses Windows speech recognition), transcribe the narration as Vietnamese when you allow it (on the Mac when it can, otherwise with Apple's servers), and save the bug's Issue note with the recording for the Windows video editor.
- Updates replace the app bundle (Windows replaces the exe).
- There is no installer: drag the app to /Applications. "Launch at login" uses SMAppService.

## Command line and URL scheme

```
"Ather Screenshot.app/Contents/MacOS/AtherScreenshot" region|fullscreen|monitor|window|last|scroll|ruler|ocr|color
     record|gif|recordwindow|stop|pause|history|palette|folder|settings|quit [--pin|--edit|--upload|--redact|--ocr] [--delay N]
AtherScreenshot edit|pin|upload <file>
AtherScreenshot snap <layout>      (left, "top right", maximize, center, restore…, for the window in use)
open "atherscreenshot://region?pin"
```

If the app is already running, the command goes to that instance.

Commands typed in a terminal run directly. Commands from `atherscreenshot://` links (which any web page can open) or from tools without a terminal (Shortcuts, Raycast, cron…) ask for confirmation first. They can never upload, or open, pin or edit files, even when "After capture" is set to upload.

## AI agents (MCP)

Claude Code, Codex and other MCP clients can take screenshots, record (with markers), look through recordings, read on-screen text and search the gallery. Turn on Settings › AI agents › Allow AI agents (MCP), then run "Copy AI agent setup (MCP)" from the palette and paste it into your agent, e.g.:

```
claude mcp add ather-screenshot -- "/Applications/Ather Screenshot.app/Contents/MacOS/AtherScreenshot" --mcp
```

`--mcp` is a stdio server that relays to the running app (and opens it in the background if needed). The app itself listens on 127.0.0.1:47821 (`AgentPort`) and needs the token in `~/Library/Application Support/AtherScreenshot/agent-token`. Window captures work even when the window is covered; coordinates are screen points. See [../docs/AI-AGENTS.md](../docs/AI-AGENTS.md) for every tool. Code: `MCP.swift` (protocol, server, bridge) and `Agent.swift` (the tools).

## Layout (`Sources/AtherScreenshot`)

`App` (commands, menu bar, hotkeys, capture pipeline, CLI) · `Capture` (ScreenCaptureKit snapshots, window list) · `Overlay` (region, window, color, ruler) · `Editor` + `Annotations` · `Collage` (layouts) · `VideoEditor` (trim, crop, speed, captions, markup and clip lane UI) · `VideoSequence` (clips, the one list of media types, the sequence composition and its compositor) · `VideoRender` (frame renderer for preview and export) · `Gamepad` (controller input and drawing) · `Updater` (manifest, download, verify, swap) · `Smart` (suggested tags, related-word search) · `Library` (gallery metadata, indexer, filters) · `Gallery` · `Recorder` (MP4/GIF, countdown, control bar, click/key and controller overlays) · `BugReport` (bug reports: the bug logic, voice commands, bundle, logs, clip) · `Scroll` · `OCR` (Vision, redaction) · `Upload` (Imgur, custom, S3 SigV4) · `Palette` · `Pin` · `Toast` · `SettingsWindow` · `Hotkeys` · `Logo` · `Output`.
