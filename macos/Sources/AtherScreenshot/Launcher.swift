import Foundation

// The ⌘K launcher's logic, apart from how it is drawn: which tab each command lives on, which rows show for a tab or
// a search, what is pinned while something is running, and where the palette opens. Palette.swift only renders it.

/// The palette's tabs. `recent` lists what you ran or made lately; `app` has no tab: its commands (settings, updates,
/// quit…) are found by searching.
enum Area: Int, CaseIterable {
    case recent, capture, record, audio, windows, prompts, app

    static let tabs: [Area] = [.recent, .capture, .record, .audio, .windows, .prompts]
    static let recentCommands = 6   // how many recently run commands the Recent tab lists
    var title: String {
        switch self {
        case .recent: "Recent"
        case .capture: "Capture"
        case .record: "Record"
        case .audio: "Audio"
        case .windows: "Windows"
        case .prompts: "Prompts & AI"
        case .app: "App"
        }
    }
    /// Index in the tab strip, nil for search-only.
    var tab: Int? { Area.tabs.firstIndex(of: self) }

    /// Every command, by area, in the order it is listed on its tab. The one place that decides both.
    static let layout: [(Area, [Cmd])] = [
        (.capture, [.region, .window, .fullscreen, .monitor, .scrolling, .ocr, .regionEdit, .regionPin, .regionUpload,
                    .regionRedact, .lastRegion, .regionDelayed, .fullscreenDelayed, .colorPicker, .ruler, .history,
                    .editLast, .copyLast, .openLast, .pinLast, .renameLast, .uploadLast, .uploadFile, .openImage,
                    .compressFile, .openFolder, .closeAllPins, .toggleClipboard, .toggleSave, .toggleCursor, .toggleAutoRedact]),
        (.record, [.recordVideo, .recordGif, .recordWindow, .stopRecording, .pauseRecording, .bugReport, .copyLastBug,
                   .openBugsFolder, .toggleSystemAudio, .toggleMic, .toggleClicks, .toggleKeys, .toggleGamepad]),
        (.audio, [.recordMeeting, .markMeeting, .pauseMeeting, .meetings, .openAudio, .recordOnRecorder, .collectRecorder]),
        (.windows, [.windowLayouts, .toggleSnapDrag]),   // below the layouts themselves (AppDelegate.paletteItems)
        (.prompts, [.insertQuickPrompt, .openQuickPrompts, .newQuickPrompt, .newQuickPromptFromClipboard,
                    .toggleQuickPrompts, .toggleAgents, .copyAgentSetup]),
        (.app, [.settings, .checkUpdates, .toggleLogin, .about, .quit, .palette]),
    ]
    private static let index: [Cmd: (area: Area, rank: Int)] = {
        var d: [Cmd: (Area, Int)] = [:]
        for (a, cmds) in layout { for (i, c) in cmds.enumerated() { d[c] = (a, i) } }
        return d
    }()
    static func of(_ c: Cmd) -> Area { index[c]?.area ?? .app }
    static func rank(_ c: Cmd) -> Int { index[c]?.rank ?? Int.max }
}

/// What is running right now, for the pinned "now" rows.
struct LauncherContext {
    var recording = false       // screen or GIF recording
    var meeting = false         // meeting audio recording
    var neoRecording = false    // recording on the Neo itself
}

enum Liveness { case normal, pinned, hidden }

extension Cmd {
    /// Pinned to the top of every tab while it is the way to stop or steer something you started; hidden when it would do
    /// nothing. Collecting from the Neo isn't pinned: with auto-collect on it runs all the time in the background.
    func liveness(_ c: LauncherContext) -> Liveness {
        switch self {
        case .stopRecording, .pauseRecording: c.recording ? .pinned : .hidden
        case .markMeeting, .pauseMeeting: c.meeting ? .pinned : .hidden
        case .recordMeeting: c.meeting ? .pinned : .normal
        case .recordOnRecorder: c.neoRecording ? .pinned : .normal
        default: .normal
        }
    }
}

