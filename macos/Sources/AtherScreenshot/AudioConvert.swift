import AVFoundation
import Foundation

// Saving a recording in another audio format, with the system's own encoders (no third-party code):
// M4A (AAC) to share, WAV for editors, FLAC lossless and smaller, and a recorder's original file as it came.
// MP3 isn't offered: macOS has no MP3 encoder, and the app takes no third-party dependencies.
enum AudioFormat: String, CaseIterable, Identifiable {
    case m4a, wav, flac, original
    var id: String { rawValue }

    var title: String {
        switch self {
        case .m4a: "M4A (AAC): small, plays everywhere"
        case .wav: "WAV: uncompressed, for audio editors"
        case .flac: "FLAC: lossless, half the size of WAV"
        case .original: "Original from the recorder (.ogg, Opus)"
        }
    }

    func ext(original: URL?) -> String { self == .original ? (original?.pathExtension ?? "ogg") : rawValue }

    fileprivate var settings: [String: Any] {
        switch self {
        case .m4a: [AVFormatIDKey: kAudioFormatMPEG4AAC, AVEncoderBitRateKey: 128_000]
        case .wav: [AVFormatIDKey: kAudioFormatLinearPCM, AVLinearPCMBitDepthKey: 16, AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false]
        case .flac: [AVFormatIDKey: kAudioFormatFLAC]
        case .original: [:]
        }
    }
}

enum AudioConvert {
    enum Failure: LocalizedError {
        case noOriginal
        var errorDescription: String? { "This recording has no original recorder file." }
    }

    /// The best source for a meeting: the cleaned-up sound when it's on, else a recorder's original file when there is
    /// one, else its audio.
    static func source(of m: Meeting) -> URL {
        if m.soundIsClean { return m.cleanURL }
        let original = m.folder.appendingPathComponent(NeoCollector.originalName)
        return FileManager.default.fileExists(atPath: original.path) ? original : m.playableURL
    }

    static func original(of m: Meeting) -> URL? {
        let u = m.folder.appendingPathComponent(NeoCollector.originalName)
        return FileManager.default.fileExists(atPath: u.path) ? u : nil
    }

    /// The meeting's own files, which a saved copy must never replace (names compared ignoring case, like the disk).
    static let reservedNames: Set<String> = [
        "meeting.m4a", "clean.m4a", "edited.m4a", NeoCollector.originalName, "meeting.json", "transcript.md", "transcript.json", "edited.md",
    ]

    /// Where "Save the recording as" writes: "<title>.<ext>" in the meeting's folder, or "<title> (saved).<ext>" when
    /// that name is one of the meeting's own files (a meeting titled "Meeting" saved as M4A would otherwise be
    /// meeting.m4a, its own audio).
    static func destination(for m: Meeting, ext: String) -> URL {
        var base = Output.sanitize(m.title)
        if base.isEmpty || base.hasPrefix(".") { base = "Recording" }
        var name = base + "." + ext
        if reservedNames.contains(name.lowercased()) { name = base + " (saved)." + ext }
        return m.folder.appendingPathComponent(name)
    }

    /// Writes `src` as `format` to `dst`, through a temporary file that replaces `dst` only when it's complete.
    /// Refuses to write over `src` itself. Runs off the main thread.
    static func convert(_ src: URL, to format: AudioFormat, at dst: URL) async throws {
        guard src.standardizedFileURL.path.lowercased() != dst.standardizedFileURL.path.lowercased() else {
            throw MeetingEdit.Failure.failed("Can't save the recording over itself.")
        }
        try await Task.detached(priority: .userInitiated) {
            let fm = FileManager.default
            let tmp = dst.deletingLastPathComponent().appendingPathComponent(".saving-\(UUID().uuidString).\(dst.pathExtension)")
            defer { try? fm.removeItem(at: tmp) }
            try write(src, as: format, to: tmp)
            if fm.fileExists(atPath: dst.path) { _ = try fm.replaceItemAt(dst, withItemAt: tmp) } else { try fm.moveItem(at: tmp, to: dst) }
        }.value
    }

    private static func write(_ src: URL, as format: AudioFormat, to dst: URL) throws {
        if format == .original {
            try FileManager.default.copyItem(at: src, to: dst)
            return
        }
        let input = try AVAudioFile(forReading: src)
        var s = format.settings
        s[AVSampleRateKey] = input.fileFormat.sampleRate
        s[AVNumberOfChannelsKey] = input.fileFormat.channelCount
        let output = try AVAudioFile(forWriting: dst, settings: s, commonFormat: .pcmFormatFloat32, interleaved: false)
        guard let buf = AVAudioPCMBuffer(pcmFormat: input.processingFormat, frameCapacity: 32768) else { return }
        while input.framePosition < input.length {
            try input.read(into: buf)
            if buf.frameLength == 0 { break }
            try output.write(from: buf)
        }
    }   // `output` is released here, which finishes the file before it's moved into place

    /// Saves a meeting's recording as `format` next to its other files; returns the file.
    @MainActor
    static func save(_ m: Meeting, as format: AudioFormat) async throws -> URL {
        let orig = original(of: m)
        if format == .original, orig == nil { throw Failure.noOriginal }
        let dst = destination(for: m, ext: format.ext(original: orig))
        try await convert(format == .original ? orig! : source(of: m), to: format, at: dst)
        return dst
    }
}
