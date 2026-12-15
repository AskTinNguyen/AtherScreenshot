import Foundation

enum Cmd: String, CaseIterable {
    case palette = "CommandPalette"
    case region = "CaptureRegion"
    case regionEdit = "CaptureRegionEdit"
    case recordVideo = "RecordVideo"
    case recordGif = "RecordGif"
    case stopRecording = "StopRecording"
    case recordWindow = "RecordWindow"
    case pauseRecording = "PauseRecording"
    case bugReport = "BugReport"
    case recordMeeting = "RecordMeeting"
    case markMeeting = "MarkMeetingMoment"
    case pauseMeeting = "PauseMeeting"
    case meetings = "Meetings"
    case openAudio = "OpenAudioToEdit"
    case collectRecorder = "CollectFromRecorder"
    case recordOnRecorder = "RecordOnRecorder"
    case copyLastBug = "CopyLastBugReport"
    case openBugsFolder = "OpenBugReportsFolder"
    case ruler = "ScreenRuler"
    case toggleSystemAudio = "ToggleSystemAudio"
    case toggleMic = "ToggleMicrophone"
    case toggleClicks = "ToggleShowClicks"
    case toggleKeys = "ToggleShowKeys"
    case toggleGamepad = "ToggleShowGamepad"
    case regionRedact = "CaptureRegionRedact"
    case renameLast = "RenameLastCapture"
    case toggleAutoRedact = "ToggleAutoRedact"
    case regionUpload = "CaptureRegionUpload"
    case uploadLast = "UploadLastCapture"
    case uploadFile = "UploadFile"
    case history = "History"
    case scrolling = "CaptureScrolling"
    case editLast = "EditLastCapture"
    case openImage = "OpenImageInEditor"
    case compressFile = "CompressFile"
    case insertQuickPrompt = "InsertQuickPrompt"
    case openQuickPrompts = "OpenQuickPrompts"
    case newQuickPrompt = "NewQuickPrompt"
    case newQuickPromptFromClipboard = "NewQuickPromptFromClipboard"
    case toggleQuickPrompts = "ToggleQuickPrompts"
    case fullscreen = "CaptureFullscreen"
    case monitor = "CaptureMonitor"
    case window = "CaptureWindow"
    case lastRegion = "CaptureLastRegion"
    case regionPin = "CaptureRegionPin"
    case ocr = "CaptureText"
    case colorPicker = "PickColor"
    case regionDelayed = "CaptureRegionDelayed"
    case fullscreenDelayed = "CaptureFullscreenDelayed"
    case pinLast = "PinLastCapture"
    case copyLast = "CopyLastCapture"
    case openLast = "OpenLastCapture"
    case openFolder = "OpenCapturesFolder"
    case closeAllPins = "CloseAllPins"
    case toggleClipboard = "ToggleCopyToClipboard"
    case toggleSave = "ToggleSaveToFile"
    case toggleCursor = "ToggleCaptureCursor"
    case toggleLogin = "ToggleLaunchAtLogin"
    case windowLayouts = "WindowLayouts"
    case toggleSnapDrag = "ToggleSnapByDragging"
    case settings = "EditSettings"
    case checkUpdates = "CheckForUpdates"
    case toggleAgents = "ToggleAiAgents"
    case copyAgentSetup = "CopyAiAgentSetup"
    case about = "About"
    case quit = "Quit"
}

struct CmdDef {
    let cmd: Cmd
    let title: String
    let keywords: String
    let icon: String          // SF Symbol
    let hotkey: String        // default shortcut
    let capture: Bool         // needs other UI out of the way before it runs
}

