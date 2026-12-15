import XCTest
@testable import AtherScreenshot

// The ⌘K launcher's tabs: where every command lives, what each tab lists, the pinned rows while something is running,
// search across all tabs, and the tab it opens on.
final class LauncherTests: XCTestCase {
    private let tabs = Area.tabs.map(\.title)
    private func t(_ a: Area) -> Int { a.tab! }
    private func model(_ items: [PaletteItem], mru: [String] = []) -> PaletteModel {
        PaletteModel(items: items, tabs: tabs, mru: mru, recentTab: t(.recent))
    }

    private func items(_ now: LauncherContext = LauncherContext()) -> [PaletteItem] {
        kCmds.filter { $0.cmd != .palette }.sorted { Area.rank($0.cmd) < Area.rank($1.cmd) }.compactMap { d in
            let live = d.cmd.liveness(now)
            guard live != .hidden else { return nil }
            return PaletteItem(id: d.cmd.rawValue, title: d.title, keywords: d.keywords, icon: d.icon,
                               tab: Area.of(d.cmd).tab, pinned: live == .pinned) {}
        }
    }

    func testEveryCommandHasExactlyOnePlace() {
        let placed = Area.layout.flatMap(\.1)
        XCTAssertEqual(placed.count, Set(placed).count, "a command is listed twice")
        XCTAssertEqual(Set(placed), Set(Cmd.allCases), "a command has no tab")
        XCTAssertEqual(Area.tabs.map(\.title), ["Recent", "Capture", "Record", "Audio", "Windows", "Prompts & AI"])
        XCTAssertNil(Area.app.tab)
    }

    func testEachTabListsItsCommandsInLayoutOrder() {
        let m = model(items())
        XCTAssertEqual(m.view(query: "", tab: t(.capture)).rows.first, Cmd.region.rawValue)
        XCTAssertEqual(m.view(query: "", tab: t(.record)).rows.first, Cmd.recordVideo.rawValue)
        XCTAssertEqual(m.view(query: "", tab: t(.audio)).rows.prefix(2), [Cmd.recordMeeting.rawValue, Cmd.meetings.rawValue])
        XCTAssertEqual(m.view(query: "", tab: t(.prompts)).rows.first, Cmd.insertQuickPrompt.rawValue)
        // App commands are on no tab.
        for t in 0..<tabs.count { XCTAssertFalse(m.view(query: "", tab: t).rows.contains(Cmd.settings.rawValue)) }
    }

    func testStopAndMeetingControlsHiddenWhenIdle() {
        let ids = Set(items().map(\.id))
        for c in [Cmd.stopRecording, .pauseRecording, .markMeeting, .pauseMeeting] { XCTAssertFalse(ids.contains(c.rawValue), c.rawValue) }
        XCTAssertTrue(ids.contains(Cmd.recordMeeting.rawValue))
    }

    func testMeetingRowsPinnedOnEveryTab() {
        let m = model(items(LauncherContext(meeting: true)))
        let pinned = [Cmd.recordMeeting, .markMeeting, .pauseMeeting].map(\.rawValue)
        for t in 0..<tabs.count {
            let rows = m.view(query: "", tab: t).rows
            XCTAssertEqual(Array(rows.prefix(3)), pinned, "tab \(t)")
            XCTAssertEqual(rows.filter { pinned.contains($0) }.count, 3, "pinned rows listed twice on tab \(t)")
        }
    }

    func testScreenRecordingPinsStopAndPause() {
        let m = model(items(LauncherContext(recording: true)))
        XCTAssertEqual(Array(m.view(query: "", tab: t(.prompts)).rows.prefix(2)), [Cmd.stopRecording.rawValue, Cmd.pauseRecording.rawValue])
    }

    func testNeoRecordingPinsItsToggleButBackgroundCollectingDoesNot() {
        let m = model(items(LauncherContext(neoRecording: true)))
        XCTAssertEqual(m.view(query: "", tab: t(.capture)).rows.first, Cmd.recordOnRecorder.rawValue)
        // Auto-collect runs all the time: its toggle stays on the Audio tab, never on top of every tab.
        XCTAssertNil(items().first { $0.pinned })
        XCTAssertEqual(Area.of(.collectRecorder), .audio)
        XCTAssertFalse(model(items()).view(query: "", tab: t(.capture)).rows.contains(Cmd.collectRecorder.rawValue))
    }

    func testSearchSpansAllTabsAndDimsTheOthers() {
        let m = model(items())
        let v = m.view(query: "settings", tab: 0)
        XCTAssertEqual(v.rows.first, Cmd.settings.rawValue, "search finds commands that are on no tab")
        let q = m.view(query: "quickprompt", tab: 0)
        XCTAssertTrue(q.rows.allSatisfy { Area.of(Cmd(rawValue: $0)!) == .prompts })
        XCTAssertEqual(q.dimmed, [t(.recent), t(.capture), t(.record), t(.audio), t(.windows)])
        XCTAssertEqual(m.view(query: "", tab: 0).dimmed, [])
    }

