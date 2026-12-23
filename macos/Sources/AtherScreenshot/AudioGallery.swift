import AppKit
import SwiftUI

// The audio gallery's views, in the Meetings window: the search / filter / sort bar over the list, the chips of the
// filters set, the right-click menu shared by the list and the grid, stars and tags in a meeting's header, and the
// gallery itself, a grid of cards with each recording's waveform. Click selects, ⌘/⇧-click selects several, a
// double-click (or ↩) opens it; 0–5 rate, T tags, ⌫ moves to the Trash, as in the capture gallery.

private func col(_ n: NSColor) -> Color { Color(nsColor: n) }

private func clickFlags() -> (command: Bool, shift: Bool) {
    let f = NSEvent.modifierFlags
    return (f.contains(.command), f.contains(.shift))
}

// MARK: - Search, filter and sort

struct AudioFilterBar: View {
    @ObservedObject var m: MeetingsModel
    @State private var filtersOpen = false

    var body: some View {
        VStack(spacing: 6) {
            HStack(spacing: 6) {
                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundColor(col(Theme.muted))
                    TextField("Search recordings", text: $m.query).textFieldStyle(.plain).help("Searches titles, tags, notes and transcripts")
                    if !m.query.isEmpty {
                        Button { m.query = "" } label: { Image(systemName: "xmark.circle.fill") }.buttonStyle(.plain).foregroundColor(col(Theme.muted))
                    }
                }
                .padding(.horizontal, 10).padding(.vertical, 7)
                .background(RoundedRectangle(cornerRadius: 8).fill(col(Theme.raised)))
                Button { filtersOpen.toggle() } label: {
                    Image(systemName: "line.3.horizontal.decrease.circle" + (m.filter.hasConstraints ? ".fill" : ""))
                        .font(.system(size: 15)).foregroundColor(m.filter.hasConstraints ? col(Theme.accent) : col(Theme.textDim))
                }
                .buttonStyle(.plain).help("Filter: stars, tags, source, date, length…")
                .popover(isPresented: $filtersOpen, arrowEdge: .bottom) { AudioFilterPanel(m: m, store: m.store) }
                sortMenu
            }
            if m.filter.hasConstraints { AudioFilterChips(m: m) }
        }
    }

    private var sortMenu: some View {
        Menu {
            Picker("Sort", selection: $m.sort) { ForEach(AudioSort.allCases) { Text($0.label).tag($0) } }.pickerStyle(.inline).labelsHidden()
        } label: { Image(systemName: "arrow.up.arrow.down").font(.system(size: 13)) }
        .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
        .foregroundColor(col(Theme.textDim)).help("Sort: \(m.sort.label)")
    }
}

