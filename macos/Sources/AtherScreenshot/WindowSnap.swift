import Carbon.HIToolbox
import AppKit

// Window snapping, the part without windows: what a layout is, where it lands on a display, which trigger area the
// pointer is in, the default set, the saved file and the import from Magnet. WindowSnapMac.swift moves the windows.
//
// A layout is a rectangle on a grid laid over the display: 24 × 12 cells on a landscape display, 12 × 24 on a portrait
// one. That divides evenly into halves, thirds, quarters, sixths and eighths. Rectangles are top-left based, y down.

struct GridRect: Codable, Hashable {
    var x: Int, y: Int, w: Int, h: Int
    init(_ x: Int, _ y: Int, _ w: Int, _ h: Int) { (self.x, self.y, self.w, self.h) = (x, y, w, h) }

    /// Inside the grid and at least one cell big, whatever a hand-edited file said.
    func clamped(_ a: SnapAxis) -> GridRect {
        let x = min(max(self.x, 0), a.cols - 1), y = min(max(self.y, 0), a.rows - 1)
        return GridRect(x, y, min(max(w, 1), a.cols - x), min(max(h, 1), a.rows - y))
    }
    func union(_ o: GridRect) -> GridRect {
        let l = min(x, o.x), t = min(y, o.y)
        return GridRect(l, t, max(x + w, o.x + o.w) - l, max(y + h, o.y + o.h) - t)
    }
}

enum SnapAxis: String, Codable, CaseIterable {
    case landscape, portrait
    var cols: Int { self == .landscape ? 24 : 12 }
    var rows: Int { self == .landscape ? 12 : 24 }
    var full: GridRect { GridRect(0, 0, cols, rows) }
    static func of(_ size: CGSize) -> SnapAxis { size.height > size.width ? .portrait : .landscape }
}

struct SnapLayout: Codable, Identifiable, Equatable {
    enum Kind: String, Codable { case area, center, restore, nextDisplay, previousDisplay }

    var id: String
    var name: String
    var kind: Kind = .area
    var area = GridRect(0, 0, 24, 12)
    var zones: [GridRect] = []   // trigger areas, on the same grid over the whole display
    var drag = true              // the trigger areas are on
    var hotkey = ""              // "Ctrl+Alt+Left", as in Settings; empty: none
    var menu = true              // listed in the menus
    var divider = false          // a line below it in the menus

    init(id: String = UUID().uuidString, name: String, kind: Kind = .area, area: GridRect = GridRect(0, 0, 24, 12), zones: [GridRect] = [],
         drag: Bool = true, hotkey: String = "", menu: Bool = true, divider: Bool = false) {
        (self.id, self.name, self.kind, self.area, self.zones) = (id, name, kind, area, zones)
        (self.drag, self.hotkey, self.menu, self.divider) = (drag, hotkey, menu, divider)
    }

    // A file from a later version or edited by hand may miss fields: they get their defaults.
    init(from d: Decoder) throws {
        let c = try d.container(keyedBy: CodingKeys.self)
        id = try c.decodeIfPresent(String.self, forKey: .id) ?? UUID().uuidString
        name = try c.decodeIfPresent(String.self, forKey: .name) ?? "Layout"
        kind = try c.decodeIfPresent(Kind.self, forKey: .kind) ?? .area
        area = try c.decodeIfPresent(GridRect.self, forKey: .area) ?? GridRect(0, 0, 24, 12)
        zones = try c.decodeIfPresent([GridRect].self, forKey: .zones) ?? []
        drag = try c.decodeIfPresent(Bool.self, forKey: .drag) ?? true
        hotkey = try c.decodeIfPresent(String.self, forKey: .hotkey) ?? ""
        menu = try c.decodeIfPresent(Bool.self, forKey: .menu) ?? true
        divider = try c.decodeIfPresent(Bool.self, forKey: .divider) ?? false
    }
}

struct SnapLayouts: Codable, Equatable {
    var landscape: [SnapLayout]
    var portrait: [SnapLayout]

    subscript(a: SnapAxis) -> [SnapLayout] {
        get { a == .landscape ? landscape : portrait }
        set { if a == .landscape { landscape = newValue } else { portrait = newValue } }
    }

