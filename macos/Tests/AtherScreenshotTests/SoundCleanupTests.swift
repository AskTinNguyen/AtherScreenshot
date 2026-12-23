import AVFoundation
import XCTest
@testable import AtherScreenshot

// "Clean up the sound": voice isolation, tone, compression, a limiter and even loudness, written next to the original
// as clean.m4a, played instead of it, and reversible.
final class SoundCleanupTests: XCTestCase {

    /// Levels (dBFS) of 50 ms blocks: (quiet 10th percentile, loud 90th percentile, peak).
    static func levels(_ url: URL) throws -> (floor: Float, speech: Float, peak: Float) {
        let f = try AVAudioFile(forReading: url)
        let buf = AVAudioPCMBuffer(pcmFormat: f.processingFormat, frameCapacity: AVAudioFrameCount(f.length))!
        try f.read(into: buf)
        let d = buf.floatChannelData![0], n = Int(buf.frameLength), block = Int(f.processingFormat.sampleRate / 20)
        var db: [Float] = [], peak: Float = 0
        for start in stride(from: 0, to: n - block, by: block) {
            var s: Float = 0
            for i in start..<(start + block) { s += d[i] * d[i]; peak = max(peak, abs(d[i])) }
            db.append(20 * log10(sqrt(s / Float(block)) + 1e-9))
        }
        db.sort()
        return (db[db.count / 10], db[db.count * 9 / 10], 20 * log10(peak + 1e-9))
    }

    func testChainKeepsLengthAndBringsLevelsUpWithHeadroom() throws {
        for channels in [1, 2] {
            let src = try MeetingTests.audio([(1.0, 0.05), (0.5, 0), (1.0, 0.08)], channels: channels)
            let out = FileManager.default.temporaryDirectory.appendingPathComponent("ather-clean-\(UUID().uuidString).m4a")
            defer { try? FileManager.default.removeItem(at: out) }
            let isolated = try Enhance.run(src, to: out, isolateVoice: true)
            XCTAssertEqual(isolated, Enhance.canIsolateVoice)
            let f = try AVAudioFile(forReading: out)
            XCTAssertEqual(Double(f.length) / f.fileFormat.sampleRate, 2.5, accuracy: 0.1, "\(channels) ch: same length")
            XCTAssertEqual(Int(f.fileFormat.channelCount), channels)
            XCTAssertLessThanOrEqual(try Self.levels(out).peak, -0.5, "peaks stay below full scale")
        }
    }

    @MainActor
    func testCleanUpIsPlayedAndCanBeUndone() async throws {
        let store = MeetingStore()
        store.loadIfNeeded()
        var m = MeetingTests.sampleMeeting(folder: store.root.appendingPathComponent("clean-\(UUID().uuidString)"))
        m.hasYou = false; m.hasOthers = false; m.imported = true
        try FileManager.default.createDirectory(at: m.folder, withIntermediateDirectories: true)
        try FileManager.default.copyItem(at: try MeetingTests.audio([(1.5, 0.1)]), to: m.audioURL)
        store.save(m)
        defer { try? FileManager.default.removeItem(at: m.folder) }
        let original = try Data(contentsOf: m.audioURL)

        try await SoundCleanup.run(m.id, store: store)
        var now = try XCTUnwrap(store.meeting(m.id))
        XCTAssertTrue(now.cleanSound)
        XCTAssertEqual(now.playableURL, now.cleanURL)
        XCTAssertEqual(AudioConvert.source(of: now), now.cleanURL, "M4A/WAV/FLAC are saved from the cleaned-up sound")
        XCTAssertEqual(try Data(contentsOf: m.audioURL), original, "the original is untouched")
        XCTAssertTrue(MeetingStore.read(m.folder)?.cleanSound ?? false, "saved in meeting.json")

        SoundCleanup.useOriginal(m.id, store: store)
        now = try XCTUnwrap(store.meeting(m.id))
        XCTAssertEqual(now.playableURL, now.audioURL)
        XCTAssertTrue(FileManager.default.fileExists(atPath: now.cleanURL.path), "kept, so switching back is instant")

        let stamp = try now.cleanURL.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate
        try await SoundCleanup.use(m.id, store: store)
        now = try XCTUnwrap(store.meeting(m.id))
        XCTAssertEqual(now.playableURL, now.cleanURL)
        XCTAssertEqual(try now.cleanURL.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate, stamp, "not redone")

        store.update(m.id) { $0.cleanVersion = 1 }  // cleaned up by an earlier version
        XCTAssertTrue(SoundCleanup.isOutdated(try XCTUnwrap(store.meeting(m.id))))
        try await Task.sleep(nanoseconds: 1_100_000_000)
        try await SoundCleanup.use(m.id, store: store)
        now = try XCTUnwrap(store.meeting(m.id))
        XCTAssertEqual(now.cleanVersion, SoundCleanup.version)
        XCTAssertNotEqual(try now.cleanURL.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate, stamp, "redone")
    }