struct AudioFilterChips: View {
    @ObservedObject var m: MeetingsModel
    var body: some View {
        FlowLayout(spacing: 5) {
            ForEach(Array(m.filter.chips.enumerated()), id: \.offset) { _, c in
                Button { c.clear(&m.filter) } label: {
                    HStack(spacing: 3) { Text(c.label); Image(systemName: "xmark").font(.system(size: 8, weight: .bold)) }
                        .font(.system(size: 11)).padding(.horizontal, 7).padding(.vertical, 3)
                        .background(Capsule().fill(col(Theme.accent).opacity(0.18))).foregroundColor(col(Theme.accent))
                }
                .buttonStyle(.plain)
            }
            Button("Clear") { let t = m.filter.text; m.filter = AudioFilter(); m.filter.text = t }
                .buttonStyle(.link).font(.system(size: 11))
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

struct AudioFilterPanel: View {
    @ObservedObject var m: MeetingsModel
    @ObservedObject var store: MeetingStore

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            row("Stars") {
                Picker("", selection: $m.filter.minRating) {
                    Text("Any").tag(0)
                    ForEach(1...5, id: \.self) { Text(String(repeating: "★", count: $0) + ($0 < 5 ? "+" : "")).tag($0) }
                }.labelsHidden().pickerStyle(.segmented)
            }
            row("Source") {
                HStack(spacing: 10) {
                    ForEach(AudioSource.allCases) { s in
                        Toggle(isOn: Binding(get: { m.filter.sources.contains(s) },
                                             set: { if $0 { m.filter.sources.insert(s) } else { m.filter.sources.remove(s) } })) {
                            Label(s.label, systemImage: s.icon)
                        }.toggleStyle(.checkbox)
                    }
                }
            }
            HStack(spacing: 16) {
                row("Recorded") { Picker("", selection: $m.filter.period) { ForEach(AudioPeriod.allCases) { Text($0.label).tag($0) } }.labelsHidden().fixedSize() }
                row("Length") { Picker("", selection: $m.filter.length) { ForEach(AudioLength.allCases) { Text($0.label).tag($0) } }.labelsHidden().fixedSize() }
            }
            HStack(spacing: 16) {
                tri("Transcript", $m.filter.transcribed, yes: "Transcribed", no: "None")
                tri("Summary", $m.filter.summarized, yes: "Summarized", no: "None")
            }
            HStack(spacing: 16) {
                tri("Edits", $m.filter.edited, yes: "Edited", no: "Not edited")
                tri("Sound", $m.filter.cleaned, yes: "Cleaned up", no: "Original")
            }
            row("Tags") {
                let tags = store.allTags
                if tags.isEmpty {
                    Text("No tags yet. Right-click a recording › Add tags…").font(.system(size: 11)).foregroundColor(col(Theme.muted))
                } else {
                    FlowLayout(spacing: 5) {
                        ForEach(tags, id: \.tag) { t, n in
                            let on = m.filter.tags.contains { $0.lowercased() == t.lowercased() }
                            Button { toggle(t) } label: {
                                Text("\(t)  \(n)").font(.system(size: 11)).padding(.horizontal, 8).padding(.vertical, 3)
                                    .background(Capsule().fill(on ? col(Theme.accent) : col(Theme.raised)))
                                    .foregroundColor(on ? col(Theme.onAccent) : col(Theme.text))
                            }
                            .buttonStyle(.plain)
                            .contextMenu {
                                Button("Rename tag…") { Palette.shared.prompt("Rename tag “\(t)” everywhere", initial: t) { store.renameTag(t, to: $0) } }
                                Button("Delete tag from all recordings", role: .destructive) { store.deleteTag(t); m.filter.tags.removeAll { $0.lowercased() == t.lowercased() } }
                            }
                        }
                    }
                    .frame(width: 400, alignment: .leading)
                }
                Toggle("Only recordings without tags", isOn: $m.filter.untagged).toggleStyle(.checkbox).font(.system(size: 11))
            }
            HStack {
                Text("\(m.list.count) of \(store.meetings.count) recordings").font(.system(size: 11)).foregroundColor(col(Theme.muted))
                Spacer()
                Button("Clear filters") { let t = m.filter.text; m.filter = AudioFilter(); m.filter.text = t }.disabled(!m.filter.hasConstraints)
            }
        }
        .padding(16)
        .frame(width: 440)
    }

    private func toggle(_ t: String) {
        if let i = m.filter.tags.firstIndex(where: { $0.lowercased() == t.lowercased() }) { m.filter.tags.remove(at: i) } else { m.filter.tags.append(t) }
    }

    private func row<C: View>(_ title: String, @ViewBuilder _ c: () -> C) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            Text(title).font(.system(size: 11, weight: .semibold)).foregroundColor(col(Theme.muted))
            c()
        }
    }

    private func tri(_ title: String, _ v: Binding<Bool?>, yes: String, no: String) -> some View {
        row(title) {
            Picker("", selection: Binding(get: { v.wrappedValue.map { $0 ? 1 : 2 } ?? 0 }, set: { v.wrappedValue = $0 == 0 ? nil : $0 == 1 })) {
                Text("Any").tag(0); Text(yes).tag(1); Text(no).tag(2)
            }.labelsHidden().pickerStyle(.segmented).fixedSize()
        }
    }
}