    /// Everything inside the grid, every id once.
    func cleaned() -> SnapLayouts {
        var out = self
        for a in SnapAxis.allCases {
            var seen = Set<String>()
            out[a] = self[a].map { l in
                var l = l
                if l.id.isEmpty || seen.contains(l.id) { l.id = UUID().uuidString }
                seen.insert(l.id)
                l.area = l.area.clamped(a)
                l.zones = l.zones.map { $0.clamped(a) }
                return l
            }
        }
        return out
    }

    /// Every shortcut in use, once.
    var hotkeys: [String] {
        var seen = Set<String>()
        return (landscape + portrait).map(\.hotkey).filter { !$0.isEmpty && seen.insert($0).inserted }
    }

    /// What a shortcut does on a display. The same shortcut usually has a layout for each orientation.
    func layout(hotkey: String, on a: SnapAxis) -> SnapLayout? {
        guard let hk = Hotkey.parse(hotkey) else { return nil }
        return self[a].first { Hotkey.parse($0.hotkey) == hk }
    }

    /// By id or name, however it is spelled: "left-two-thirds", "Left Two Thirds" and "leftTwoThirds" are the same.
    func find(_ text: String, on a: SnapAxis) -> SnapLayout? {
        let key = Self.key(text)
        guard !key.isEmpty else { return nil }
        return self[a].first { $0.id == text } ?? self[a].first { Self.key($0.id) == key || Self.key($0.name) == key }
    }
    static func key(_ s: String) -> String { String(s.lowercased().unicodeScalars.filter { CharacterSet.alphanumerics.contains($0) }) }

    /// The same layout on a display of the other orientation, where the left and right thirds are the top and bottom ones.
    func counterpart(of id: String, on a: SnapAxis) -> SnapLayout? {
        let pairs = [("left", "top"), ("right", "bottom")].flatMap { l, p in ["Third", "TwoThirds"].map { (l + $0, p + $0) } }
        let there = pairs.first { $0.0 == id || $0.1 == id }.map { a == .landscape ? $0.0 : $0.1 }
        return self[a].first { $0.id == there ?? id && $0.kind == .area }
    }

    // MARK: where windows go

    /// The window frame for an area of a display's usable part (without the menu bar and Dock). Each edge is rounded on
    /// its own, so neighbours meet exactly. `gap` is the space between windows and around them.
    static func frame(_ g: GridRect, _ a: SnapAxis, in usable: CGRect, gap: CGFloat = 0) -> CGRect {
        let gap = min(max(0, gap), min(usable.width, usable.height) / CGFloat(a == .landscape ? a.cols : a.rows))
        let r = usable.insetBy(dx: gap / 2, dy: gap / 2)
        func x(_ i: Int) -> CGFloat { (r.minX + r.width * CGFloat(i) / CGFloat(a.cols)).rounded() }
        func y(_ i: Int) -> CGFloat { (r.minY + r.height * CGFloat(i) / CGFloat(a.rows)).rounded() }
        let f = CGRect(x: x(g.x), y: y(g.y), width: x(g.x + g.w) - x(g.x), height: y(g.y + g.h) - y(g.y))
        return gap > 0 ? f.insetBy(dx: gap / 2, dy: gap / 2).integral : f
    }

    /// An area's part of the display. A one-cell-thick area along an edge only counts close to that edge (`depth` points),
    /// so windows can still be dropped near the edges; a corner counts close to either of its edges.
    static func contains(_ z: GridRect, _ a: SnapAxis, _ p: CGPoint, display d: CGRect, depth: CGFloat) -> Bool {
        let cw = d.width / CGFloat(a.cols), ch = d.height / CGFloat(a.rows)
        let px = min(max(p.x, d.minX), d.maxX - 0.01) - d.minX, py = min(max(p.y, d.minY), d.maxY - 0.01) - d.minY
        let cx = Int(px / cw), cy = Int(py / ch)
        guard cx >= z.x, cx < z.x + z.w, cy >= z.y, cy < z.y + z.h else { return false }
        var near: [CGFloat] = []
        if z.w == 1 && z.x == 0 { near.append(px) }
        if z.w == 1 && z.x == a.cols - 1 { near.append(d.width - px) }
        if z.h == 1 && z.y == 0 { near.append(py) }
        if z.h == 1 && z.y == a.rows - 1 { near.append(d.height - py) }
        return near.isEmpty || near.contains { $0 <= depth }
    }