// macOS reserves ⌘⇧3/4/5 for its own screenshot tool, so the defaults live on ⌃⌥.
let kCmds: [CmdDef] = [
    CmdDef(cmd: .palette, title: "Command palette", keywords: "", icon: "command", hotkey: "Ctrl+Alt+K", capture: false),
    CmdDef(cmd: .region, title: "Capture region", keywords: "screenshot snip area select crop window", icon: "crop", hotkey: "Ctrl+Alt+4", capture: true),
    CmdDef(cmd: .regionEdit, title: "Capture region and annotate", keywords: "edit editor draw arrow markup blur", icon: "pencil.tip.crop.circle", hotkey: "Ctrl+Alt+E", capture: true),
    CmdDef(cmd: .recordVideo, title: "Record screen (MP4)", keywords: "video screencast capture movie", icon: "record.circle", hotkey: "Ctrl+Alt+5", capture: true),
    CmdDef(cmd: .recordGif, title: "Record GIF", keywords: "animation animated screencast", icon: "photo.stack", hotkey: "Ctrl+Alt+G", capture: true),
    CmdDef(cmd: .stopRecording, title: "Stop recording", keywords: "finish end save video gif", icon: "stop.circle", hotkey: "", capture: false),
    CmdDef(cmd: .recordWindow, title: "Record a window (follows it)", keywords: "video mp4 app track follow", icon: "macwindow.badge.plus", hotkey: "", capture: true),
    CmdDef(cmd: .pauseRecording, title: "Pause / resume recording", keywords: "break hold continue", icon: "pause.circle", hotkey: "", capture: false),
    CmdDef(cmd: .bugReport, title: "Bug report: start / stop", keywords: "bug issue playtest report voice clip logs game qa", icon: "ladybug", hotkey: "Ctrl+Alt+B", capture: true),
    CmdDef(cmd: .recordMeeting, title: "Record meeting audio: start / stop", keywords: "meeting call zoom teams meet slack facetime audio sound voice podcast transcript notes minutes record", icon: "waveform.circle", hotkey: "Ctrl+Alt+M", capture: false),
    CmdDef(cmd: .markMeeting, title: "Mark this moment in the meeting", keywords: "meeting marker flag bookmark important highlight", icon: "flag", hotkey: "Ctrl+Alt+Shift+M", capture: false),
    CmdDef(cmd: .pauseMeeting, title: "Pause / resume meeting recording", keywords: "meeting break hold continue audio", icon: "pause.circle", hotkey: "", capture: false),
    CmdDef(cmd: .meetings, title: "Meetings (recordings, transcripts, audio editor)", keywords: "meeting call transcript notes summary audio edit podcast library list play", icon: "waveform", hotkey: "", capture: false),
    CmdDef(cmd: .openAudio, title: "Open audio to edit…", keywords: "audio podcast voice memo m4a mp3 wav edit transcribe clean filler words import", icon: "waveform.badge.plus", hotkey: "", capture: false),
    CmdDef(cmd: .recordOnRecorder, title: "Boya Notra Neo: start / stop recording on it", keywords: "boya notra neo voice recorder record start stop remote dictaphone", icon: "record.circle.fill", hotkey: "", capture: false),
    CmdDef(cmd: .collectRecorder, title: "Collect recordings from Boya Notra Neo: start / stop", keywords: "boya notra neo voice recorder bluetooth pull import transfer device dictaphone ogg meeting transcript", icon: "record.circle", hotkey: "", capture: false),
    CmdDef(cmd: .copyLastBug, title: "Copy last bug report", keywords: "bug clipboard paste slack files clip logs", icon: "doc.on.doc", hotkey: "", capture: false),
    CmdDef(cmd: .openBugsFolder, title: "Open bug reports folder", keywords: "bug finder directory files bundles", icon: "folder", hotkey: "", capture: false),
    CmdDef(cmd: .ruler, title: "Screen ruler", keywords: "measure pixels distance size length angle", icon: "ruler", hotkey: "", capture: true),
    CmdDef(cmd: .toggleSystemAudio, title: "Record system audio", keywords: "toggle sound speaker loopback", icon: "speaker.wave.2", hotkey: "", capture: false),
    CmdDef(cmd: .toggleMic, title: "Record microphone", keywords: "toggle mic voice", icon: "mic", hotkey: "", capture: false),
    CmdDef(cmd: .toggleClicks, title: "Show clicks in recordings", keywords: "toggle mouse ripple", icon: "cursorarrow.click", hotkey: "", capture: false),
    CmdDef(cmd: .toggleKeys, title: "Show keystrokes in recordings", keywords: "toggle keyboard keys", icon: "keyboard", hotkey: "", capture: false),
    CmdDef(cmd: .toggleGamepad, title: "Show game controller in recordings", keywords: "toggle gamepad controller xbox playstation joystick input overlay", icon: "gamecontroller", hotkey: "", capture: false),
    CmdDef(cmd: .regionRedact, title: "Capture region with auto-redact", keywords: "privacy hide email key token password ocr pixelate", icon: "eye.slash", hotkey: "", capture: true),
    CmdDef(cmd: .renameLast, title: "Rename last capture…", keywords: "name file title", icon: "character.cursor.ibeam", hotkey: "", capture: false),
    CmdDef(cmd: .toggleAutoRedact, title: "Auto-redact every capture", keywords: "toggle privacy ocr pixelate", icon: "eye.slash", hotkey: "", capture: false),
    CmdDef(cmd: .regionUpload, title: "Capture region and upload", keywords: "share link imgur s3 url", icon: "icloud.and.arrow.up", hotkey: "Ctrl+Alt+U", capture: true),
    CmdDef(cmd: .uploadLast, title: "Upload last capture", keywords: "share link imgur s3 url", icon: "icloud.and.arrow.up", hotkey: "", capture: false),
    CmdDef(cmd: .uploadFile, title: "Upload a file…", keywords: "share link imgur s3 url", icon: "doc.badge.arrow.up", hotkey: "", capture: false),
    CmdDef(cmd: .history, title: "Capture gallery", keywords: "history browse recent search thumbnails library tags collections organize", icon: "square.grid.2x2", hotkey: "Ctrl+Alt+H", capture: false),
    CmdDef(cmd: .scrolling, title: "Scrolling capture (long page)", keywords: "scroll stitch full page chat long", icon: "arrow.up.and.down.text.horizontal", hotkey: "Ctrl+Alt+S", capture: true),
    CmdDef(cmd: .editLast, title: "Annotate last capture", keywords: "edit editor draw markup", icon: "pencil.and.outline", hotkey: "", capture: false),
    CmdDef(cmd: .openImage, title: "Open a picture or video to edit…", keywords: "edit file annotate load image video mp4 mov import", icon: "photo", hotkey: "", capture: false),
    CmdDef(cmd: .compressFile, title: "Compress a picture or video…", keywords: "smaller shrink size mb discord email reduce file jpeg mp4", icon: "arrow.down.right.and.arrow.up.left", hotkey: "", capture: false),
    CmdDef(cmd: .insertQuickPrompt, title: "Insert QuickPrompt…", keywords: "prompt snippet phrase text expand template paste ai agent claude chatgpt", icon: "text.insert", hotkey: "Ctrl+Alt+P", capture: false),
    CmdDef(cmd: .openQuickPrompts, title: "QuickPrompts…", keywords: "prompt snippet phrase text expansion library triggers manage edit team", icon: "text.quote", hotkey: "", capture: false),
    CmdDef(cmd: .newQuickPrompt, title: "New QuickPrompt…", keywords: "prompt snippet phrase text expansion add create trigger", icon: "plus.bubble", hotkey: "", capture: false),
    CmdDef(cmd: .newQuickPromptFromClipboard, title: "Save clipboard as a QuickPrompt…", keywords: "prompt snippet phrase text expansion add create paste", icon: "doc.on.clipboard", hotkey: "", capture: false),
    CmdDef(cmd: .toggleQuickPrompts, title: "Expand QuickPrompt triggers as I type", keywords: "toggle prompt snippet text expansion typing listen keyboard", icon: "keyboard.badge.ellipsis", hotkey: "", capture: false),
    CmdDef(cmd: .fullscreen, title: "Capture full screen", keywords: "all monitors desktop entire everything displays", icon: "rectangle.on.rectangle", hotkey: "Ctrl+Alt+3", capture: true),
    CmdDef(cmd: .monitor, title: "Capture current display", keywords: "monitor screen", icon: "display", hotkey: "Ctrl+Alt+Shift+3", capture: true),
    CmdDef(cmd: .window, title: "Capture active window", keywords: "app foreground focused", icon: "macwindow", hotkey: "Ctrl+Alt+W", capture: true),
    CmdDef(cmd: .lastRegion, title: "Repeat last region", keywords: "again previous same", icon: "arrow.counterclockwise", hotkey: "", capture: true),
    CmdDef(cmd: .regionPin, title: "Capture region and pin to screen", keywords: "float sticky reference overlay", icon: "pin", hotkey: "", capture: true),
    CmdDef(cmd: .ocr, title: "Capture text (OCR)", keywords: "ocr recognize extract read copy text", icon: "text.viewfinder", hotkey: "Ctrl+Alt+T", capture: true),
    CmdDef(cmd: .colorPicker, title: "Pick color from screen", keywords: "eyedropper hex rgb colour", icon: "eyedropper", hotkey: "", capture: true),
    CmdDef(cmd: .regionDelayed, title: "Capture region after delay", keywords: "timer wait delay", icon: "timer", hotkey: "", capture: true),
    CmdDef(cmd: .fullscreenDelayed, title: "Capture full screen after delay", keywords: "timer wait delay menu", icon: "timer", hotkey: "", capture: true),
    CmdDef(cmd: .pinLast, title: "Pin last capture", keywords: "float sticky", icon: "pin", hotkey: "", capture: false),
    CmdDef(cmd: .copyLast, title: "Copy last capture", keywords: "clipboard again", icon: "doc.on.doc", hotkey: "", capture: false),
    CmdDef(cmd: .openLast, title: "Open last capture", keywords: "view image file preview", icon: "eye", hotkey: "", capture: false),
    CmdDef(cmd: .openFolder, title: "Open captures folder", keywords: "finder directory history files", icon: "folder", hotkey: "", capture: false),
    CmdDef(cmd: .closeAllPins, title: "Close all pinned images", keywords: "unpin remove", icon: "pin.slash", hotkey: "", capture: false),
    CmdDef(cmd: .toggleClipboard, title: "Copy to clipboard after capture", keywords: "toggle setting", icon: "doc.on.clipboard", hotkey: "", capture: false),
    CmdDef(cmd: .toggleSave, title: "Save to file after capture", keywords: "toggle setting disk png", icon: "square.and.arrow.down", hotkey: "", capture: false),
    CmdDef(cmd: .toggleCursor, title: "Include mouse cursor", keywords: "toggle setting pointer", icon: "cursorarrow", hotkey: "", capture: false),
    CmdDef(cmd: .toggleLogin, title: "Launch at login", keywords: "toggle startup boot autostart", icon: "power", hotkey: "", capture: false),
    CmdDef(cmd: .windowLayouts, title: "Window layouts…", keywords: "window snap arrange tile magnet split half third quarter shortcuts edit import gap", icon: "rectangle.split.2x1", hotkey: "", capture: false),
    CmdDef(cmd: .toggleSnapDrag, title: "Snap windows dragged to an edge", keywords: "toggle window snap arrange tile magnet drag corner", icon: "rectangle.lefthalf.inset.filled.arrow.left", hotkey: "", capture: false),
    CmdDef(cmd: .settings, title: "Settings", keywords: "preferences options config hotkeys shortcuts keyboard", icon: "gearshape", hotkey: "", capture: false),
    CmdDef(cmd: .toggleAgents, title: "Allow AI agents (MCP)", keywords: "toggle mcp claude codex agent ai automation llm", icon: "sparkles", hotkey: "", capture: false),
    CmdDef(cmd: .copyAgentSetup, title: "Copy AI agent setup (MCP)", keywords: "mcp claude codex agent ai config connect", icon: "doc.on.clipboard", hotkey: "", capture: false),
    CmdDef(cmd: .checkUpdates, title: "Check for updates…", keywords: "update upgrade new version download latest", icon: "arrow.down.circle", hotkey: "", capture: false),
    CmdDef(cmd: .about, title: "About Ather Screenshot", keywords: "version info help", icon: "info.circle", hotkey: "", capture: false),
    CmdDef(cmd: .quit, title: "Quit Ather Screenshot", keywords: "exit close", icon: "power.circle", hotkey: "", capture: false),
]

func cmdDef(_ c: Cmd) -> CmdDef { kCmds.first { $0.cmd == c }! }

// Short command-line names (`AtherScreenshot region --pin`). Any Cmd raw value works too.
let kCliNames: [String: Cmd] = [
    "region": .region, "fullscreen": .fullscreen, "monitor": .monitor, "window": .window, "last": .lastRegion,
    "scroll": .scrolling, "ruler": .ruler, "ocr": .ocr, "color": .colorPicker, "record": .recordVideo,
    "gif": .recordGif, "recordwindow": .recordWindow, "stop": .stopRecording, "pause": .pauseRecording,
    "meeting": .recordMeeting, "mark": .markMeeting, "meetings": .meetings, "neo": .collectRecorder, "neo-record": .recordOnRecorder,
    "layouts": .windowLayouts, "history": .history, "palette": .palette, "folder": .openFolder, "settings": .settings, "quit": .quit,
]