// MARK: - Shared pieces

/// The right-click menu of a recording in the list or the gallery. Acts on the selection when the clicked one is in
/// it, else selects the clicked one first.
struct AudioMenu: View {
    @ObservedObject var m: MeetingsModel
    let meeting: Meeting

    var body: some View {
        let n = m.picked.contains(meeting.id) ? max(1, m.targets.count) : 1
        Button("Open") { m.open(meeting.id) }
        Divider()
        Button(n > 1 ? "Batch rename \(n) recordings…" : "Rename…") { ensure(); m.renameTargets() }
        Button("Add tags…") { ensure(); m.tagPicker() }
        let tags = m.picked.contains(meeting.id) ? m.targetTags : meeting.tags
        if !tags.isEmpty {
            Menu("Remove tag") { ForEach(tags, id: \.self) { t in Button(t) { ensure(); m.removeTag(t) } } }
        }
        Menu("Rate") {
            ForEach(0...5, id: \.self) { r in
                Button(r == 0 ? "No stars" : String(repeating: "★", count: r)) { ensure(); m.rate(r) }
            }
        }
        Button(meeting.starred && n == 1 ? "Remove star" : "Star") { ensure(); m.toggleStar() }
        Divider()
        Button("Show in Finder") { ensure(); m.revealTargets() }
        Divider()
        Button(n > 1 ? "Move \(n) recordings to Trash…" : "Move to Trash…", role: .destructive) { ensure(); m.deleteTargets() }
    }

    private func ensure() { if !m.picked.contains(meeting.id) { m.pick(meeting.id) } }
}

struct StarRating: View {
    let rating: Int
    var size: CGFloat = 12
    var set: ((Int) -> Void)?
    @State private var hover: Int?

    var body: some View {
        HStack(spacing: 1) {
            ForEach(1...5, id: \.self) { i in
                let on = i <= (hover ?? rating)
                Image(systemName: on ? "star.fill" : "star")
                    .font(.system(size: size))
                    .foregroundColor(on ? Color.yellow.opacity(0.9) : col(Theme.muted).opacity(0.6))
                    .contentShape(Rectangle())
                    .onHover { if set != nil { hover = $0 ? i : nil } }
                    .onTapGesture { set?(i == rating ? 0 : i) }   // the same star again clears the rating
            }
        }
        .help(set == nil ? "" : "Click a star to rate; click it again to clear")
    }
}

struct TagChip: View {
    let tag: String
    var remove: (() -> Void)?
    var body: some View {
        HStack(spacing: 3) {
            Text("#" + tag).lineLimit(1)
            if let remove {
                Button(action: remove) { Image(systemName: "xmark").font(.system(size: 7, weight: .bold)) }.buttonStyle(.plain).help("Remove this tag")
            }
        }
        .font(.system(size: 10.5)).padding(.horizontal, 6).padding(.vertical, 2)
        .background(Capsule().fill(col(Theme.raised)))
        .foregroundColor(col(Theme.textDim))
    }
}

/// Stars and tags under a meeting's title.
struct AudioLabelsRow: View {
    @ObservedObject var m: MeetingsModel
    let meeting: Meeting
    var body: some View {
        HStack(spacing: 8) {
            StarRating(rating: meeting.rating, size: 12) { r in m.store.setRating(r, for: [meeting.id]) }
            FlowLayout(spacing: 4) {
                ForEach(meeting.tags, id: \.self) { t in TagChip(tag: t) { m.store.removeTag(t, from: [meeting.id]) } }
                Button { m.picked = [meeting.id]; m.tagPicker() } label: {
                    Label(meeting.tags.isEmpty ? "Add tags" : "Tag", systemImage: "plus").font(.system(size: 10.5))
                }
                .buttonStyle(.plain).foregroundColor(col(Theme.muted)).help("Add tags (T in the gallery)")
            }
        }
    }
}