    /// The layout whose trigger area the pointer is in: the smallest one when several overlap.
    func hit(_ p: CGPoint, on a: SnapAxis, display: CGRect, depth: CGFloat) -> SnapLayout? {
        var best: (SnapLayout, Int)?
        for l in self[a] where l.drag && l.kind == .area {
            for z in l.zones where Self.contains(z, a, p, display: display, depth: depth) && z.w * z.h < best?.1 ?? .max { best = (l, z.w * z.h) }
        }
        return best?.0
    }

    /// Centered in the usable part, at its own size (or smaller, when it doesn't fit).
    static func centered(_ f: CGRect, in u: CGRect) -> CGRect {
        let w = min(f.width, u.width), h = min(f.height, u.height)
        return CGRect(x: (u.midX - w / 2).rounded(), y: (u.midY - h / 2).rounded(), width: w, height: h)
    }

    /// The same place on another display: its center keeps its relative spot, and it shrinks only when it must.
    static func moved(_ f: CGRect, from a: CGRect, to b: CGRect) -> CGRect {
        let w = min(f.width, b.width), h = min(f.height, b.height)
        let cx = b.minX + b.width * (f.midX - a.minX) / max(1, a.width), cy = b.minY + b.height * (f.midY - a.minY) / max(1, a.height)
        return inside(CGRect(x: (cx - w / 2).rounded(), y: (cy - h / 2).rounded(), width: w, height: h), b)
    }

    /// Pushed back where it can be seen. What doesn't fit keeps its top left corner visible.
    static func inside(_ f: CGRect, _ u: CGRect) -> CGRect {
        CGRect(x: max(u.minX, min(f.minX, u.maxX - f.width)), y: max(u.minY, min(f.minY, u.maxY - f.height)), width: f.width, height: f.height)
    }

    // MARK: the default set

    static let defaults = make(magnetKeys: false)
    static let magnetDefaults = make(magnetKeys: true)