    /// Writes the cleaned-up sound of a real recording for listening:
    /// ATHER_TEST_NEO_OGG=… ATHER_TEST_OUT=<dir> swift test --filter testRenderForListening
    func testRenderForListening() throws {
        let env = ProcessInfo.processInfo.environment
        guard let path = env["ATHER_TEST_NEO_OGG"], let dir = env["ATHER_TEST_OUT"] else { throw XCTSkip("set ATHER_TEST_NEO_OGG and ATHER_TEST_OUT") }
        try Enhance.run(URL(fileURLWithPath: path), to: URL(fileURLWithPath: dir).appendingPathComponent("cleaned-v\(SoundCleanup.version).m4a"), isolateVoice: true)
    }

    func testOlderMeetingFilesStillOpen() throws {
        var m = MeetingTests.sampleMeeting()
        var d = try JSONEncoder().encode(m)
        var j = try XCTUnwrap(JSONSerialization.jsonObject(with: d) as? [String: Any])
        j.removeValue(forKey: "cleanSound")
        d = try JSONSerialization.data(withJSONObject: j)
        XCTAssertFalse(try JSONDecoder().decode(Meeting.self, from: d).cleanSound)
        m.cleanSound = true
        XCTAssertTrue(try JSONDecoder().decode(Meeting.self, from: JSONEncoder().encode(m)).cleanSound)
    }

    // MARK: clipped peaks

    static func sine(amp: Float, clip: Float, count: Int = 4800) -> (clipped: [Float], truth: [Float]) {
        let truth = (0..<count).map { amp * Float(sin(2 * Double.pi * 220 * Double($0) / 48000)) }
        return (truth.map { max(-clip, min(clip, $0)) }, truth)
    }

    func testDeclipRebuildsFlattenedPeaks() {
        var (x, truth) = Self.sine(amp: 1.3, clip: 1.0)
        Declip.repair(&x, from: 0, threshold: 0.99, final: true)
        XCTAssertGreaterThan(x.map(abs).max()!, 1.2, "peaks come back above the ceiling")
        let errBefore = zip(Self.sine(amp: 1.3, clip: 1.0).clipped, truth).map { abs($0 - $1) }.max()!
        let errAfter = zip(x, truth).map { abs($0 - $1) }.max()!
        XCTAssertLessThan(errAfter, errBefore / 3, "close to the wave that was cut off")
    }

