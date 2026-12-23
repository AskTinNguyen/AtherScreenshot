import Foundation

// The audio gallery: every meeting, opened audio file and voice-recorder recording as a library you can label,
// star, rename, filter and sort, the way the capture gallery does for images and videos. Tags and stars live in each
// meeting's meeting.json (so they travel with its folder); filters and sorting are pure functions over the list.

enum AudioSource: String, Codable, CaseIterable, Identifiable {
    case meeting, recorder, imported
    var id: String { rawValue }
    var label: String {
        switch self {
        case .meeting: "Recorded meetings"
        case .recorder: "Voice recorder"
        case .imported: "Opened files"
        }
    }
    var icon: String {
        switch self {
        case .meeting: "person.2.wave.2"
        case .recorder: "record.circle"
        case .imported: "waveform.badge.plus"
        }
    }
}

extension Meeting {
    var source: AudioSource { fromRecorder ? .recorder : imported ? .imported : .meeting }
    var starred: Bool { rating > 0 }
    var hasTranscript: Bool { !lines.isEmpty }
    var hasSummary: Bool { summary.map { !$0.isEmpty } ?? false }
}

enum AudioPeriod: String, Codable, CaseIterable, Identifiable {
    case any, today, week, month, year
    var id: String { rawValue }
    var label: String {
        switch self {
        case .any: "Any time"
        case .today: "Today"
        case .week: "Last 7 days"
        case .month: "Last 30 days"
        case .year: "Last 12 months"
        }
    }
    func contains(_ d: Date, now: Date) -> Bool {
        let cal = Calendar.current
        switch self {
        case .any: return true
        case .today: return cal.isDate(d, inSameDayAs: now)
        case .week: return d >= now.addingTimeInterval(-7 * 86400)
        case .month: return d >= now.addingTimeInterval(-30 * 86400)
        case .year: return d >= (cal.date(byAdding: .year, value: -1, to: now) ?? now)
        }
    }
}

enum AudioLength: String, Codable, CaseIterable, Identifiable {
    case any, short, medium, long
    var id: String { rawValue }
    var label: String {
        switch self {
        case .any: "Any length"
        case .short: "Under 5 min"
        case .medium: "5–30 min"
        case .long: "Over 30 min"
        }
    }
    func contains(_ seconds: Double) -> Bool {
        switch self {
        case .any: true
        case .short: seconds < 300
        case .medium: seconds >= 300 && seconds <= 1800
        case .long: seconds > 1800
        }
    }
}

struct AudioFilter: Codable, Equatable {
    var text = ""
    var tags: [String] = []              // has all of these (any case)
    var untagged = false
    var minRating = 0                    // 1…5: at least that many stars
    var sources: Set<AudioSource> = []   // empty: any
    var period = AudioPeriod.any
    var length = AudioLength.any
    var transcribed: Bool?               // nil: either
    var summarized: Bool?
    var edited: Bool?                    // has cuts
    var cleaned: Bool?                   // plays the cleaned-up sound

    var isEmpty: Bool { self == AudioFilter() }
    /// Anything set besides the search text.
    var hasConstraints: Bool { var f = self; f.text = ""; return !f.isEmpty }

    func matches(_ m: Meeting, now: Date = Date()) -> Bool {
        if !tags.isEmpty {
            let have = Set(m.tags.map { $0.lowercased() })
            guard tags.allSatisfy({ have.contains($0.lowercased()) }) else { return false }
        }
        if untagged, !m.tags.isEmpty { return false }
        if m.rating < minRating { return false }
        if !sources.isEmpty, !sources.contains(m.source) { return false }
        if !period.contains(m.created, now: now) { return false }
        if !length.contains(m.duration) { return false }
        if let t = transcribed, m.hasTranscript != t { return false }
        if let s = summarized, m.hasSummary != s { return false }
        if let e = edited, m.cuts.isEmpty == e { return false }
        if let c = cleaned, m.cleanSound != c { return false }
        let words = text.lowercased().split(separator: " ").map(String.init)
        if !words.isEmpty {
            let hay = m.searchText
            guard words.allSatisfy(hay.contains) else { return false }
        }
        return true
    }