    /// Ids whose default shortcut is a letter: ⌃⌥⇧ here (⌃⌥U, K, E, G and T already belong to captures), ⌃⌥ in Magnet.
    private static func make(magnetKeys: Bool) -> SnapLayouts {
        let l = magnetKeys ? "Ctrl+Alt+" : "Ctrl+Alt+Shift+"
        func both(_ a: SnapAxis) -> [SnapLayout] {
            let wide = a == .landscape
            func g(_ x: Int, _ y: Int, _ w: Int, _ h: Int) -> GridRect { GridRect(x, y, w, h) }
            let halves = wide ? [g(0, 0, 12, 12), g(12, 0, 12, 12), g(0, 0, 24, 6), g(0, 6, 24, 6)]
                              : [g(0, 0, 6, 24), g(6, 0, 6, 24), g(0, 0, 12, 12), g(0, 12, 12, 12)]
            let halfZones = wide ? [[g(0, 3, 1, 6)], [g(23, 3, 1, 6)], [g(0, 1, 1, 2), g(23, 1, 1, 2)], [g(0, 9, 1, 2), g(23, 9, 1, 2)]]
                                 : [[g(1, 23, 5, 1)], [g(6, 23, 5, 1)], [g(0, 1, 1, 4), g(11, 1, 1, 4)], [g(0, 19, 1, 4), g(11, 19, 1, 4)]]
            let (hw, hh) = (a.cols / 2, a.rows / 2)
            let thirds = wide ? [g(0, 0, 8, 12), g(8, 0, 8, 12), g(16, 0, 8, 12)] : [g(0, 0, 12, 8), g(0, 8, 12, 8), g(0, 16, 12, 8)]
            let thirdZones = wide ? [[g(1, 11, 6, 1)], [g(9, 11, 6, 1)], [g(17, 11, 6, 1)]]
                                  : [[g(0, 5, 1, 3), g(11, 5, 1, 3)], [g(0, 10, 1, 4), g(11, 10, 1, 4)], [g(0, 16, 1, 3), g(11, 16, 1, 3)]]
            let twos = wide ? [g(0, 0, 16, 12), g(4, 0, 16, 12), g(8, 0, 16, 12)] : [g(0, 0, 12, 16), g(0, 4, 12, 16), g(0, 8, 12, 16)]
            let twoZones = wide ? [[g(7, 11, 2, 1)], [g(11, 10, 2, 1)], [g(15, 11, 2, 1)]]
                                : [[g(0, 8, 1, 2), g(11, 8, 1, 2)], [g(1, 11, 1, 2), g(10, 11, 1, 2)], [g(0, 14, 1, 2), g(11, 14, 1, 2)]]
            let (first, last) = wide ? ("Left", "Right") : ("Top", "Bottom")
            return [
                SnapLayout(id: "left", name: "Left", area: halves[0], zones: halfZones[0], hotkey: "Ctrl+Alt+Left"),
                SnapLayout(id: "right", name: "Right", area: halves[1], zones: halfZones[1], hotkey: "Ctrl+Alt+Right"),
                SnapLayout(id: "up", name: "Up", area: halves[2], zones: halfZones[2], hotkey: "Ctrl+Alt+Up"),
                SnapLayout(id: "down", name: "Down", area: halves[3], zones: halfZones[3], hotkey: "Ctrl+Alt+Down", divider: true),
                SnapLayout(id: "topLeft", name: "Top Left", area: g(0, 0, hw, hh), zones: [g(0, 0, 1, 1)], hotkey: l + "U"),
                SnapLayout(id: "topRight", name: "Top Right", area: g(hw, 0, hw, hh), zones: [g(a.cols - 1, 0, 1, 1)], hotkey: l + "I"),
                SnapLayout(id: "bottomLeft", name: "Bottom Left", area: g(0, hh, hw, hh), zones: [g(0, a.rows - 1, 1, 1)], hotkey: l + "J"),
                SnapLayout(id: "bottomRight", name: "Bottom Right", area: g(hw, hh, hw, hh), zones: [g(a.cols - 1, a.rows - 1, 1, 1)], hotkey: l + "K", divider: true),
                SnapLayout(id: first.lowercased() + "Third", name: first + " Third", area: thirds[0], zones: thirdZones[0], hotkey: l + "D"),
                SnapLayout(id: "centerThird", name: "Center Third", area: thirds[1], zones: thirdZones[1], hotkey: l + "F"),
                SnapLayout(id: last.lowercased() + "Third", name: last + " Third", area: thirds[2], zones: thirdZones[2], hotkey: l + "G", divider: true),
                SnapLayout(id: first.lowercased() + "TwoThirds", name: first + " Two Thirds", area: twos[0], zones: twoZones[0], hotkey: l + "E"),
                SnapLayout(id: "centerTwoThirds", name: "Center Two Thirds", area: twos[1], zones: twoZones[1], hotkey: l + "R"),
                SnapLayout(id: last.lowercased() + "TwoThirds", name: last + " Two Thirds", area: twos[2], zones: twoZones[2], hotkey: l + "T", divider: true),
                SnapLayout(id: "nextDisplay", name: "Next Display", kind: .nextDisplay, area: a.full, hotkey: "Ctrl+Alt+Cmd+Right"),
                SnapLayout(id: "previousDisplay", name: "Previous Display", kind: .previousDisplay, area: a.full, hotkey: "Ctrl+Alt+Cmd+Left", divider: true),
                SnapLayout(id: "maximize", name: "Maximize", area: a.full, zones: [g(1, 0, a.cols - 2, 1)], hotkey: "Ctrl+Alt+Return"),
                SnapLayout(id: "center", name: "Center", kind: .center, area: g(a.cols / 4, a.rows / 4, hw, hh), hotkey: "Ctrl+Alt+C"),
                SnapLayout(id: "restore", name: "Restore", kind: .restore, area: g(a.cols / 4, a.rows / 4, hw, hh), hotkey: "Ctrl+Alt+Delete"),
            ]
        }
        return SnapLayouts(landscape: both(.landscape), portrait: both(.portrait))
    }