    func testTabNameIsSearchable() {
        let m = model(items())
        let rows = m.view(query: "audio meeting", tab: 0).rows
        XCTAssertTrue(rows.contains(Cmd.meetings.rawValue))
    }

    func testSearchRanksTitlePrefixFirstAndPinnedAboveIt() {
        let m = model(items(LauncherContext(recording: true)))
        XCTAssertEqual(m.view(query: "capture region", tab: 0).rows.first, Cmd.region.rawValue)
        XCTAssertEqual(m.view(query: "recording", tab: 0).rows.first, Cmd.stopRecording.rawValue)
    }

    func testOpensOnTheTabOfTheLastCommand() {
        XCTAssertEqual(model(items()).openTab, t(.capture), "first launch opens on Capture, not the empty Recent tab")
        XCTAssertEqual(model(items(), mru: [Cmd.meetings.rawValue]).openTab, t(.audio))
        // A search-only command doesn't choose: the next one with a tab does.
        XCTAssertEqual(model(items(), mru: [Cmd.settings.rawValue, Cmd.recordGif.rawValue]).openTab, t(.record))
    }

    func testWithoutTabsTheOldMostRecentFirstOrderStays() {
        let list = [PaletteItem(id: "a", title: "Alpha") {}, PaletteItem(id: "b", title: "Beta") {}, PaletteItem(id: "c", title: "Gamma") {}]
        let m = PaletteModel(items: list, mru: ["c"])
        XCTAssertEqual(m.view(query: "", tab: 0).rows, ["c", "a", "b"])
        XCTAssertEqual(m.view(query: "", tab: 0).dimmed, [])
    }

    func testRanMovesToFrontAndKeepsTwelve() {
        let mru = (0..<12).map { "x\($0)" }
        let after = PaletteModel.ran("x5", mru: mru)
        XCTAssertEqual(after.first, "x5")
        XCTAssertEqual(after.count, 12)
        XCTAssertEqual(PaletteModel.ran("new", mru: mru).last, "x10")
    }

    func testRecentFilesHaveTheirOwnIds() {
        // The main palette's recent-capture rows must not share an id, or ranking can't tell them apart.
        let src = try? String(contentsOfFile: #filePath.replacingOccurrences(of: "Tests/AtherScreenshotTests/LauncherTests.swift", with: "Sources/AtherScreenshot/App.swift"), encoding: .utf8)
        XCTAssertNotNil(src)
        XCTAssertFalse(src?.contains("id: \"recent\",") ?? true)
    }

    private func recentFile(_ name: String) -> PaletteItem { PaletteItem(id: "recent:" + name, title: name, tab: t(.recent)) {} }

    func testRecentTabListsLastCommandsThenRecentFiles() {
        let list = items() + [recentFile("a.png"), recentFile("b.mp4")]
        let mru = [Cmd.meetings.rawValue, "gone-command", Cmd.settings.rawValue, Cmd.ocr.rawValue]
        let rows = model(list, mru: mru).view(query: "", tab: t(.recent)).rows
        // Commands in the order run (search-only ones included, vanished ones skipped), then the files.
        XCTAssertEqual(rows, [Cmd.meetings.rawValue, Cmd.settings.rawValue, Cmd.ocr.rawValue, "recent:a.png", "recent:b.mp4"])
    }

    func testRecentTabCapsCommandsAndKeepsPinnedOnTop() {
        let mru = Cmd.allCases.filter { $0 != .palette && $0.liveness(LauncherContext(meeting: true)) == .normal }.prefix(10).map(\.rawValue)
        let rows = model(items(LauncherContext(meeting: true)) + [recentFile("a.png")], mru: Array(mru)).view(query: "", tab: t(.recent)).rows
        XCTAssertEqual(Array(rows.prefix(3)), [Cmd.recordMeeting, .markMeeting, .pauseMeeting].map(\.rawValue))
        XCTAssertEqual(rows.count, 3 + Area.recentCommands + 1)
        XCTAssertEqual(rows.last, "recent:a.png")
    }

    func testOpeningAFileLastOpensOnRecent() {
        XCTAssertEqual(model(items() + [recentFile("a.png")], mru: ["recent:a.png"]).openTab, t(.recent))
    }

    func testRecentTabLightsWhenARecentCommandMatches() {
        let m = model(items(), mru: [Cmd.ocr.rawValue])
        XCTAssertFalse(m.view(query: "ocr", tab: 0).dimmed.contains(t(.recent)))
        XCTAssertTrue(m.view(query: "quickprompt", tab: 0).dimmed.contains(t(.recent)))
    }
}