    /// The filters set, as short labels for the chips under the search field, each with how to clear it.
    var chips: [(label: String, clear: (inout AudioFilter) -> Void)] {
        var out: [(String, (inout AudioFilter) -> Void)] = []
        if minRating > 0 { out.append((String(repeating: "★", count: minRating) + (minRating < 5 ? "+" : ""), { $0.minRating = 0 })) }
        for t in tags { out.append(("#" + t, { f in f.tags.removeAll { $0.lowercased() == t.lowercased() } })) }
        if untagged { out.append(("Untagged", { $0.untagged = false })) }
        for s in AudioSource.allCases where sources.contains(s) { out.append((s.label, { $0.sources.remove(s) })) }
        if period != .any { out.append((period.label, { $0.period = .any })) }
        if length != .any { out.append((length.label, { $0.length = .any })) }
        if let t = transcribed { out.append((t ? "Transcribed" : "No transcript", { $0.transcribed = nil })) }
        if let s = summarized { out.append((s ? "Summarized" : "No summary", { $0.summarized = nil })) }
        if let e = edited { out.append((e ? "Edited" : "Not edited", { $0.edited = nil })) }
        if let c = cleaned { out.append((c ? "Cleaned-up sound" : "Original sound", { $0.cleaned = nil })) }
        return out
    }
}

enum AudioSort: String, Codable, CaseIterable, Identifiable {
    case newest, oldest, title, longest, shortest, rating
    var id: String { rawValue }
    var label: String {
        switch self {
        case .newest: "Newest first"
        case .oldest: "Oldest first"
        case .title: "Title (A–Z)"
        case .longest: "Longest first"
        case .shortest: "Shortest first"
        case .rating: "Most stars first"
        }
    }
}

enum AudioLibrary {
    static func apply(_ meetings: [Meeting], _ f: AudioFilter, _ sort: AudioSort, now: Date = Date()) -> [Meeting] {
        var list = f.isEmpty ? meetings : meetings.filter { f.matches($0, now: now) }
        switch sort {
        case .newest: list.sort { $0.created > $1.created }
        case .oldest: list.sort { $0.created < $1.created }
        case .title: list.sort { $0.title.localizedStandardCompare($1.title) == .orderedAscending }
        case .longest: list.sort { ($0.duration, $0.created) > ($1.duration, $1.created) }
        case .shortest: list.sort { ($0.duration, $1.created) < ($1.duration, $0.created) }
        case .rating: list.sort { ($0.rating, $0.created) > ($1.rating, $1.created) }
        }
        return list
    }

    /// Every tag in use with how many meetings have it, most used first. Spellings that differ only in case count as
    /// one tag, shown as it was first written.
    static func allTags(_ meetings: [Meeting]) -> [(tag: String, count: Int)] {
        var shown: [String: String] = [:], count: [String: Int] = [:]
        for m in meetings { for t in Set(m.tags.map { $0.lowercased() }) { count[t, default: 0] += 1 } }
        for m in meetings { for t in m.tags where shown[t.lowercased()] == nil { shown[t.lowercased()] = t } }
        return count.map { (shown[$0.key] ?? $0.key, $0.value) }
            .sorted { $0.1 != $1.1 ? $0.1 > $1.1 : $0.0.localizedStandardCompare($1.0) == .orderedAscending }
    }

    /// Trimmed, without a leading "#", no empties, no repeats (any case), in the order given.
    static func cleanTags(_ raw: [String]) -> [String] {
        var seen: Set<String> = [], out: [String] = []
        for r in raw {
            var t = r.trimmingCharacters(in: .whitespacesAndNewlines)
            while t.hasPrefix("#") { t.removeFirst() }
            t = t.trimmingCharacters(in: .whitespaces)
            guard !t.isEmpty, seen.insert(t.lowercased()).inserted else { continue }
            out.append(t)
        }
        return out
    }