// MARK: - The gallery

/// Each recording's waveform, small, for the cards: from the waveform cache the Meetings window keeps next to the
/// audio (made once in the background when it isn't there yet).
final class AudioThumbs: ObservableObject {
    static let shared = AudioThumbs()
    @Published private(set) var bars: [URL: [Float]] = [:]
    private var pending: Set<URL> = []
    private let queue = DispatchQueue(label: "ather.audio-thumbs", qos: .utility)
    var peaksProvider: (URL) -> [Float] = { FileManager.default.fileExists(atPath: $0.path) ? Waveform.peaks($0) : [] }

    func bars(_ url: URL, count: Int = 56) -> [Float]? {
        if let b = bars[url] { return b }
        guard !pending.contains(url) else { return nil }
        pending.insert(url)
        let provider = peaksProvider
        queue.async {
            let peaks = provider(url)
            let out = AudioThumbs.downsample(peaks, to: count)
            DispatchQueue.main.async { self.bars[url] = out; self.pending.remove(url) }
        }
        return nil
    }

    static func downsample(_ p: [Float], to n: Int) -> [Float] {
        guard !p.isEmpty, n > 0 else { return [] }
        return (0..<n).map { i in
            let a = i * p.count / n, b = max(a + 1, (i + 1) * p.count / n)
            return p[a..<min(b, p.count)].max() ?? 0
        }
    }
}

struct AudioGalleryView: View {
    @ObservedObject var m: MeetingsModel
    @ObservedObject var store: MeetingStore
    @ObservedObject var thumbs = AudioThumbs.shared
    @FocusState private var focused: Bool

    var body: some View {
        let list = m.list
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Text("Audio gallery").font(.system(size: 20, weight: .bold)).foregroundColor(col(Theme.text))
                Text("\(list.count)\(list.count == store.meetings.count ? "" : " of \(store.meetings.count)")")
                    .font(.system(size: 13)).foregroundColor(col(Theme.muted)).monospacedDigit()
                Spacer()
                if m.picked.count > 1 {
                    Text("\(m.picked.count) selected").font(.system(size: 12)).foregroundColor(col(Theme.textDim))
                    Button("Tag…") { m.tagPicker() }
                    Menu("Rate") { ForEach(0...5, id: \.self) { r in Button(r == 0 ? "No stars" : String(repeating: "★", count: r)) { m.rate(r) } } }.fixedSize()
                    Button("Rename…") { m.renameTargets() }
                }
                Text("Sort: \(m.sort.label)").font(.system(size: 11)).foregroundColor(col(Theme.muted))
            }
            .padding(.horizontal, 22).padding(.top, 18).padding(.bottom, 12)
            Rectangle().fill(col(Theme.border)).frame(height: 1)
            if list.isEmpty {
                VStack(spacing: 10) {
                    Image(systemName: "waveform").font(.system(size: 40, weight: .light)).foregroundColor(col(Theme.muted))
                    Text(store.meetings.isEmpty ? "No recordings yet" : "Nothing matches these filters").font(.system(size: 15, weight: .semibold)).foregroundColor(col(Theme.text))
                    if !m.filter.isEmpty { Button("Clear search and filters") { m.filter = AudioFilter() } }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                ScrollView {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 230, maximum: 320), spacing: 14)], spacing: 14) {
                        ForEach(list) { meeting in
                            AudioCard(meeting: meeting, bars: thumbs.bars(meeting.playableURL), selected: m.picked.contains(meeting.id),
                                      open: meeting.id == m.selectedID, busy: store.busy.contains(meeting.id),
                                      rate: { r in store.setRating(r, for: [meeting.id]) })
                                .contentShape(Rectangle())
                                .onTapGesture(count: 2) { m.open(meeting.id) }
                                .simultaneousGesture(TapGesture().onEnded { let f = clickFlags(); m.pick(meeting.id, command: f.command, shift: f.shift); focused = true })
                                .contextMenu { AudioMenu(m: m, meeting: meeting) }
                        }
                    }
                    .padding(18)
                }
            }
        }
        .focusable()
        .focusEffectDisabled()
        .focused($focused)
        .onAppear { focused = true }
        .onKeyPress(characters: CharacterSet(charactersIn: "012345tT"), phases: .down) { k in
            if let r = Int(k.characters) { m.rate(r) } else { m.tagPicker() }
            return .handled
        }
        .onKeyPress(.return) { if let s = m.selectedID { m.open(s) }; return .handled }
        .onKeyPress(.delete) { m.deleteTargets(); return .handled }
    }
}

