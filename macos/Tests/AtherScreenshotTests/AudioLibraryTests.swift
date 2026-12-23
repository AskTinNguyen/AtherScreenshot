import AppKit
import XCTest
@testable import AtherScreenshot

// The audio gallery: tags and stars saved with each meeting, filters, sorting, batch renaming, the Meetings window's
// multi-selection, and the agent tools that do the same.
final class AudioLibraryTests: XCTestCase {
    private func meeting(_ title: String, created: Date = Date(), duration: Double = 60, tags: [String] = [], rating: Int = 0) -> Meeting {
        var m = Meeting()
        m.title = title
        m.created = created
        m.duration = duration
        m.tags = tags
        m.rating = rating
        return m
    }

    private func saved(_ store: MeetingStore, _ title: String, tag: String, created: Date = Date(), duration: Double = 60) -> Meeting {
        var m = meeting(title, created: created, duration: duration, tags: [tag])
        m.folder = store.uniqueFolder(store.folderName(created: m.created, title: title))
        store.save(m)
        return m
    }

    // meeting.json from before the gallery opens with no tags and no stars; tags and stars survive a save and a read.
    func testOldMeetingFilesOpenAndLabelsAreSaved() throws {
        let old = Data(#"{"format":1,"id":"\#(UUID().uuidString)","title":"Old","created":"2026-01-02T03:04:05Z","duration":12}"#.utf8)
        let m = try MeetingStore.decoder.decode(Meeting.self, from: old)
        XCTAssertEqual(m.tags, [])
        XCTAssertEqual(m.rating, 0)
        XCTAssertEqual(m.source, .meeting)

        var n = meeting("Labelled", tags: ["Client", "pricing"], rating: 4)
        n.imported = true
        let back = try MeetingStore.decoder.decode(Meeting.self, from: MeetingStore.encoder.encode(n))
        XCTAssertEqual(back.tags, ["Client", "pricing"])
        XCTAssertEqual(back.rating, 4)
        XCTAssertEqual(back.source, .imported)

        let wild = Data(#"{"title":"Too many","rating":9}"#.utf8)
        XCTAssertEqual(try MeetingStore.decoder.decode(Meeting.self, from: wild).rating, 5, "stars are kept to 0–5")
    }

    func testFilters() {
        let now = Date()
        var a = meeting("Client kickoff", created: now, duration: 120, tags: ["Client", "Q1"], rating: 3)
        a.lines = [MeetingLine(start: 0, end: 2, speaker: .me, text: "budget talk")]
        var b = meeting("Standup", created: now.addingTimeInterval(-10 * 86400), duration: 900, tags: ["team"])
        b.cuts = [MeetingCut(start: 1, end: 2)]
        var c = meeting("Voice memo", created: now.addingTimeInterval(-400 * 86400), duration: 3600)
        c.fromRecorder = true
        c.cleanSound = true
        let all = [a, b, c]
        func titles(_ f: AudioFilter) -> [String] { AudioLibrary.apply(all, f, .newest, now: now).map(\.title) }

        XCTAssertEqual(titles(AudioFilter()), ["Client kickoff", "Standup", "Voice memo"])
        var f = AudioFilter(); f.tags = ["client", "q1"]
        XCTAssertEqual(titles(f), ["Client kickoff"], "all tags, any case")
        f = AudioFilter(); f.tags = ["client", "team"]
        XCTAssertEqual(titles(f), [])
        f = AudioFilter(); f.untagged = true
        XCTAssertEqual(titles(f), ["Voice memo"])
        f = AudioFilter(); f.minRating = 1
        XCTAssertEqual(titles(f), ["Client kickoff"])
        f = AudioFilter(); f.sources = [.recorder]
        XCTAssertEqual(titles(f), ["Voice memo"])
        f = AudioFilter(); f.period = .month
        XCTAssertEqual(titles(f), ["Client kickoff", "Standup"])
        f = AudioFilter(); f.period = .today
        XCTAssertEqual(titles(f), ["Client kickoff"])
        f = AudioFilter(); f.length = .medium
        XCTAssertEqual(titles(f), ["Standup"])
        f = AudioFilter(); f.length = .long
        XCTAssertEqual(titles(f), ["Voice memo"])
        f = AudioFilter(); f.transcribed = true
        XCTAssertEqual(titles(f), ["Client kickoff"])
        f = AudioFilter(); f.edited = true
        XCTAssertEqual(titles(f), ["Standup"])
        f = AudioFilter(); f.cleaned = false
        XCTAssertEqual(titles(f), ["Client kickoff", "Standup"])
        f = AudioFilter(); f.text = "team"
        XCTAssertEqual(titles(f), ["Standup"], "search finds tags")
        f = AudioFilter(); f.text = "budget"
        XCTAssertEqual(titles(f), ["Client kickoff"], "and transcripts")

        f = AudioFilter(); f.text = "x"
        XCTAssertFalse(f.hasConstraints, "search text alone isn't a filter chip")
        f.minRating = 2; f.tags = ["Client"]; f.sources = [.recorder]
        XCTAssertEqual(f.chips.map(\.label), ["★★+", "#Client", "Voice recorder"])
        var g = f
        f.chips[1].clear(&g)
        XCTAssertEqual(g.tags, [])
    }

    func testSorting() {
        let t = Date()
        let all = [meeting("b", created: t, duration: 30, rating: 2), meeting("A", created: t.addingTimeInterval(-60), duration: 90, rating: 5),
                   meeting("c", created: t.addingTimeInterval(-120), duration: 10)]
        func order(_ s: AudioSort) -> String { AudioLibrary.apply(all, AudioFilter(), s).map(\.title).joined() }
        XCTAssertEqual(order(.newest), "bAc")
        XCTAssertEqual(order(.oldest), "cAb")
        XCTAssertEqual(order(.title), "Abc")
        XCTAssertEqual(order(.longest), "Abc")
        XCTAssertEqual(order(.shortest), "cbA")
        XCTAssertEqual(order(.rating), "Abc")
    }

    func testTagsAndRenameTemplates() {
        XCTAssertEqual(AudioLibrary.parseTags(" client, #Pricing ,, CLIENT, q1 "), ["client", "Pricing", "q1"])
        let tags = AudioLibrary.allTags([meeting("1", tags: ["Client", "q1"]), meeting("2", tags: ["client"]), meeting("3", tags: ["Q1", "x"])])
        XCTAssertEqual(tags.map(\.tag), ["Client", "q1", "x"], "one tag per spelling, the first spelling shown, most used first")
        XCTAssertEqual(tags.map(\.count), [2, 2, 1])

        var m = meeting("Call", duration: 3900)
        m.created = ISO8601DateFormatter().date(from: "2026-12-05T10:00:00Z")!
        XCTAssertEqual(AudioLibrary.renamed("{n} {name} {length}", m, n: 3, of: 12), "03 Call 1h 05m")
        m.duration = 20
        XCTAssertTrue(AudioLibrary.renamed("{date} · {length}", m, n: 1, of: 1).hasSuffix(" · 1m"))
    }

    // Labelling, starring and batch renaming save meeting.json (so they survive a restart and move with the folder).
    func testStoreLabelsStarsAndBatchRename() throws {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let tag = "test-\(UUID().uuidString.prefix(6))"
        let ms = (1...3).map { saved(store, "Gallery test \($0)", tag: tag) }
        defer { ms.forEach { if let m = store.meeting($0.id) { store.delete(m.id) } } }
        let ids = ms.map(\.id)

        store.addTags(["#Pricing", "client"], to: Array(ids.prefix(2)))
        store.setRating(4, for: [ids[0]])
        store.toggleStar([ids[0], ids[1]])
        XCTAssertEqual(store.meeting(ids[1])?.rating, 1, "starring keeps existing stars and gives the rest one")
        XCTAssertEqual(store.meeting(ids[0])?.rating, 4)
        store.toggleStar([ids[0], ids[1]])
        XCTAssertEqual(store.meeting(ids[0])?.rating, 0, "all starred: unstar all")

        store.renameTag("pricing", to: "Budget")
        store.removeTag("CLIENT", from: [ids[0]])
        XCTAssertEqual(store.meeting(ids[0])?.tags, [tag, "Budget"])
        XCTAssertEqual(store.meeting(ids[1])?.tags, [tag, "Budget", "client"])

        XCTAssertEqual(store.batchRename(ids, template: "Session {n} {name}"), 3)
        let renamed = try XCTUnwrap(store.meeting(ids[2]))
        XCTAssertEqual(renamed.title, "Session 3 Gallery test 3")
        XCTAssertTrue(renamed.folder.lastPathComponent.hasSuffix("Session 3 Gallery test 3"), "the folder follows the title")
        let onDisk = try XCTUnwrap(MeetingStore.read(store.meeting(ids[1])!.folder))
        XCTAssertEqual(onDisk.tags, [tag, "Budget", "client"])

        store.deleteTag(tag)
        XCTAssertTrue(ids.allSatisfy { store.meeting($0)?.tags.contains(tag) == false })
    }

    // A recording from the voice recorder (recorder.ogg next to it) is recognized when the library is read.
    func testRecorderSourceIsFoundOnDisk() throws {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let m = saved(store, "Recorder source test", tag: "src")
        defer { store.delete(m.id) }
        XCTAssertEqual(MeetingStore.read(m.folder)?.source, .meeting)
        try Data("OggS".utf8).write(to: m.folder.appendingPathComponent(NeoCollector.originalName))
        XCTAssertEqual(MeetingStore.read(m.folder)?.source, .recorder)
    }

    // ⌘-click adds, ⇧-click selects the run, a plain click starts over; batch actions apply to the selection.
    func testWindowMultiSelection() {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let tag = "sel-\(UUID().uuidString.prefix(6))"
        let t = Date()
        let ms = (0..<4).map { saved(store, "Select \($0)", tag: tag, created: t.addingTimeInterval(Double(-$0) * 60)) }
        defer { ms.forEach { store.delete($0.id) } }
        let model = MeetingsModel(store: store)
        model.filter.tags = [tag]
        XCTAssertEqual(model.list.map(\.title), ["Select 0", "Select 1", "Select 2", "Select 3"])

        model.pick(ms[0].id)
        model.pick(ms[2].id, shift: true)
        XCTAssertEqual(model.picked, Set(ms[0...2].map(\.id)))
        model.pick(ms[1].id, command: true)
        XCTAssertEqual(model.targets, [ms[0].id, ms[2].id], "targets in list order")
        model.rate(5)
        model.addTags(["batch"])
        XCTAssertEqual(store.meeting(ms[2].id)?.rating, 5)
        XCTAssertEqual(store.meeting(ms[1].id)?.rating, 0)
        XCTAssertEqual(model.targetTags, [tag, "batch"])
        model.filter.minRating = 5
        XCTAssertEqual(model.list.count, 2)
        model.pick(ms[3].id)
        XCTAssertEqual(model.picked, [ms[3].id])
        XCTAssertEqual(model.selectedID, ms[3].id)
        model.open(ms[0].id)
        XCTAssertFalse(model.showGallery)
    }

    @MainActor
    func testAgentToolsListAndOrganize() throws {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let tag = "agent-\(UUID().uuidString.prefix(6))"
        let ms = (1...2).map { saved(store, "Agent gallery \($0)", tag: tag) }
        defer { ms.forEach { store.delete($0.id) } }

        let r = try MeetingTools.organize(["ids": ms.map(\.id.uuidString), "stars": 2, "add_tags": ["call"], "title": "Call {n}"])
        let out = try XCTUnwrap(r["meetings"] as? [[String: Any]])
        XCTAssertEqual(out.map { $0["title"] as? String }, ["Call 1", "Call 2"])
        XCTAssertEqual(out.first?["stars"] as? Int, 2)
        XCTAssertEqual(out.first?["tags"] as? [String], [tag, "call"])
        XCTAssertEqual(out.first?["source"] as? String, "meeting")

        _ = try MeetingTools.organize(["id": ms[0].id.uuidString, "stars": 0, "remove_tags": ["call"]])
        let starred = MeetingTools.list(["tags": [tag], "min_stars": 1])
        XCTAssertEqual(starred["total"] as? Int, 1)
        let byTitle = MeetingTools.list(["tags": [tag], "sort": "title"])
        XCTAssertEqual((byTitle["meetings"] as? [[String: Any]])?.compactMap { $0["title"] as? String }, ["Call 1", "Call 2"])

        _ = try MeetingTools.organize(["rename_tag": ["from": tag, "to": tag + "-x"]])
        XCTAssertEqual(MeetingTools.list(["tags": [tag + "-x"]])["total"] as? Int, 2)
        _ = try MeetingTools.organize(["delete_tag": tag + "-x"])
        XCTAssertEqual(MeetingTools.list(["tags": [tag + "-x"]])["total"] as? Int, 0)
    }

    // "Save the recording as" never writes over the meeting's own files, whatever its title.
    func testSaveAsNeverReplacesTheMeetingsOwnFiles() async throws {
        var m = meeting("Meeting")
        m.folder = FileManager.default.temporaryDirectory.appendingPathComponent("save-\(UUID().uuidString)")
        XCTAssertEqual(AudioConvert.destination(for: m, ext: "m4a").lastPathComponent, "Meeting (saved).m4a")
        m.title = "RECORDER"
        XCTAssertEqual(AudioConvert.destination(for: m, ext: "ogg").lastPathComponent, "RECORDER (saved).ogg")
        m.title = "clean"
        XCTAssertEqual(AudioConvert.destination(for: m, ext: "wav").lastPathComponent, "clean.wav", "only a clash gets a new name")
        m.title = ".hidden"
        XCTAssertFalse(AudioConvert.destination(for: m, ext: "m4a").lastPathComponent.hasPrefix("."))

        try FileManager.default.createDirectory(at: m.folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: m.folder) }
        let src = m.folder.appendingPathComponent("meeting.m4a")
        try Data("audio".utf8).write(to: src)
        do {
            try await AudioConvert.convert(src, to: .original, at: m.folder.appendingPathComponent("MEETING.m4a"))
            XCTFail("writing over the source must fail")
        } catch {}
        XCTAssertEqual(try Data(contentsOf: src), Data("audio".utf8), "the source is untouched")
        let copy = m.folder.appendingPathComponent("copy.ogg")
        try await AudioConvert.convert(src, to: .original, at: copy)
        try await AudioConvert.convert(src, to: .original, at: copy)  // again: replaces the earlier copy
        XCTAssertEqual(try Data(contentsOf: copy), Data("audio".utf8))
        let left = try FileManager.default.contentsOfDirectory(atPath: m.folder.path).filter { $0.hasPrefix(".saving-") }
        XCTAssertEqual(left, [], "no temporary files left behind")
    }

    // While a job writes into a meeting's folder, renaming changes the title but leaves the folder where it is.
    func testRenameKeepsTheFolderWhileAJobUsesIt() {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let m = saved(store, "Busy rename", tag: "busy")
        defer { store.delete(m.id) }
        store.busy.insert(m.id)
        store.rename(m.id, to: "Renamed while busy")
        store.busy.remove(m.id)
        XCTAssertEqual(store.meeting(m.id)?.title, "Renamed while busy")
        XCTAssertEqual(store.meeting(m.id)?.folder, m.folder)
        MeetingStore.useFolder(m.id, true)
        store.rename(m.id, to: "Renamed while mixing")
        MeetingStore.useFolder(m.id, false)
        XCTAssertEqual(store.meeting(m.id)?.folder, m.folder)
        store.rename(m.id, to: "Renamed when free")
        XCTAssertNotEqual(store.meeting(m.id)?.folder, m.folder, "free again: the folder follows")
    }

    // An agent's changes land only on recordings it names exactly.
    @MainActor
    func testOrganizeNeedsExactRecordings() throws {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let tag = "exact-\(UUID().uuidString.prefix(6))"
        let a = saved(store, "Exact \(tag) one", tag: tag), b = saved(store, "Exact \(tag) two", tag: tag)
        defer { [a, b].forEach { store.delete($0.id) } }
        XCTAssertThrowsError(try MeetingTools.organize(["stars": 3]), "no id: not the latest one")
        XCTAssertThrowsError(try MeetingTools.organize(["id": "Exact \(tag)", "stars": 3]), "a partial title isn't enough")
        XCTAssertThrowsError(try MeetingTools.organize(["ids": [a.id.uuidString, "nope"], "stars": 3]))
        XCTAssertEqual(store.meeting(a.id)?.rating, 0, "nothing changed when one name was wrong")
        _ = try MeetingTools.organize(["id": "exact \(tag) TWO", "stars": 3])
        XCTAssertEqual(store.meeting(b.id)?.rating, 3, "an exact title (any case) works")
    }

    // The listed recordings follow the store without being worked out on every redraw.
    func testListFollowsTheStore() {
        let store = MeetingStore.shared
        store.loadIfNeeded()
        let tag = "live-\(UUID().uuidString.prefix(6))"
        let model = MeetingsModel(store: store)
        model.filter.tags = [tag]
        XCTAssertEqual(model.list.count, 0)
        let m = saved(store, "Live list", tag: tag)
        defer { store.delete(m.id) }
        XCTAssertEqual(model.list.map(\.id), [m.id])
        store.addTags(["more"], to: [m.id])
        XCTAssertEqual(model.list.first?.tags, [tag, "more"])
        store.delete(m.id)
        XCTAssertEqual(model.list.count, 0)
    }

    // The gallery and the labelled list rendered for a visual check: ATHER_TEST_OUT=<dir> xcrun swift test --filter AudioLibraryTests
    func testGallerySnapshot() throws {
        guard let out = ProcessInfo.processInfo.environment["ATHER_TEST_OUT"].map({ URL(fileURLWithPath: $0) }) else { throw XCTSkip("set ATHER_TEST_OUT") }
        _ = NSApplication.shared
        let store = MeetingStore()
        AudioThumbs.shared.peaksProvider = { _ in MeetingSnapshotTests.fakePeaks() }
        var demo = MeetingSnapshotTests.demoMeeting(in: store)
        demo.tags = ["Q1", "launch"]
        demo.rating = 4
        var made = [demo]
        let extra: [(String, Double, [String], Int, Bool)] = [("Client pricing call", 2710, ["client", "pricing"], 5, false),
                                                             ("Voice memo: app idea", 95, ["ideas"], 0, true),
                                                             ("Weekly standup", 840, ["team"], 1, false),
                                                             ("Interview — Linh", 3320, ["hiring"], 3, false),
                                                             ("Boya Neo 2026-12-05 13.43", 61, [], 0, true)]
        for (i, e) in extra.enumerated() {
            var m = meeting(e.0, created: demo.created.addingTimeInterval(Double(-(i + 1)) * 86400), duration: e.1, tags: e.2, rating: e.3)
            m.imported = e.4
            m.folder = store.root.appendingPathComponent("snap-\(UUID().uuidString)")
            made.append(m)
        }
        made.forEach { store.save($0) }
        defer { made.forEach { try? FileManager.default.removeItem(at: $0.folder) } }
        let model = MeetingsModel(store: store)
        model.peaksProvider = { _ in MeetingSnapshotTests.fakePeaks() }
        model.filter.text = ""
        let ids = Set(made.map(\.id))
        model.selectedID = made[0].id
        model.picked = [made[0].id, made[2].id]
        model.showGallery = true
        defer { model.showGallery = false }
        let w = MeetingsWindow(model: model, register: false)
        w.window.setContentSize(NSSize(width: 1180, height: 780))
        w.window.orderFront(nil)
        RunLoop.main.run(until: Date().addingTimeInterval(1.2))
        XCTAssertTrue(ids.isSubset(of: Set(model.list.map(\.id))))
        func snap(_ name: String) {
            let v = w.window.contentView!
            v.layoutSubtreeIfNeeded(); v.display()
            guard let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
            v.cacheDisplay(in: v.bounds, to: rep)
            try? rep.representation(using: .png, properties: [:])?.write(to: out.appendingPathComponent(name + ".png"))
        }
        snap("ui-audio-gallery")
        model.showGallery = false
        model.picked = [made[0].id]
        model.filter.minRating = 1
        RunLoop.main.run(until: Date().addingTimeInterval(0.8))
        snap("ui-audio-list-filtered")
        w.window.close()
    }
}