    /// Splits typed text into tags: commas separate them ("client, pricing call").
    static func parseTags(_ text: String) -> [String] { cleanTags(text.split(separator: ",").map(String.init)) }

    /// A new title from a batch-rename template: {n} its number in the batch (zero-padded to the batch size),
    /// {name} its current title, {date} the day it was recorded (2026-12-05), {length} how long it is (12m, 1h 05m).
    static func renamed(_ template: String, _ m: Meeting, n: Int, of total: Int) -> String {
        let digits = String(max(total, 1)).count
        let day = DateFormatter()
        day.dateFormat = "yyyy-MM-dd"
        let mins = Int((m.duration / 60).rounded())
        let length = mins >= 60 ? String(format: "%dh %02dm", mins / 60, mins % 60) : "\(max(mins, m.duration > 0 ? 1 : 0))m"
        return template
            .replacingOccurrences(of: "{n}", with: String(format: "%0\(digits)d", n))
            .replacingOccurrences(of: "{name}", with: m.title)
            .replacingOccurrences(of: "{date}", with: day.string(from: m.created))
            .replacingOccurrences(of: "{length}", with: length)
            .trimmingCharacters(in: .whitespacesAndNewlines)
    }
}

// MARK: - Labelling, starring and renaming in the store (each change saves meeting.json)

extension MeetingStore {
    var allTags: [(tag: String, count: Int)] { AudioLibrary.allTags(meetings) }

    func setRating(_ rating: Int, for ids: [UUID]) {
        let r = min(5, max(0, rating))
        for id in ids where meeting(id)?.rating != r { update(id) { $0.rating = r } }
    }

    /// Star (1 star) when any isn't starred yet, else clear the stars of all.
    func toggleStar(_ ids: [UUID]) {
        let all = ids.compactMap(meeting)
        guard !all.isEmpty else { return }
        if all.allSatisfy(\.starred) { setRating(0, for: ids) } else { for m in all where !m.starred { update(m.id) { $0.rating = 1 } } }
    }

    func addTags(_ tags: [String], to ids: [UUID]) {
        let add = AudioLibrary.cleanTags(tags)
        guard !add.isEmpty else { return }
        // A tag already used elsewhere keeps the spelling it has there.
        let known = Dictionary(allTags.map { ($0.tag.lowercased(), $0.tag) }, uniquingKeysWith: { a, _ in a })
        let spelled = add.map { known[$0.lowercased()] ?? $0 }
        for id in ids {
            guard let m = meeting(id) else { continue }
            let merged = AudioLibrary.cleanTags(m.tags + spelled)
            if merged != m.tags { update(id) { $0.tags = merged } }
        }
    }

    func removeTag(_ tag: String, from ids: [UUID]) {
        for id in ids {
            guard let m = meeting(id), m.tags.contains(where: { $0.lowercased() == tag.lowercased() }) else { continue }
            update(id) { $0.tags.removeAll { $0.lowercased() == tag.lowercased() } }
        }
    }

    /// Renames a tag on every meeting that has it (merging into an existing tag of that name).
    func renameTag(_ old: String, to new: String) {
        guard let to = AudioLibrary.cleanTags([new]).first else { return }
        for m in meetings where m.tags.contains(where: { $0.lowercased() == old.lowercased() }) {
            update(m.id) { $0.tags = AudioLibrary.cleanTags($0.tags.map { $0.lowercased() == old.lowercased() ? to : $0 }) }
        }
    }

    func deleteTag(_ tag: String) { removeTag(tag, from: meetings.map(\.id)) }

    /// Renames each meeting from a template (see AudioLibrary.renamed), in the order given. Returns how many changed.
    @discardableResult
    func batchRename(_ ids: [UUID], template: String) -> Int {
        var done = 0
        for (i, id) in ids.enumerated() {
            guard let m = meeting(id) else { continue }
            let t = AudioLibrary.renamed(template, m, n: i + 1, of: ids.count)
            guard !t.isEmpty, t != m.title else { continue }
            rename(id, to: t)
            done += 1
        }
        return done
    }
}
