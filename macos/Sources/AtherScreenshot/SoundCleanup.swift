import Foundation

// "Clean up the sound": the meeting's original recording run through voice isolation (Apple's on-device model),
// a rumble filter, tone, compression, a limiter and even loudness, saved as clean.m4a next to it. The meeting then
// plays, edits, transcribes and exports the cleaned-up sound; "Use the original sound" switches back. Nothing is
// deleted: meeting.m4a (and a recorder's recorder.ogg) stay as they were.
@MainActor
enum SoundCleanup {
    private(set) static var running: Set<UUID> = []
    /// Raised when the chain changes, so meetings cleaned up before can be redone. 2: rebuilds clipped peaks first.
    /// 3: mutes the recorder's start click, softens "s" sounds and breath pops, keeps a tenth of the room.
    static let version = 3

    static func isOutdated(_ m: Meeting) -> Bool { m.soundIsClean && m.cleanVersion < version }

    /// Writes clean.m4a from the original and switches the meeting to it. Returns whether voice isolation ran
    /// (it needs a Mac that has Apple's model; without it the rest of the chain still runs).
    @discardableResult
    static func run(_ id: UUID, store: MeetingStore = .shared) async throws -> Bool {
        guard let m = store.meeting(id) else { throw MeetingEdit.Failure.failed("That meeting doesn't exist.") }
        let src = m.originalAudioURL, dst = m.cleanURL
        guard FileManager.default.fileExists(atPath: src.path) else { throw MeetingEdit.Failure.failed("The recording has no sound yet.") }
        guard !running.contains(id) else { throw MeetingEdit.Failure.failed("The sound is already being cleaned up.") }
        running.insert(id)
        store.busy.insert(id)
        defer { running.remove(id); store.busy.remove(id) }
        let tmp = m.folder.appendingPathComponent(".cleaning-\(UUID().uuidString).m4a")
        let isolated = try await Task.detached(priority: .userInitiated) {
            defer { try? FileManager.default.removeItem(at: tmp) }
            let ran = try Enhance.run(src, to: tmp, isolateVoice: true)
            try? FileManager.default.removeItem(at: dst)
            try FileManager.default.moveItem(at: tmp, to: dst)
            return ran
        }.value
        store.update(id) { $0.cleanSound = true; $0.cleanVersion = version }
        return isolated
    }

    /// Back to the recording as it was (clean.m4a is kept, so switching again is instant).
    static func useOriginal(_ id: UUID, store: MeetingStore = .shared) {
        store.update(id) { $0.cleanSound = false }
    }

    /// Back to the cleaned-up sound without redoing it, when clean.m4a is still there; else cleans it up again.
    @discardableResult
    static func use(_ id: UUID, store: MeetingStore = .shared) async throws -> Bool {
        if let m = store.meeting(id), m.cleanVersion == version, FileManager.default.fileExists(atPath: m.cleanURL.path),
           (try? m.cleanURL.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            >= (try? m.originalAudioURL.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantFuture {
            store.update(id) { $0.cleanSound = true }
            return Enhance.canIsolateVoice
        }
        return try await run(id, store: store)
    }

    static let doneMessage = "Sound cleaned up: background noise removed, levels evened out"
    static let noIsolationMessage = "Levels evened out (voice isolation isn't available on this Mac)"
}