    func testDeclipLeavesCleanRecordingsAlone() throws {
        func file(_ samples: [Float]) throws -> URL {
            let u = FileManager.default.temporaryDirectory.appendingPathComponent("ather-declip-src-\(UUID().uuidString).caf")
            let fmt = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 1)!
            let f = try AVAudioFile(forWriting: u, settings: fmt.settings, commonFormat: .pcmFormatFloat32, interleaved: false)
            let b = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(samples.count))!
            b.frameLength = AVAudioFrameCount(samples.count)
            for i in samples.indices { b.floatChannelData![0][i] = samples[i] }
            try f.write(from: b)
            return u
        }
        XCTAssertNil(try Declip.run(try file(Self.sine(amp: 0.6, clip: 1).clipped)), "never reaches the ceiling: untouched")
        let clipped = Self.sine(amp: 1.3, clip: 1.0, count: 200_000).clipped  // longer than one block: runs across blocks
        let out = try XCTUnwrap(try Declip.run(try file(clipped)))
        defer { try? FileManager.default.removeItem(at: out) }
        let f = try AVAudioFile(forReading: out)
        XCTAssertEqual(f.length, AVAudioFramePosition(clipped.count), "same length")
        let b = AVAudioPCMBuffer(pcmFormat: f.processingFormat, frameCapacity: AVAudioFrameCount(f.length))!
        try f.read(into: b)
        let peak = (0..<Int(b.frameLength)).map { abs(b.floatChannelData![0][$0]) }.max()! / Declip.headroom
        XCTAssertGreaterThan(peak, 1.2)
    }

    // MARK: start click, "s" sounds and pops

    func testStartClickIsFoundOnlyWhenThereIsOne() {
        let rate = 48000.0
        // A click: loud, dying away over 200 ms, then quiet, then a voice.
        var click = (0..<24000).map { i -> Float in
            let t = Float(i) / Float(rate)
            return t < 0.2 ? 0.3 * exp(-t * 25) * Float(sin(Double(i) * 0.9)) : t < 0.3 ? 0.0005 : 0.1 * Float(sin(2 * Double.pi * 200 * Double(i) / rate))
        }
        let end = Declip.startClickEnd(click, rate: rate)
        XCTAssertGreaterThan(end, Int(0.12 * rate))
        XCTAssertLessThan(end, Int(0.32 * rate), "stops before the voice")
        // A recording that starts with speech getting louder: nothing to mute.
        click = (0..<24000).map { i in Float(i) / 24000 * 0.2 * Float(sin(2 * Double.pi * 200 * Double(i) / rate)) }
        XCTAssertEqual(Declip.startClickEnd(click, rate: rate), 0)
        XCTAssertEqual(Declip.startClickEnd([Float](repeating: 0, count: 24000), rate: rate), 0, "silence")
    }

    func testTamerSoftensEssAndPopsButNotSpeech() {
        func run(_ x: [Float]) -> (out: [Float], tamer: VoiceTamer) {
            var t = VoiceTamer(rate: 48000), y = x
            y.withUnsafeMutableBufferPointer { t.process($0.baseAddress!, $0.count) }
            return (y, t)
        }
        func rms(_ x: ArraySlice<Float>) -> Float { sqrt(x.map { $0 * $0 }.reduce(0, +) / Float(x.count)) }
        let n = 9600
        let voice = (0..<n).map { 0.2 * Float(sin(2 * Double.pi * 220 * Double($0) / 48000)) }
        let v = run(voice)
        XCTAssertEqual(rms(v.out[4800...]), rms(voice[4800...]), accuracy: 0.002, "a plain voice is untouched")
        let ess = (0..<n).map { 0.2 * Float(sin(2 * Double.pi * 6000 * Double($0) / 48000)) }
        XCTAssertLessThan(rms(run(ess).out[4800...]), rms(ess[4800...]) * 0.7, "a harsh s is turned down")
        let pop = (0..<n).map { 0.4 * Float(sin(2 * Double.pi * 60 * Double($0) / 48000)) }
        XCTAssertLessThan(rms(run(pop).out[4800...]), rms(pop[4800...]) * 0.8, "a pop is turned down")
    }

    // MARK: the recorder's mic level

    func testMicGainWriteMatchesTheVendorApp() {
        XCTAssertEqual(NeoWire.settingPayload(NeoWire.attrMicGain, [18]), [0x04, 0x01, 0x12, 0xC0, 0x5C], "the Boya app's 18 dB write")
        XCTAssertEqual(NeoWire.parseTLV([0x01, 0x01, 0x47, 0x04, 0x01, 0x18, 0x15, 0x02, 0xAA])[NeoWire.attrMicGain], [0x18])
        XCTAssertEqual(NeoWire.parseTLV([0x01, 0x01, 0x47, 0x04, 0x01, 0x18, 0x15, 0x02, 0xAA])[NeoWire.attrBattery], [0x47])
        XCTAssertNil(NeoWire.parseTLV([0x01, 0x01, 0x47, 0x04, 0x01, 0x18, 0x15, 0x02, 0xAA])[0x15], "a cut-off entry is dropped")
    }

    @MainActor
    func testCleanUpToolIsListed() {
        XCTAssertTrue(MeetingTools.tools().map(\.name).contains("clean_up_sound"))
    }

    /// A real Neo recording loses its background noise between words:
    /// ATHER_TEST_NEO_OGG=/path/to/recorder.ogg swift test --filter SoundCleanupTests
    func testRealRecordingGetsQuieterBetweenWords() throws {
        guard let path = ProcessInfo.processInfo.environment["ATHER_TEST_NEO_OGG"] else { throw XCTSkip("set ATHER_TEST_NEO_OGG to a Neo .ogg") }
        try XCTSkipUnless(Enhance.canIsolateVoice)
        let out = FileManager.default.temporaryDirectory.appendingPathComponent("ather-clean-\(UUID().uuidString).m4a")
        defer { try? FileManager.default.removeItem(at: out) }
        try Enhance.run(URL(fileURLWithPath: path), to: out, isolateVoice: true)
        let before = try Self.levels(URL(fileURLWithPath: path)), after = try Self.levels(out)
        // Loudness is evened out, so compare the gap between speech and the noise between words.
        XCTAssertGreaterThan(after.speech - after.floor, before.speech - before.floor + 10, "background noise drops well below the voice (a tenth of the room is kept)")
        XCTAssertLessThanOrEqual(after.peak, -0.5)
    }
}
