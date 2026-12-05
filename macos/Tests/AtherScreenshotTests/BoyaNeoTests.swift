import AVFoundation
import XCTest
@testable import AtherScreenshot

// Boya Notra Neo wire format: frames, checksums, the keep-alive and file-channel payloads, checked against
// bytes observed from a real device and its vendor app.
final class BoyaNeoTests: XCTestCase {

    func testCRC16MatchesDeviceAndAppBytes() {
        // Device reply to a name read: 00 "Boya Notra Neo" followed by c9 64.
        XCTAssertEqual(NeoWire.le16(NeoWire.crc16([0x00] + Array("Boya Notra Neo".utf8))), [0xC9, 0x64])
        // Vendor app writing mic gain 18 dB: 04 01 12 followed by c0 5c.
        XCTAssertEqual(NeoWire.le16(NeoWire.crc16([0x04, 0x01, 0x12])), [0xC0, 0x5C])
    }

    func testFrameRoundTripAndChecksum() {
        let f = NeoWire.Frame(flags: NeoWire.flagStatus, msgID: 7, src: NeoWire.appNode, dst: NeoWire.devNode, channel: NeoWire.chFile, payload: [1, 2, 3])
        let bytes = NeoWire.encode(f)
        XCTAssertEqual(bytes.count, 3 + 17)
        XCTAssertEqual(bytes[0], 0x55)
        XCTAssertEqual(bytes.last, NeoWire.sum8(bytes.dropLast()))
        XCTAssertEqual(NeoWire.decode(bytes), f)
        var bad = bytes; bad[17] ^= 0xFF
        XCTAssertNil(NeoWire.decode(bad), "a corrupted payload fails the 8-bit sum")
    }

    func testHeartbeatSequences() {
        let first = NeoWire.heartbeat(index: 0), second = NeoWire.heartbeat(index: 1)
        XCTAssertEqual(NeoWire.decode(first)?.msgID, 0x0015)
        XCTAssertEqual(NeoWire.decode(second)?.msgID, 0x0016)
        XCTAssertEqual(Array(NeoWire.decode(first)!.payload[6...7]), [0x15, 0xFC])
        XCTAssertEqual(Array(NeoWire.decode(second)!.payload[6...7]), [0x2D, 0xFC], "the counter steps by 0x18")
        XCTAssertEqual(NeoWire.decode(first)?.dst, NeoWire.broadcast)
        XCTAssertEqual(NeoWire.decode(first)?.channel, NeoWire.chHeartbeat)
    }

    func testAssemblerSplitsJoinsAndResyncs() {
        let a = NeoWire.encode(.init(flags: 0x11, msgID: 1, src: NeoWire.devNode, dst: NeoWire.appNode, channel: 0x18, payload: [9, 9]))
        let b = NeoWire.encode(.init(flags: 0x11, msgID: 2, src: NeoWire.devNode, dst: NeoWire.appNode, channel: 0x17, payload: []))
        var asm = NeoWire.Assembler()
        let stream = [0x00, 0x13] + a + b  // junk before, two frames back to back
        XCTAssertEqual(asm.feed(Array(stream[0..<10])).count, 0, "half a frame waits")
        let got = asm.feed(Array(stream[10...]))
        XCTAssertEqual(got.map(\.msgID), [1, 2])
    }

    func testFilePayloadRoundTrip() {
        let body: [UInt8] = [0x86, 0x02, 0x00, 0xE7, 0x03]
        let p = NeoWire.filePayload(body)
        XCTAssertEqual(p.first, 0xAA)
        XCTAssertEqual(Array(p.suffix(2)), NeoWire.le16(NeoWire.crc16(p.dropLast(2))))
        let parsed = NeoWire.parseFile(p)
        XCTAssertEqual(parsed?.kind, 0x86)
        XCTAssertEqual(parsed?.body, [0xE7, 0x03])
    }

    /// A real Neo recording (Ogg Opus) becomes a meeting with its sound. macOS can't encode Ogg Opus, so this needs a
    /// file from the device: ATHER_TEST_NEO_OGG=/path/to/take.ogg swift test --filter BoyaNeoTests
    @MainActor
    func testImportsNeoRecordingAsMeeting() async throws {
        guard let path = ProcessInfo.processInfo.environment["ATHER_TEST_NEO_OGG"] else { throw XCTSkip("set ATHER_TEST_NEO_OGG to a Neo .ogg") }
        let data = try Data(contentsOf: URL(fileURLWithPath: path))
        _ = try await NeoCollector.shared.save(NeoTake(data: data, md5: "test", verified: true))
        let m = try XCTUnwrap(MeetingStore.shared.meetings.first)
        XCTAssertTrue(m.title.hasPrefix("Boya Neo"))
        XCTAssertGreaterThan(m.duration, 1)
        XCTAssertTrue(FileManager.default.fileExists(atPath: m.audioURL.path), "meeting.m4a")
        XCTAssertEqual(try Data(contentsOf: m.folder.appendingPathComponent("recorder.ogg")), data, "the original is kept")
        MeetingStore.shared.delete(m.id)
    }