struct AudioCard: View {
    let meeting: Meeting
    let bars: [Float]?
    let selected: Bool
    let open: Bool
    let busy: Bool
    let rate: (Int) -> Void
    @State private var hover = false

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            ZStack(alignment: .topLeading) {
                RoundedRectangle(cornerRadius: 8).fill(col(Theme.bg))
                if let bars, bars.isEmpty {
                    Rectangle().fill(col(Theme.border)).frame(height: 1).frame(maxWidth: .infinity, maxHeight: .infinity).help("No audio file")
                } else if let bars {
                    HStack(alignment: .center, spacing: 2) {
                        ForEach(Array(bars.enumerated()), id: \.offset) { _, v in
                            Capsule().fill(col(Theme.accent).opacity(0.85)).frame(width: 2.2, height: max(2, CGFloat(v) * 50))
                        }
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    ProgressView().controlSize(.small).frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                HStack(spacing: 4) {
                    Image(systemName: meeting.source.icon).help(meeting.source.label)
                    Spacer()
                    if busy { ProgressView().controlSize(.mini) }
                    if meeting.soundIsClean { Image(systemName: "wand.and.stars").help("Cleaned-up sound") }
                    if !meeting.cuts.isEmpty { Image(systemName: "scissors").help("Edited") }
                    if meeting.hasSummary { Image(systemName: "sparkles").help("Has a summary") }
                    if meeting.transcript == .failed { Image(systemName: "exclamationmark.triangle.fill").foregroundColor(.orange) }
                }
                .font(.system(size: 10.5)).foregroundColor(col(Theme.muted)).padding(7)
                Text(MeetingFormat.clock(meeting.duration)).monospacedDigit().font(.system(size: 10.5, weight: .semibold))
                    .padding(.horizontal, 5).padding(.vertical, 2).background(Capsule().fill(Color.black.opacity(0.45)))
                    .foregroundColor(.white).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing).padding(6)
            }
            .frame(height: 74)
            Text(meeting.title).font(.system(size: 13, weight: .semibold)).foregroundColor(col(Theme.text)).lineLimit(1)
            HStack(spacing: 6) {
                Text(MeetingFormat.dateTime.string(from: meeting.created)).font(.system(size: 11)).foregroundColor(col(Theme.muted)).lineLimit(1)
                Spacer()
                if meeting.rating > 0 || hover { StarRating(rating: meeting.rating, size: 10, set: rate) }
            }
            HStack(spacing: 4) {   // always there, so cards in a row line up
                ForEach(meeting.tags.prefix(3), id: \.self) { TagChip(tag: $0) }
                if meeting.tags.count > 3 { Text("+\(meeting.tags.count - 3)").font(.system(size: 10)).foregroundColor(col(Theme.muted)) }
            }
            .frame(height: 18, alignment: .leading)
        }
        .padding(10)
        .background(RoundedRectangle(cornerRadius: 11).fill(selected ? col(Theme.selected) : col(Theme.surface)))
        .overlay(RoundedRectangle(cornerRadius: 11).stroke(selected ? col(Theme.accent) : (hover ? col(Theme.border) : .clear), lineWidth: selected ? 1.5 : 1))
        .onHover { hover = $0 }
        .help(meeting.tags.isEmpty ? meeting.title : meeting.title + "\n#" + meeting.tags.joined(separator: " #"))
    }
}