    /// Ready-made sets to add in the layouts window.
    static func extras(_ a: SnapAxis) -> [(title: String, layouts: [SnapLayout])] {
        func strips(_ n: Int) -> [SnapLayout] {
            let step = 24 / n
            return (0..<n).map { i in
                SnapLayout(name: "\(["First", "Second", "Third", "Fourth"][i]) \(a == .landscape ? "Column" : "Row")",
                           area: a == .landscape ? GridRect(i * step, 0, step, 12) : GridRect(0, i * step, 12, step), divider: i == n - 1)
            }
        }
        func cells(_ cols: Int, _ rows: Int) -> [SnapLayout] {
            let (w, h) = (a.cols / cols, a.rows / rows)
            return (0..<rows).flatMap { r in (0..<cols).map { c in
                SnapLayout(name: "Row \(r + 1), Column \(c + 1)", area: GridRect(c * w, r * h, w, h), divider: r == rows - 1 && c == cols - 1)
            } }
        }
        return a == .landscape
            ? [("Four columns", strips(4)), ("Sixths", cells(3, 2)), ("Eighths", cells(4, 2))]
            : [("Four rows", strips(4)), ("Sixths", cells(2, 3)), ("Eighths", cells(2, 4))]
    }

    // MARK: shortcuts

    /// Switches from one set's shortcuts to another's. Only shortcuts still at their default change, and one that a layout
    /// made or changed by the person already uses isn't taken from it.
    mutating func useKeys(of set: SnapLayouts, from old: SnapLayouts) {
        func same(_ a: String, _ b: String) -> Bool { Hotkey.parse(a) == Hotkey.parse(b) }
        for a in SnapAxis.allCases {
            let moving = self[a].indices.filter { i in old[a].contains { $0.id == self[a][i].id && !$0.hotkey.isEmpty && same($0.hotkey, self[a][i].hotkey) } }
            let kept = self[a].indices.filter { !moving.contains($0) }.map { self[a][$0].hotkey }
            for i in moving {
                guard let new = set[a].first(where: { $0.id == self[a][i].id })?.hotkey else { continue }
                self[a][i].hotkey = kept.contains { !$0.isEmpty && same($0, new) } ? "" : new
            }
        }
    }

    /// Takes a shortcut away from the layouts that have it, except `keep`. A shortcut can have one layout per orientation.
    mutating func release(_ hotkey: String, on axes: [SnapAxis] = SnapAxis.allCases, except keep: String? = nil) {
        guard let hk = Hotkey.parse(hotkey) else { return }
        for a in axes {
            for i in self[a].indices where self[a][i].id != keep && Hotkey.parse(self[a][i].hotkey) == hk { self[a][i].hotkey = "" }
        }
    }
}

// MARK: - Magnet

/// Reads the layouts someone set up in Magnet 3 (its "horizontalCommands" and "verticalCommands" settings): names, areas,
/// trigger areas, shortcuts, order and dividers.
enum MagnetImport {
    static let bundleID = "com.crowdcafe.windowmagnet"

    static func read(horizontal: Data, vertical: Data?) -> SnapLayouts? {
        guard let h = commands(horizontal, .landscape), !h.isEmpty else { return nil }
        let v = vertical.flatMap { commands($0, .portrait) } ?? []
        return SnapLayouts(landscape: h, portrait: v.isEmpty ? SnapLayouts.magnetDefaults.portrait : v).cleaned()
    }