    func testSignalBarsPutTheClosestFirst() {
        XCTAssertEqual(NeoFound(id: UUID(), rssi: -45).bars, 4)
        XCTAssertEqual(NeoFound(id: UUID(), rssi: -70).bars, 2)
        XCTAssertEqual(NeoFound(id: UUID(), rssi: -100).bars, 0)
    }

    // MARK: converting

    func testConvertsToWavFlacAndM4a() async throws {
        let src = try MeetingTests.audio([(1.0, 0.5), (0.5, 0)])
        for f in [AudioFormat.wav, .flac, .m4a] {
            let dst = FileManager.default.temporaryDirectory.appendingPathComponent("ather-conv-\(UUID().uuidString).\(f.rawValue)")
            try await AudioConvert.convert(src, to: f, at: dst)
            let out = try AVAudioFile(forReading: dst)
            XCTAssertEqual(Double(out.length) / out.fileFormat.sampleRate, 1.5, accuracy: 0.1, f.rawValue)
            try? FileManager.default.removeItem(at: dst)
        }
    }

    // MARK: agent tools

    @MainActor
    func testRecorderToolsAreListedAndExplainSetup() {
        let names = MeetingTools.tools().map(\.name)
        for n in ["recorder_status", "collect_from_recorder", "save_meeting_audio"] { XCTAssertTrue(names.contains(n), n) }
        if !NeoCollector.shared.hasDevice {
            let j = MeetingTools.recorderStatus()
            XCTAssertEqual(j["set_up"] as? Bool, false)
            XCTAssertNotNil(j["how_to_set_up"])
        }
    }

    // MARK: connecting agent apps

    private func client(_ format: AgentClient.Format, _ ext: String) -> AgentClient {
        let path = FileManager.default.temporaryDirectory.appendingPathComponent("ather-agent-\(UUID().uuidString).\(ext)").path
        return AgentClient(id: "test", name: "Test", detail: "", format: format, candidates: [path], apps: [path], restart: "")
    }

    func testJSONConnectKeepsOtherServersAndSettings() throws {
        let c = client(.json, "json")
        let before = #"{"globalShortcut":"Cmd+K","mcpServers":{"filesystem":{"command":"npx","args":["fs"]}}}"#
        try before.write(to: c.configURL, atomically: true, encoding: .utf8)
        XCTAssertEqual(c.state, .off)
        try c.connect()
        XCTAssertEqual(c.state, .on)
        var root = try c.readJSON()
        XCTAssertEqual(root["globalShortcut"] as? String, "Cmd+K")
        let servers = try XCTUnwrap(root["mcpServers"] as? [String: Any])
        XCTAssertNotNil(servers["filesystem"])
        XCTAssertEqual((servers["ather-screenshot"] as? [String: Any])?["args"] as? [String], ["--mcp"])
        XCTAssertTrue(FileManager.default.fileExists(atPath: c.configURL.path + ".ather-backup"), "backup kept")
        try c.disconnect()
        XCTAssertEqual(c.state, .off)
        root = try c.readJSON()
        XCTAssertNotNil((root["mcpServers"] as? [String: Any])?["filesystem"])
    }

    func testJSONConnectHandlesEmptyAndBrokenFiles() throws {
        let c = client(.json, "json")
        try "".write(to: c.configURL, atomically: true, encoding: .utf8)  // Antigravity ships an empty file
        try c.connect()
        XCTAssertEqual(c.state, .on)
        let broken = client(.json, "json")
        try "{ not json".write(to: broken.configURL, atomically: true, encoding: .utf8)
        XCTAssertEqual(broken.state, .unreadable)
        XCTAssertThrowsError(try broken.connect())
        XCTAssertEqual(try String(contentsOf: broken.configURL, encoding: .utf8), "{ not json", "a file it can't read is left alone")
    }