/// The rows to show for a query, given every item, the tab titles (empty: no tabs) and the recently used ids.
struct PaletteModel {
    var items: [PaletteItem]
    var tabs: [String] = []
    var mru: [String] = []
    /// The tab that lists recently run items (in the order they were run) above the items placed on it (recent files).
    var recentTab: Int? = nil

    struct View: Equatable {
        var rows: [String]          // item ids, in order
        var dimmed: Set<Int> = []   // tabs with nothing matching the search
    }

    /// The tab of the last thing run, else the first tab that isn't Recent.
    var openTab: Int {
        guard !tabs.isEmpty else { return 0 }
        for id in mru { if let t = items.first(where: { $0.id == id })?.tab { return t } }
        return tabs.indices.first { $0 != recentTab } ?? 0
    }

    /// Recently run items that still exist, most recent first, then the items placed on the tab (newest files).
    private func recentRows(limit: Int) -> [PaletteItem] {
        let byID = Dictionary(items.map { ($0.id, $0) }, uniquingKeysWith: { a, _ in a })
        let ran = mru.compactMap { byID[$0] }.filter { !$0.pinned && $0.tab != recentTab }.prefix(limit)
        return Array(ran) + items.filter { !$0.pinned && $0.tab == recentTab }
    }

    func view(query: String, tab: Int) -> View { View(rows: rows(query: query, tab: tab).map(\.id), dimmed: dimmed(query: query)) }

    func rows(query: String, tab: Int) -> [PaletteItem] {
        let words = Self.words(query)
        if words.isEmpty {
            if tabs.isEmpty {   // no tabs: the old behaviour, most recently used first
                return items.sorted { (mru.firstIndex(of: $0.id) ?? Int.max) < (mru.firstIndex(of: $1.id) ?? Int.max) }
            }
            if tab == recentTab { return items.filter(\.pinned) + recentRows(limit: Area.recentCommands) }
            return items.filter(\.pinned) + items.filter { !$0.pinned && $0.tab == tab }
        }
        let hits = items.compactMap { i in score(i, words).map { (i, $0) } }
        // Stable for equal scores: keep the items' own order.
        return hits.enumerated().sorted { a, b in
            if a.element.0.pinned != b.element.0.pinned { return a.element.0.pinned }
            return a.element.1 != b.element.1 ? a.element.1 > b.element.1 : a.offset < b.offset
        }.map(\.element.0)
    }

    func dimmed(query: String) -> Set<Int> {
        let words = Self.words(query)
        guard !words.isEmpty, !tabs.isEmpty else { return [] }
        var lit = Set(items.filter { !$0.pinned && score($0, words) != nil }.compactMap(\.tab))
        if let r = recentTab, recentRows(limit: Area.recentCommands).contains(where: { score($0, words) != nil }) { lit.insert(r) }
        return Set(tabs.indices).subtracting(lit)
    }

    static func words(_ q: String) -> [String] { q.lowercased().split(separator: " ").map(String.init) }

    /// Higher is better; nil when a word is missing. Title prefix > word start in the title > anywhere in the title >
    /// keywords, hint or tab name; recently used items get a small boost.
    func score(_ item: PaletteItem, _ words: [String]) -> Int? {
        let area = item.tab.flatMap { tabs.indices.contains($0) ? tabs[$0] : nil } ?? ""
        let title = item.title.lowercased()
        let hay = [title, item.keywords, item.hint, area].joined(separator: " ").lowercased()
        var s = 0
        for w in words {
            guard let r = hay.range(of: w) else { return nil }
            let titleHit = title.range(of: w)
            if title.hasPrefix(w) { s += 100 }
            else if let t = titleHit, t.lowerBound == title.startIndex || title[title.index(before: t.lowerBound)] == " " { s += 60 }
            else if titleHit != nil { s += 30 }
            else if r.lowerBound == hay.startIndex || hay[hay.index(before: r.lowerBound)] == " " { s += 15 }
            else { s += 5 }
        }
        if let i = mru.firstIndex(of: item.id) { s += 12 - i }
        return s
    }

    /// The recently used list after running an item.
    static func ran(_ id: String, mru: [String]) -> [String] { Array(([id] + mru.filter { $0 != id }).prefix(12)) }
}