    private static func commands(_ data: Data, _ a: SnapAxis) -> [SnapLayout]? {
        guard let list = try? JSONSerialization.jsonObject(with: data) as? [[String: Any]] else { return nil }
        var out: [SnapLayout] = []
        for c in list {
            if c["category"] as? String == "divider" {
                if !out.isEmpty { out[out.count - 1].divider = true }
                continue
            }
            let raw = c["name"] as? String ?? ""
            let known = raw.hasPrefix(prefix) ? String(raw.dropFirst(prefix.count)) : nil
            let standard = known.flatMap { id in SnapLayouts.defaults[a].first { $0.id == id } }
            var l: SnapLayout
            if let standard { l = standard } else if known == nil, !raw.isEmpty { l = SnapLayout(name: raw) } else { continue }
            l.divider = false
            let target = areas(c["targetArea"])
            if l.kind == .area {
                guard let first = target.first else { continue }
                l.area = target.dropFirst().reduce(first) { $0.union($1) }   // several pieces: the box around them
            }
            let trigger = c["activationArea"] as? [String: Any]
            l.zones = areas(trigger)
            l.drag = on(trigger)
            let key = c["keyboardShortcut"] as? [String: Any]
            l.hotkey = on(key) ? hotkey(key?["shortcut"] as? [String: Any]) : ""
            l.menu = on(c["visibleInMenuBar"] as? [String: Any])
            out.append(l)
        }
        return out
    }

    private static let prefix = "command:default.name."
    private static func on(_ d: [String: Any]?) -> Bool { d?["enabled"] as? Bool ?? false }

    private static func areas(_ v: Any?) -> [GridRect] {
        let segments = ((v as? [String: Any])?["area"] as? [String: Any])?["segments"] as? [[String: Any]] ?? []
        return segments.compactMap { s in
            guard let f = s["frame"] as? [[Int]], f.count == 2, f[0].count == 2, f[1].count == 2 else { return nil }
            return GridRect(f[0][0], f[0][1], f[1][0], f[1][1])
        }
    }

    private static func hotkey(_ s: [String: Any]?) -> String {
        guard let code = s?["carbonKeyCode"] as? Int, let m = s?["carbonModifiers"] as? Int, code >= 0 else { return "" }
        var hk = Hotkey(keyCode: UInt32(code), mods: [])
        for (bit, flag) in [(controlKey, .control), (optionKey, .option), (shiftKey, .shift), (cmdKey, .command)] as [(Int, NSEvent.ModifierFlags)]
        where m & bit != 0 { hk.mods.insert(flag) }
        return hk.mods.isEmpty ? "" : hk.text
    }
}

// MARK: - the saved layouts

/// The person's layouts, in window-layouts.json in Application Support. No file: the defaults.
final class SnapStore: ObservableObject {
    static let shared = SnapStore(folder: Settings.supportFolder)

    let url: URL
    var onChange: (() -> Void)?
    @Published private(set) var layouts: SnapLayouts
    /// The file is there but can't be read: the defaults are used, and the file is kept aside before the next save.
    private(set) var unreadable = false

    init(folder: URL) {
        url = folder.appendingPathComponent("window-layouts.json")
        layouts = .defaults
        guard let data = try? Data(contentsOf: url) else { return }
        if let l = Self.decode(data) { layouts = l } else { unreadable = true }
    }

    var isDefault: Bool { layouts == .defaults }

    func set(_ l: SnapLayouts) {
        let l = l.cleaned()
        guard l != layouts else { return }
        layouts = l
        save()
        onChange?()
    }

    func update(_ body: (inout SnapLayouts) -> Void) {
        var l = layouts
        body(&l)
        set(l)
    }

    private func save() {
        if unreadable {
            let aside = url.deletingPathExtension().appendingPathExtension("unreadable.json")
            try? FileManager.default.removeItem(at: aside)
            try? FileManager.default.moveItem(at: url, to: aside)
            unreadable = false
        }
        do { try Self.encode(layouts).write(to: url, options: .atomic) } catch {
            Toast.shared.show("Window layouts couldn't be saved", error.localizedDescription, ms: 6000)
        }
    }

    static func encode(_ l: SnapLayouts) throws -> Data {
        let e = JSONEncoder()
        e.outputFormatting = [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]
        return try e.encode(l)
    }
    /// nil when it isn't a layouts file. One without layouts is fine: someone may have deleted them all.
    static func decode(_ d: Data) -> SnapLayouts? {
        (try? JSONDecoder().decode(SnapLayouts.self, from: d))?.cleaned()
    }
}