    // A config kept elsewhere (dotfiles) and linked in stays a link; the real file gets the entry.
    func testConnectWritesThroughSymlinks() throws {
        let fm = FileManager.default
        let real = fm.temporaryDirectory.appendingPathComponent("ather-real-\(UUID().uuidString).json")
        try #"{"mcpServers":{}}"#.write(to: real, atomically: true, encoding: .utf8)
        let c = client(.json, "json")
        try fm.createSymbolicLink(at: c.configURL, withDestinationURL: real)
        try c.connect()
        XCTAssertEqual(try fm.destinationOfSymbolicLink(atPath: c.configURL.path), real.path, "still a link")
        XCTAssertTrue(try String(contentsOf: real, encoding: .utf8).contains("ather-screenshot"))
        try c.disconnect()
        XCTAssertFalse(try String(contentsOf: real, encoding: .utf8).contains("ather-screenshot"))
    }

    // A table written by hand with a quoted key is ours too: Connect replaces it instead of adding a duplicate table
    // (which would make Codex reject the whole file).
    func testTOMLRecognizesQuotedHeader() throws {
        let c = client(.toml, "toml")
        try "[mcp_servers.\"ather-screenshot\"]\ncommand = \"/old\"\n\n[other]\nx = 1\n".write(to: c.configURL, atomically: true, encoding: .utf8)
        XCTAssertEqual(c.state, .otherCopy("another copy"))
        try c.connect()
        let text = try String(contentsOf: c.configURL, encoding: .utf8)
        XCTAssertEqual(text.components(separatedBy: "ather-screenshot").count - 1, 1, "one table")
        XCTAssertTrue(text.contains("[other]\nx = 1"))
        XCTAssertEqual(c.state, .on)
    }

    func testTOMLConnectAddsAndRemovesOnlyItsTable() throws {
        let c = client(.toml, "toml")
        let before = "model = \"gpt-5\"\n\n[mcp_servers.rea]\ncommand = \"rea\"\n\n[desktop]\nfoo = 1\n"
        try before.write(to: c.configURL, atomically: true, encoding: .utf8)
        try c.connect()
        XCTAssertEqual(c.state, .on)
        let mid = try String(contentsOf: c.configURL, encoding: .utf8)
        XCTAssertTrue(mid.hasPrefix(before))
        XCTAssertTrue(mid.contains("[mcp_servers.ather-screenshot]\ncommand = "))
        try c.connect()  // again: still one table
        XCTAssertEqual(try String(contentsOf: c.configURL, encoding: .utf8).components(separatedBy: AgentClient.tomlHeader).count, 2)
        try c.disconnect()
        XCTAssertEqual(try String(contentsOf: c.configURL, encoding: .utf8), before)
    }

    func testRecorderCommandIsListed() {
        XCTAssertEqual(kCliNames["neo"], .collectRecorder)
        XCTAssertFalse(cmdDef(.collectRecorder).title.isEmpty)
        XCTAssertEqual(kCliNames["neo-record"], .recordOnRecorder)
        XCTAssertFalse(cmdDef(.recordOnRecorder).title.isEmpty)
    }

    // MARK: controlling the recorder

    func testSettingsWritesAndStatusParsing() {
        // Start / stop a recording and noise reduction are settings writes on channel 0x1e: attr | len | value | crc16.
        let start = NeoWire.settingPayload(NeoWire.attrRecord, [2])
        XCTAssertEqual(Array(start.prefix(3)), [0x16, 0x01, 0x02])
        XCTAssertEqual(Array(start.suffix(2)), NeoWire.le16(NeoWire.crc16([0x16, 0x01, 0x02])))
        XCTAssertEqual(Array(NeoWire.settingPayload(NeoWire.attrNoiseReduction, [0]).prefix(3)), [0x05, 0x01, 0x00])
        // Storage: total then free, KB, little-endian (7,675,904 KB total, 7,673,856 free as the vendor app showed).
        let st = NeoWire.le32(7_675_904) + NeoWire.le32(7_673_856) + [0, 0]
        let parsed = NeoWire.storage(NeoWire.parseTLV([0x15, UInt8(st.count)] + st)[NeoWire.attrStorage])
        XCTAssertEqual(parsed?.totalKB, 7_675_904)
        XCTAssertEqual(parsed?.freeKB, 7_673_856)
        XCTAssertNil(NeoWire.storage(NeoWire.le32(10) + NeoWire.le32(20)), "free above total is nonsense")
    }

    @MainActor
    func testRecordToolStartsOnlyWithARecorder() async throws {
        XCTAssertTrue(MeetingTools.tools().map(\.name).contains("record_on_recorder"))
        if !NeoCollector.shared.hasDevice {
            let j = try await MeetingTools.recordOnRecorder(["action": "start"])
            XCTAssertEqual(j["set_up"] as? Bool, false, "without a recorder it explains how to set one up")
            XCTAssertNil(NeoCollector.shared.recordingSince)
        }
    }
}
