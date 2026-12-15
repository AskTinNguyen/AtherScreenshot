import AppKit
import ApplicationServices

// Window snapping, the part with windows: finds the window being used or dragged, moves and sizes it through the
// Accessibility API, watches drags for trigger areas, shows where a window would land, and remembers where it was so
// Restore (or dragging it away) can give it its size back. Layouts and geometry are in WindowSnap.swift.
//
// All rectangles here are CoreGraphics global points: the top-left corner of the main display is 0,0 and y goes down,
// which is also what the Accessibility API uses.

// MARK: - a window that can be moved

/// Another app's window (Accessibility), or one of ours (AppKit: an app can't ask itself over Accessibility).
enum SnapWindow {
    case other(AXUIElement, pid: pid_t)
    case ours(NSWindow)

    var key: AnyHashable {
        switch self {
        case .other(let e, _): AnyHashable(e)
        case .ours(let w): AnyHashable(ObjectIdentifier(w))
        }
    }
    var pid: pid_t {
        switch self {
        case .other(_, let pid): pid
        case .ours: ProcessInfo.processInfo.processIdentifier
        }
    }
    var frame: CGRect? {
        switch self {
        case .other(let e, _): AX.frame(e)
        case .ours(let w): Geo.toCG(w.frame)
        }
    }
    var resizable: Bool {
        switch self {
        case .other(let e, _): AX.settable(e, kAXSizeAttribute)
        case .ours(let w): w.styleMask.contains(.resizable)
        }
    }
    var fullscreen: Bool {
        switch self {
        case .other(let e, _): AX.value(e, "AXFullScreen") as? Bool ?? false
        case .ours(let w): w.styleMask.contains(.fullScreen)
        }
    }

    /// Size, then position, then size again: macOS limits a size to the display the window is on, so the first may be
    /// cut short until the window has moved.
    func set(_ f: CGRect) {
        switch self {
        case .ours(let w):
            var f = f
            f.size = resizable ? CGSize(width: max(f.width, w.minSize.width), height: max(f.height, w.minSize.height)) : Geo.toCG(w.frame).size
            w.setFrame(Geo.toNS(f), display: true)
        case .other(let e, let pid):
            AX.withoutAnimation(pid) {
                let size = resizable
                if size { AX.setSize(e, f.size) }
                AX.setPosition(e, f.origin)
                if size { AX.setSize(e, f.size) }
            }
        }
    }
    func move(to p: CGPoint) {
        switch self {
        case .ours(let w): w.setFrame(Geo.toNS(CGRect(origin: p, size: w.frame.size)), display: true)
        case .other(let e, _): AX.setPosition(e, p)
        }
    }
}

/// The few Accessibility calls snapping needs. Every app gets half a second to answer, so a hung one can't hang us.
enum AX {
    static func app(_ pid: pid_t) -> AXUIElement {
        let a = AXUIElementCreateApplication(pid)
        AXUIElementSetMessagingTimeout(a, 0.5)
        return a
    }
    static func value(_ e: AXUIElement, _ name: String) -> AnyObject? {
        var v: CFTypeRef?
        return AXUIElementCopyAttributeValue(e, name as CFString, &v) == .success ? v : nil
    }
    static func element(_ e: AXUIElement, _ name: String) -> AXUIElement? {
        guard let v = value(e, name), CFGetTypeID(v) == AXUIElementGetTypeID() else { return nil }
        let el = v as! AXUIElement
        AXUIElementSetMessagingTimeout(el, 0.5)
        return el
    }
    static func settable(_ e: AXUIElement, _ name: String) -> Bool {
        var b: DarwinBoolean = false
        return AXUIElementIsAttributeSettable(e, name as CFString, &b) == .success && b.boolValue
    }
    static func frame(_ e: AXUIElement) -> CGRect? {
        guard let p = value(e, kAXPositionAttribute), let s = value(e, kAXSizeAttribute),
              CFGetTypeID(p) == AXValueGetTypeID(), CFGetTypeID(s) == AXValueGetTypeID() else { return nil }
        var f = CGRect.zero
        guard AXValueGetValue(p as! AXValue, .cgPoint, &f.origin), AXValueGetValue(s as! AXValue, .cgSize, &f.size) else { return nil }
        return f
    }
    static func setPosition(_ e: AXUIElement, _ p: CGPoint) {
        var p = p
        if let v = AXValueCreate(.cgPoint, &p) { AXUIElementSetAttributeValue(e, kAXPositionAttribute as CFString, v) }
    }
    static func setSize(_ e: AXUIElement, _ s: CGSize) {
        var s = s
        if let v = AXValueCreate(.cgSize, &s) { AXUIElementSetAttributeValue(e, kAXSizeAttribute as CFString, v) }
    }
    static func windows(_ pid: pid_t) -> [AXUIElement] {
        let list = value(app(pid), kAXWindowsAttribute) as? [AXUIElement] ?? []
        list.forEach { AXUIElementSetMessagingTimeout($0, 0.5) }
        return list
    }
    /// The app's window in use. Sheets and popovers count as the window they belong to.
    static func focusedWindow(_ pid: pid_t) -> AXUIElement? {
        let a = app(pid)
        return element(a, kAXFocusedWindowAttribute) ?? element(a, kAXMainWindowAttribute) ?? windows(pid).first
    }
    /// Apps that turn on AXEnhancedUserInterface (Chrome and Electron apps under some assistive tools) animate every
    /// move, and a size set during the animation is lost: it's off while we move the window.
    static func withoutAnimation(_ pid: pid_t, _ body: () -> Void) {
        let a = app(pid), name = "AXEnhancedUserInterface"
        let on = value(a, name) as? Bool ?? false
        if on { AXUIElementSetAttributeValue(a, name as CFString, kCFBooleanFalse) }
        body()
        if on { AXUIElementSetAttributeValue(a, name as CFString, kCFBooleanTrue) }
    }
}

// MARK: - snapping

final class WindowSnapper {
    static let shared = WindowSnapper()

    enum State: Equatable {
        case off, needsAccess, ready
        case paused(String)   // another window manager is running: its name
    }

    struct Failure: LocalizedError {
        var text: String
        var errorDescription: String? { text }
    }

    let store = SnapStore.shared
    private var s: Settings { .shared }
    private(set) var state = State.off
    private(set) var problems: [String: String] = [:]   // shortcut -> why it isn't active
    private var started = false
    private var accessTimer: Timer?
    private var own: [NSObjectProtocol] = []   // notifications of our own windows
    private let preview = SnapPreview()
    lazy var greenMenu = GreenButtonMenu(self)

    /// Where a window was before it was first arranged, and where arranging it put it.
    private struct Memory {
        var original: CGRect
        var target: CGRect    // where the layout is
        var snapped: CGRect   // where the window ended up (it may have a minimum size)
        var layout: String
        var pid: pid_t
    }
    private var memory: [AnyHashable: Memory] = [:]

    // MARK: lifecycle

    func start() {
        guard !started else { return }
        started = true
        store.onChange = { [weak self] in
            AppDelegate.shared?.registerHotkeys()
            self?.greenMenu.hide()
        }
        let nc = NotificationCenter.default
        own.append(nc.addObserver(forName: NSWindow.didMoveNotification, object: nil, queue: .main) { [weak self] n in self?.ownWindowMoved(n.object as? NSWindow) })
        own.append(nc.addObserver(forName: NSWindow.willCloseNotification, object: nil, queue: .main) { [weak self] n in
            if let w = n.object as? NSWindow { self?.memory[SnapWindow.ours(w).key] = nil }
        })
        // Accessibility can be allowed or taken away, and Magnet started or quit, at any time. macOS doesn't say so reliably
        // (it announces no menu-bar apps), so look.
        accessTimer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in self?.check() }
        accessTimer?.tolerance = 1
        apply()
    }

    func stop() {
        accessTimer?.invalidate()
        own.forEach(NotificationCenter.default.removeObserver)
        own = []
        unwatchMouse()
        preview.hide()
    }

    private func check() {
        let pids = Set(NSWorkspace.shared.runningApplications.map(\.processIdentifier))
        memory = memory.filter { pids.contains($0.value.pid) }
        if currentState() != state { apply() }
    }

    private func currentState() -> State {
        Self.state(on: s.bool("WindowSnap"), trusted: AXIsProcessTrusted(), running: NSWorkspace.shared.runningApplications.filter { !$0.isTerminated }.compactMap(\.bundleIdentifier))
    }

    /// Other window managers, by bundle id. Two at once would move every window twice.
    static let managers = [
        MagnetImport.bundleID: "Magnet", "com.knollsoft.Rectangle": "Rectangle", "com.knollsoft.Hookshot": "Rectangle Pro",
        "com.hegenberg.BetterSnapTool": "BetterSnapTool", "com.manytricks.Moom": "Moom", "com.MrKai77.Loop": "Loop",
        "com.divisiblebyzero.Spectacle": "Spectacle", "com.sempliva.Tiles": "Tiles",
    ]

    static func state(on: Bool, trusted: Bool, running: [String]) -> State {
        if !on { return .off }
        if let other = running.compactMap({ managers[$0] }).sorted().first { return .paused(other) }
        return trusted ? .ready : .needsAccess
    }

    /// Follows the settings, the permission and other window managers.
    func apply() {
        guard started else { return }
        let was = state
        state = currentState()
        unwatchMouse()
        greenMenu.hide()
        if state == .ready && (s.bool("SnapDrag") || s.bool("SnapGreenButton")) { watchMouse() }
        if state != was {
            AppDelegate.shared?.registerHotkeys()
            SnapStatus.shared.objectWillChange.send()
            if case .paused(let name) = state, !UserDefaults.standard.bool(forKey: "SnapPausedTold") {
                UserDefaults.standard.set(true, forKey: "SnapPausedTold")
                Toast.shared.show("Window layouts are paused", "\(name) is running, and two window managers would fight over your windows. Quit \(name) to use Ather Screenshot's. Click for your options.", ms: 9000) { LayoutsWindow.show() }
            } else if state == .ready, AppDelegate.shared != nil, !UserDefaults.standard.bool(forKey: "SnapTold") {
                UserDefaults.standard.set(true, forKey: "SnapTold")
                Toast.shared.show("New: window layouts", "Drag a window to an edge or corner, or press ⌃⌥ with an arrow key. Click to see every layout; Settings › Windows turns it off.", ms: 9000) { LayoutsWindow.show() }
            }
        }
    }

    /// Called by AppDelegate.registerHotkeys after the commands' and prompts' shortcuts.
    func registerHotkeys() {
        problems = [:]
        defer { SnapStatus.shared.objectWillChange.send() }
        guard state == .ready else { return }
        for text in store.layouts.hotkeys {
            guard let hk = Hotkey.parse(text) else { problems[text] = "“\(text)” isn’t a valid shortcut"; continue }
            if !HotkeyCenter.shared.register(hk, action: { [weak self] in self?.pressed(text) }) {
                let owner = kCmds.first { Hotkey.parse(s.hotkey($0.cmd)) == hk }
                problems[text] = owner.map { "\(hk.display) already runs “\($0.title)”" } ?? "\(hk.display) is taken by a prompt, macOS or another app"
            }
        }
    }

    // MARK: running a layout

    private func pressed(_ hotkey: String) {
        report {
            let w = try self.activeWindow()
            guard let f = w.frame, let screen = Self.screen(for: f) else { throw Failure(text: "That window can't be moved.") }
            guard let l = self.store.layouts.layout(hotkey: hotkey, on: Self.axis(screen)) else {
                throw Failure(text: "\(Hotkey.display(hotkey)) has no layout for \(Self.axis(screen) == .portrait ? "portrait" : "landscape") displays.")
            }
            try self.run(l, on: w)
        }
    }

    /// From a menu, the palette or the command line. `pid`: the app whose window is meant, the front one by default.
    func runByUser(_ id: String, pid: pid_t? = nil) {
        report {
            let w = try self.activeWindow(pid)
            try self.run(try self.layout(id, for: w), on: w)
        }
    }

    private func report(_ body: () throws -> Void) {
        do { try body() } catch { Toast.shared.show("Can't arrange the window", error.localizedDescription, ms: 4000) }
    }

    func layout(_ name: String, for w: SnapWindow) throws -> SnapLayout {
        guard let f = w.frame, let screen = Self.screen(for: f) else { throw Failure(text: "That window can't be moved.") }
        return try layout(name, on: Self.axis(screen))
    }
    func layout(_ name: String, on a: SnapAxis) throws -> SnapLayout {
        if let l = store.layouts.find(name, on: a) { return l }
        throw Failure(text: "There's no layout called “\(name)”. The layouts are: " + store.layouts[a].map(\.name).joined(separator: ", ") + ".")
    }

    /// Why windows can't be arranged right now, if so. Asks for Accessibility when that's all that is missing.
    func requireReady(ask: Bool = true) throws {
        switch state {
        case .ready:
            if AXIsProcessTrusted() { return }
            apply()
            fallthrough
        case .needsAccess:
            if ask { QuickPromptsMac.askForAccessibility() }
            throw Failure(text: "Allow Ather Screenshot in System Settings › Privacy & Security › Accessibility, then try again.")
        case .off: throw Failure(text: "Window layouts are turned off (Settings › Windows).")
        case .paused(let name): throw Failure(text: "\(name) is running. Quit it to arrange windows with Ather Screenshot.")
        }
    }

    func activeWindow(_ pid: pid_t? = nil) throws -> SnapWindow {
        try requireReady()
        let front = pid.flatMap { NSRunningApplication(processIdentifier: $0) } ?? NSWorkspace.shared.frontmostApplication
        guard let front else { throw Failure(text: "No window is active.") }
        if front.processIdentifier == ProcessInfo.processInfo.processIdentifier {
            guard let w = [NSApp.keyWindow, NSApp.mainWindow].compactMap({ $0 }).first(where: { $0.styleMask.contains(.titled) })
                    ?? NSApp.orderedWindows.first(where: { $0.isVisible && $0.styleMask.contains(.titled) }) else { throw Failure(text: "No window is active.") }
            return .ours(w)
        }
        guard !isExcluded(front) else { throw Failure(text: "\(front.localizedName ?? "This app") is on your “Leave these apps alone” list (Settings › Windows).") }
        guard let w = AX.focusedWindow(front.processIdentifier) else { throw Failure(text: "\(front.localizedName ?? "The app") has no window to arrange.") }
        return .other(w, pid: front.processIdentifier)
    }

    /// Moves the window. `before`: where it was when a drag began, which is what Restore should bring back.
    @discardableResult
    func run(_ l: SnapLayout, on w: SnapWindow, display: NSScreen? = nil, before: CGRect? = nil) throws -> CGRect {
        guard let now = w.frame, let here = Self.screen(for: now) else { throw Failure(text: "That window can't be moved.") }
        guard !w.fullscreen else { throw Failure(text: "The window is in full screen. Leave full screen first.") }
        let old = memory[w.key]
        let untouched = old.map { m in Self.near(m.snapped, now, 3) || before.map { Self.near(m.snapped, $0, 3) } ?? false } ?? false
        let original = untouched ? old!.original : (before ?? now)
        let screen = display ?? here
        let gap = CGFloat(s.int("SnapGap"))

        switch l.kind {
        case .area:
            return place(w, SnapLayouts.frame(l.area, Self.axis(screen), in: Self.usable(screen), gap: gap), on: screen, original: original, layout: l.id)
        case .center:
            return place(w, SnapLayouts.centered(now, in: Self.usable(screen)), on: screen, original: original, layout: l.id)
        case .restore:
            guard let old else { throw Failure(text: "Nothing to restore: the window hasn't been arranged yet.") }
            memory[w.key] = nil
            let home = Self.screen(for: old.original) ?? screen
            w.set(SnapLayouts.inside(old.original, Self.usable(home)))
            return w.frame ?? old.original
        case .nextDisplay, .previousDisplay:
            let all = NSScreen.screens.sorted { ($0.frame.minX, $0.frame.minY) < ($1.frame.minX, $1.frame.minY) }
            guard all.count > 1, let i = all.firstIndex(of: here) else { throw Failure(text: "There's only one display.") }
            let to = all[(i + (l.kind == .nextDisplay ? 1 : all.count - 1)) % all.count]
            // A window in a layout takes the same layout there (it may be portrait); any other keeps its relative place.
            if untouched, let same = old.flatMap({ m in store.layouts[Self.axis(to)].first { $0.id == m.layout && $0.kind == .area } }) {
                return place(w, SnapLayouts.frame(same.area, Self.axis(to), in: Self.usable(to), gap: gap), on: to, original: original, layout: same.id)
            }
            return place(w, SnapLayouts.moved(now, from: Self.usable(here), to: Self.usable(to)), on: to, original: original, layout: l.id)
        }
    }

    /// Any frame an AI agent asks for, remembered for Restore like a layout.
    func run(frame f: CGRect, on w: SnapWindow) throws -> CGRect {
        guard let now = w.frame else { throw Failure(text: "That window can't be moved.") }
        guard !w.fullscreen else { throw Failure(text: "The window is in full screen. Leave full screen first.") }
        guard let screen = Self.screen(for: f) else { throw Failure(text: "That place is off screen. get_status lists the displays.") }
        let old = memory[w.key]
        return place(w, f, on: screen, original: old.map { Self.near($0.snapped, now, 3) } == true ? old!.original : now, layout: "")
    }

    private func place(_ w: SnapWindow, _ target: CGRect, on screen: NSScreen, original: CGRect, layout: String) -> CGRect {
        let end = put(w, target, on: screen)
        memory[w.key] = Memory(original: original, target: target, snapped: end, layout: layout, pid: w.pid)
        // Some apps finish resizing a moment later, and may have ended up somewhere else.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { [weak self] in
            guard let self, let m = self.memory[w.key], m.target == target, m.snapped == end, NSEvent.pressedMouseButtons == 0, w.frame != end else { return }
            self.memory[w.key]?.snapped = self.put(w, target, on: screen)
        }
        return end
    }

    private func put(_ w: SnapWindow, _ target: CGRect, on screen: NSScreen) -> CGRect {
        w.set(target)
        guard let got = w.frame else { return target }
        let fixed = Self.fit(got, target: target, usable: Self.usable(screen), resizable: w.resizable, tolerance: CGFloat(s.int("SnapGap")) + 2)
        if fixed.origin != got.origin { w.move(to: fixed.origin) }
        return w.frame ?? fixed
    }

    /// Where a window belongs when it couldn't take the target's size (a minimum size, or a fixed one): against the same
    /// display edges, centered where the target touches neither, and never off the display.
    static func fit(_ got: CGRect, target t: CGRect, usable u: CGRect, resizable: Bool, tolerance: CGFloat) -> CGRect {
        func axis(_ size: CGFloat, _ lo: CGFloat, _ hi: CGFloat, _ ulo: CGFloat, _ uhi: CGFloat) -> CGFloat {
            if size <= hi - lo + 1 && (resizable || size == hi - lo) { return lo }   // fits; smaller only by a text row or so
            let atLo = lo - ulo <= tolerance, atHi = uhi - hi <= tolerance
            let p = atLo == atHi ? (lo + hi - size) / 2 : atLo ? lo : hi - size
            return max(ulo, min(p, uhi - size)).rounded()
        }
        return CGRect(x: axis(got.width, t.minX, t.maxX, u.minX, u.maxX), y: axis(got.height, t.minY, t.maxY, u.minY, u.maxY),
                      width: got.width, height: got.height)
    }

    func canRestore(_ w: SnapWindow) -> Bool { memory[w.key] != nil }

    // MARK: displays

    static func axis(_ s: NSScreen) -> SnapAxis { .of(s.frame.size) }
    static func usable(_ s: NSScreen) -> CGRect { Geo.toCG(s.visibleFrame) }

    /// The orientation of the display the window in use is on, for listing its layouts.
    static func frontAxis() -> SnapAxis {
        let pid = NSWorkspace.shared.frontmostApplication?.processIdentifier
        let front = Capture.windows().first { $0.pid == pid }?.frame ?? NSApp.keyWindow.map { Geo.toCG($0.frame) }
        return axis(front.flatMap(screen) ?? Geo.mouseScreen)
    }

    /// The display most of the window is on.
    static func screen(for f: CGRect) -> NSScreen? {
        func area(_ s: NSScreen) -> CGFloat {
            let i = Geo.toCG(s.frame).intersection(f)
            return i.isNull ? 0 : i.width * i.height
        }
        let best = NSScreen.screens.max { area($0) < area($1) }
        return best.flatMap { area($0) > 0 ? $0 : nil }
    }

    static func near(_ a: CGRect, _ b: CGRect, _ d: CGFloat) -> Bool {
        abs(a.minX - b.minX) <= d && abs(a.minY - b.minY) <= d && abs(a.width - b.width) <= d && abs(a.height - b.height) <= d
    }

    // MARK: excluded apps

    func isExcluded(_ app: NSRunningApplication?) -> Bool {
        QuickPromptsMac.isExcluded(bundleID: app?.bundleIdentifier ?? "", name: app?.localizedName ?? "", list: s.string("SnapExcluded"))
    }

    func toggleExcluded(_ app: NSRunningApplication?) {
        guard let app, let id = app.bundleIdentifier ?? app.localizedName else { return }
        var list = s.string("SnapExcluded").split(separator: ";").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
        if isExcluded(app) {
            list.removeAll { QuickPromptsMac.isExcluded(bundleID: app.bundleIdentifier ?? "", name: app.localizedName ?? "", list: $0) }
        } else { list.append(id) }
        s.set("SnapExcluded", list.joined(separator: "; "))
    }

    // MARK: windows on screen

    struct Listed { var id: CGWindowID, pid: pid_t, frame: CGRect }

    private static func onScreen() -> [[String: Any]] {
        CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
    }
    /// The front app window at a point, ours included.
    static func window(at p: CGPoint, in list: [[String: Any]] = onScreen()) -> Listed? {
        for d in list where d[kCGWindowLayer as String] as? Int == 0 {
            if let w = listed(d), w.frame.contains(p), w.frame.width > 40, w.frame.height > 30, d[kCGWindowAlpha as String] as? Double ?? 1 > 0.01 { return w }
        }
        return nil
    }
    private static func listed(_ d: [String: Any]) -> Listed? {
        guard let id = d[kCGWindowNumber as String] as? CGWindowID, let pid = d[kCGWindowOwnerPID as String] as? pid_t,
              let b = d[kCGWindowBounds as String] as? NSDictionary, let f = CGRect(dictionaryRepresentation: b) else { return nil }
        return Listed(id: id, pid: pid, frame: f)
    }
    static func listed(_ id: CGWindowID) -> Listed? {
        (CGWindowListCopyWindowInfo(.optionIncludingWindow, id) as? [[String: Any]])?.first.flatMap(listed)
    }

    /// The movable window for one on the window list. Accessibility has no public link between the two, so it's the app's
    /// window of the same size that is closest (while it's dragged, the two can be a step apart).
    func resolve(_ w: Listed) -> SnapWindow? {
        if w.pid == ProcessInfo.processInfo.processIdentifier { return Self.ours(w).map { .ours($0) } }
        let windows = AX.windows(w.pid).compactMap { e in AX.frame(e).map { (e, $0) } }
        return Self.closest(to: w.frame, in: windows.map(\.1)).map { .other(windows[$0].0, pid: w.pid) }
    }
    /// One of our windows with a title bar: pins, bars and panels are never arranged.
    private static func ours(_ w: Listed) -> NSWindow? {
        NSApp.window(withWindowNumber: Int(w.id)).flatMap { $0.styleMask.contains(.titled) ? $0 : nil }
    }
    /// The one window with this title and frame, for an agent that named it: windows stacked exactly are told apart by title.
    func resolve(_ w: Listed, title: String) throws -> SnapWindow? {
        guard w.pid != ProcessInfo.processInfo.processIdentifier else { return resolve(w) }
        let same = AX.windows(w.pid).filter { e in AX.frame(e).map { Self.near($0, w.frame, 2) } ?? false }
        if same.count < 2 { return same.first.map { .other($0, pid: w.pid) } ?? resolve(w) }
        let named = same.filter { AX.value($0, kAXTitleAttribute) as? String == title }
        guard named.count == 1 else { throw Failure(text: "Several windows of this app are in exactly the same place and can't be told apart. Move one first.") }
        return .other(named[0], pid: w.pid)
    }
    static func closest(to f: CGRect, in frames: [CGRect]) -> Int? {
        func apart(_ o: CGRect) -> CGFloat { abs(o.minX - f.minX) + abs(o.minY - f.minY) }
        return frames.indices.filter { abs(frames[$0].width - f.width) <= 4 && abs(frames[$0].height - f.height) <= 4 && apart(frames[$0]) < 400 }
            .min { apart(frames[$0]) < apart(frames[$1]) }
    }

    // MARK: dragging

    // AppKit's event monitors: they only listen, after the fact, so a drag is never delayed or changed (an event tap that
    // only listens would need the Input Monitoring permission too). The window server says whether a window really moves
    // with the pointer, so selecting text or dragging a file near an edge does nothing.
    private var monitors: [Any] = []
    private(set) var heard = 0   // events seen (for --snap-check)

    private enum Drag {
        case none
        case watching(Listed, since: CFTimeInterval)        // the button is down on this window; it hasn't moved yet
        case moving(Listed, SnapWindow?, start: CGRect)     // start: what Restore brings back
        case ignored                                        // a resize, or an app to leave alone
    }
    private var drag = Drag.none
    private var lastLook: CFTimeInterval = 0
    private var downAt = CGPoint.zero
    private var pressed: Listed?
    private var before: Set<CGWindowID> = []   // the windows there were when the button went down
    private var misses = 0
    private var touchedEdge = false
    private var ownTimer: Timer?
    private var option = false
    /// Holding ⌥ leaves the window to macOS, which has its own tiling on that key. (--snap-check turns this off to have both tile.)
    var optionSkips = true
    private var hit: (layout: SnapLayout, screen: NSScreen)?
    /// macOS was seen tiling a dragged window too. Its settings can say otherwise, so what it does is what counts.
    private(set) var macOSTiled = false

    private func watchMouse() {
        var mask: NSEvent.EventTypeMask = [.leftMouseDown, .leftMouseDragged, .leftMouseUp]
        if s.bool("SnapGreenButton") { mask.insert(.mouseMoved) }
        // Global: events going to other apps. Local: to our own windows.
        if let m = NSEvent.addGlobalMonitorForEvents(matching: mask, handler: { [weak self] e in self?.event(e) }) { monitors.append(m) }
        if let m = NSEvent.addLocalMonitorForEvents(matching: mask, handler: { [weak self] e in self?.event(e); return e }) { monitors.append(m) }
    }

    private func unwatchMouse() {
        monitors.forEach(NSEvent.removeMonitor)
        monitors = []
        endDrag()
    }

    private func endDrag() {
        drag = .none
        hit = nil
        misses = 0
        touchedEdge = false
        ownTimer?.invalidate()
        ownTimer = nil
        preview.hide()
    }

    private func event(_ e: NSEvent) {
        heard += 1
        let p = e.cgEvent?.location ?? Geo.mouse
        option = e.modifierFlags.contains(.option)
        switch e.type {
        case .leftMouseDown:
            endDrag()
            if s.bool("SnapDrag") {   // now: by the first drag event the pointer can be off the window already
                let list = Self.onScreen()
                pressed = Self.window(at: p, in: list)
                before = Set(list.compactMap { $0[kCGWindowNumber as String] as? CGWindowID })
            }
            downAt = p
            greenMenu.mouseDown(p)
        case .leftMouseDragged:
            guard s.bool("SnapDrag") else { return }
            dragged(p)
        case .leftMouseUp: dropped()
        case .mouseMoved: greenMenu.mouseMoved(p)
        default: break
        }
    }

    private func dragged(_ p: CGPoint) {
        let now = CACurrentMediaTime()
        switch drag {
        case .ignored: return
        case .none:
            guard let w = pressed, w.pid != ProcessInfo.processInfo.processIdentifier || Self.ours(w) != nil else { drag = .ignored; return }
            drag = isExcluded(NSRunningApplication(processIdentifier: w.pid)) ? .ignored : .watching(w, since: now)
            lastLook = now
        case .watching(let w, let since):
            guard now - lastLook > 0.025 else { return }
            lastLook = now
            guard let f = Self.listed(w.id)?.frame else { drag = .ignored; return }
            let sized = f.size != w.frame.size
            // A resize starts at the window's border. A drag can change the size too: macOS gives a window it tiled its old one.
            if sized && Self.onBorder(downAt, w.frame) { drag = .ignored; return }
            if sized || f.origin != w.frame.origin {
                drag = .moving(w, nil, start: w.frame)
                claim()
                return moved(p)
            }
            // A browser tab torn off becomes a new window under the pointer: look again now and then.
            if now - since > 0.4, let n = Self.window(at: p) {
                drag = before.contains(n.id) ? .watching(w, since: now)
                    : isExcluded(NSRunningApplication(processIdentifier: n.pid)) ? .ignored : .watching(n, since: now)
            }
        case .moving(_, let known, _):
            if known == nil, misses < 6, now - lastLook > 0.05 { lastLook = now; claim() }
            moved(p)
        }
    }

    /// AppKit keeps the mouse events of our own windows' drags to itself, so those are followed by looking.
    private func ownWindowMoved(_ w: NSWindow?) {
        guard state == .ready, s.bool("SnapDrag"), ownTimer == nil, let w, w.styleMask.contains(.titled), NSEvent.pressedMouseButtons & 1 == 1 else { return }
        if pressed?.id != CGWindowID(w.windowNumber) { return }   // moved by something else while the button is down
        let t = Timer(timeInterval: 0.02, repeats: true) { [weak self] _ in
            guard let self else { return }
            self.option = NSEvent.modifierFlags.contains(.option)
            if NSEvent.pressedMouseButtons & 1 == 1 { self.dragged(Geo.mouse) } else { self.dropped() }
        }
        ownTimer = t
        RunLoop.main.add(t, forMode: .common)
    }

    static func onBorder(_ p: CGPoint, _ f: CGRect) -> Bool { f.insetBy(dx: -8, dy: -8).contains(p) && !f.insetBy(dx: 5, dy: 5).contains(p) }

    /// Finds the window being dragged for the Accessibility API. Dragged out of its layout, it gets its old size back,
    /// under the pointer.
    private func claim() {
        guard case .moving(let w, nil, _) = drag, let now = Self.listed(w.id) else { return }
        let asked = CACurrentMediaTime()
        guard let win = resolve(now) else {
            misses += CACurrentMediaTime() - asked > 0.2 ? 6 : 1   // an app that doesn't answer must not hold the drag up
            return
        }
        guard let m = memory[win.key], Self.near(w.frame, m.snapped, 3) else { drag = .moving(w, win, start: w.frame); return }
        drag = .moving(w, win, start: m.original)
        guard s.bool("SnapRestoreSize") else { return }
        memory[win.key] = nil
        if !win.fullscreen, win.resizable, abs(now.frame.width - w.frame.width) <= 3, abs(now.frame.height - w.frame.height) <= 3, m.original.size != w.frame.size {
            win.set(Self.unsnapped(w.frame, to: m.original.size, grabbed: downAt, pointer: Geo.mouse))
        }
    }

    /// The window at its old size while it's dragged: the pointer stays at the same relative spot of its title bar. `f` and
    /// `grabbed`: the window and the pointer when the drag began (by now both have moved, not always in step).
    static func unsnapped(_ f: CGRect, to size: CGSize, grabbed g: CGPoint, pointer p: CGPoint) -> CGRect {
        let along = f.width > 0 ? min(max((g.x - f.minX) / f.width, 0), 1) : 0.5
        return CGRect(x: (p.x - size.width * along).rounded(), y: (p.y - (g.y - f.minY)).rounded(), width: size.width, height: size.height)
    }

    private func moved(_ p: CGPoint) {
        let screen = Geo.screen(at: p), axis = Self.axis(screen)
        let display = Geo.toCG(screen.frame), depth = CGFloat(s.int("SnapEdge"))
        if !display.insetBy(dx: depth, dy: depth).contains(p) { touchedEdge = true }
        // Center Two Thirds is reached by sliding in from the edge; its area alone is too far from any edge to be meant.
        guard !(option && optionSkips), let l = store.layouts.hit(p, on: axis, display: display, depth: depth), touchedEdge || l.id != "centerTwoThirds" else {
            if hit != nil { hit = nil; preview.hide() }
            return
        }
        if hit?.layout.id == l.id && hit?.screen == screen { return }
        hit = (l, screen)
        preview.show(SnapLayouts.frame(l.area, axis, in: Self.usable(screen), gap: CGFloat(s.int("SnapGap"))), name: l.name)
    }

    private func dropped() {
        defer { endDrag() }
        guard case .moving(let w, let known, let start) = drag, let hit, !(option && optionSkips) else { return }
        // Its preview may be gone already by the time this is heard, so what it could do counts too.
        let both = Self.macOSTiling(), maybe = both || option || SnapSetup.macOSTiles
        // Once the app has finished its side of the drag, and macOS its own tiling: that animates the window for 0.3 s.
        DispatchQueue.main.asyncAfter(deadline: .now() + (both ? 0.33 : 0.03)) {
            guard let win = known ?? Self.listed(w.id).flatMap({ self.resolve($0) }) else { return }
            self.report { try self.run(hit.layout, on: win, display: hit.screen, before: start) }
            let now = CACurrentMediaTime()
            self.hold(win, on: hit.screen, until: now + 0.8, end: now + 2, tries: maybe ? .max : 3)
            if both { self.tellAboutMacOSTiling() }
        }
    }

    /// macOS (15 and later) is showing where it would tile the dragged window: its window manager has a window of its own
    /// among the app windows.
    private static func macOSTiling() -> Bool {
        guard let wm = NSRunningApplication.runningApplications(withBundleIdentifier: "com.apple.WindowManager").first?.processIdentifier else { return false }
        return onScreen().contains { $0[kCGWindowOwnerPID as String] as? pid_t == wm && $0[kCGWindowLayer as String] as? Int == 0 }
    }

    /// macOS sets its tile once more 0.3 s after animating, and some apps put a dropped window back: until nothing has moved
    /// the window for a moment it is returned to its layout, unless it's the window
    /// that can't take the size (`tries`: while macOS is moving it that can't be told, so then there's no limit but time).
    private func hold(_ w: SnapWindow, on screen: NSScreen, until quiet: CFTimeInterval, end: CFTimeInterval, tries: Int) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.03) { [weak self] in
            guard let self, let m = self.memory[w.key], NSEvent.pressedMouseButtons == 0, let f = w.frame else { return }
            var quiet = quiet, tries = tries
            let now = CACurrentMediaTime()
            if !Self.near(f, m.target, 1), tries > 0 {
                let got = self.put(w, m.target, on: screen)
                self.memory[w.key]?.snapped = got
                if Self.near(got, m.target, 1) { quiet = now + 0.5 } else { tries -= 1 }
            }
            if now < min(quiet, end) { self.hold(w, on: screen, until: quiet, end: end, tries: tries) }
        }
    }

    private func tellAboutMacOSTiling() {
        macOSTiled = true
        SnapStatus.shared.objectWillChange.send()
        guard !UserDefaults.standard.bool(forKey: "SnapTilingTold"), AppDelegate.shared != nil else { return }
        UserDefaults.standard.set(true, forKey: "SnapTilingTold")
        Toast.shared.show("macOS tiles windows too", "Two previews show while you drag. Click to open Desktop & Dock settings, and turn off “Drag windows to left or right edge of screen to tile” and the one for the menu bar.", ms: 10000) { SnapSetup.openDesktopSettings() }
    }
}

// MARK: - where the window would land

final class SnapPreview {
    private var panel: NSPanel?
    private var label: NSTextField!
    private var pill: NSView!
    private var showing = false

    func show(_ target: CGRect, name: String) {
        let f = Geo.toNS(target)
        if panel == nil { build() }
        guard let panel else { return }
        label.stringValue = name
        let quiet = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
        if !showing || quiet {
            panel.setFrame(showing || quiet ? f : f.insetBy(dx: f.width * 0.03, dy: f.height * 0.03), display: true)
            if !showing { panel.alphaValue = 0 }
        }
        showing = true
        panel.orderFrontRegardless()
        NSAnimationContext.runAnimationGroup { c in
            c.duration = quiet ? 0 : 0.13
            c.timingFunction = CAMediaTimingFunction(name: .easeOut)
            panel.animator().alphaValue = 1
            panel.animator().setFrame(f, display: true)
        }
    }

    func hide() {
        guard showing, let panel else { return }
        showing = false
        NSAnimationContext.runAnimationGroup({ c in
            c.duration = 0.1
            panel.animator().alphaValue = 0
        }, completionHandler: { [weak self] in if self?.showing == false { panel.orderOut(nil) } })
    }

    private func build() {
        let p = roundedPanel(NSRect(x: 0, y: 0, width: 200, height: 200), level: .floating)
        p.ignoresMouseEvents = true
        p.hasShadow = false
        p.contentView = makeView()
        panel = p
    }

    func makeView() -> NSView {
        let v = NSView()
        v.wantsLayer = true
        v.layer?.backgroundColor = Theme.accent.withAlphaComponent(0.16).cgColor
        v.layer?.borderColor = Theme.accent.withAlphaComponent(0.9).cgColor
        v.layer?.borderWidth = 2
        v.layer?.cornerRadius = 12
        label = NSTextField(labelWithString: "")
        label.font = Theme.font(13, .semibold)
        label.textColor = Theme.text
        pill = NSView()
        pill.wantsLayer = true
        pill.layer?.backgroundColor = Theme.surface.withAlphaComponent(0.92).cgColor
        pill.layer?.cornerRadius = 13
        for x in [pill!, label!] as [NSView] { x.translatesAutoresizingMaskIntoConstraints = false }
        v.addSubview(pill)
        pill.addSubview(label)
        NSLayoutConstraint.activate([
            pill.centerXAnchor.constraint(equalTo: v.centerXAnchor), pill.centerYAnchor.constraint(equalTo: v.centerYAnchor),
            pill.heightAnchor.constraint(equalToConstant: 26),
            label.centerYAnchor.constraint(equalTo: pill.centerYAnchor),
            label.leadingAnchor.constraint(equalTo: pill.leadingAnchor, constant: 12), label.trailingAnchor.constraint(equalTo: pill.trailingAnchor, constant: -12),
        ])
        return v
    }
}

// MARK: - layout icons

enum SnapIcon {
    /// A little display with the layout's part filled; a template image, so menus tint it.
    static func image(_ l: SnapLayout, _ a: SnapAxis, height: CGFloat = 13) -> NSImage {
        if let symbol = symbol(l.kind) {
            return NSImage(systemSymbolName: symbol, accessibilityDescription: l.name)?
                .withSymbolConfiguration(.init(pointSize: height, weight: .regular)) ?? NSImage()
        }
        let size = a == .landscape ? NSSize(width: (height * 1.45).rounded(), height: height) : NSSize(width: (height * 0.8).rounded(), height: (height * 1.2).rounded())
        let img = NSImage(size: size, flipped: true) { r in
            let o = r.insetBy(dx: 0.75, dy: 0.75)
            NSColor.black.setStroke()
            let outline = NSBezierPath(roundedRect: o, xRadius: 2.5, yRadius: 2.5)
            outline.lineWidth = 1.2
            outline.stroke()
            let i = o.insetBy(dx: 2, dy: 2), cw = i.width / CGFloat(a.cols), ch = i.height / CGFloat(a.rows)
            NSColor.black.setFill()
            NSBezierPath(roundedRect: NSRect(x: i.minX + cw * CGFloat(l.area.x), y: i.minY + ch * CGFloat(l.area.y),
                                             width: max(1.5, cw * CGFloat(l.area.w)), height: max(1.5, ch * CGFloat(l.area.h))), xRadius: 1, yRadius: 1).fill()
            return true
        }
        img.isTemplate = true
        img.accessibilityDescription = l.name
        return img
    }

    static func symbol(_ k: SnapLayout.Kind) -> String? {
        switch k {
        case .area: nil
        case .center: "dot.square"
        case .restore: "arrow.uturn.backward"
        case .nextDisplay: "arrow.right.square"
        case .previousDisplay: "arrow.left.square"
        }
    }
}

// MARK: - the green button's menu

/// Resting the pointer on a window's green button shows the layouts as icons; a click arranges that window.
final class GreenButtonMenu {
    private unowned let snapper: WindowSnapper
    private var panel: NSPanel?
    private var keep = CGRect.null          // the button and the panel: the pointer may be here
    private var target: SnapWindow?
    private var last = CGPoint.zero
    private var lastMove: CFTimeInterval = 0
    private var scheduled = false
    private var rested = CGPoint(x: -1, y: -1)

    init(_ s: WindowSnapper) { snapper = s }

    var visible: Bool { panel?.isVisible ?? false }

    /// Where a layout's icon is on screen (for --snap-check).
    func point(of id: String) -> CGPoint? {
        guard visible, let panel, let g = panel.contentView as? SnapIconGrid, let c = g.center(of: id) else { return nil }
        return Geo.toCG(panel.convertPoint(toScreen: g.convert(c, to: nil)))
    }

    func hide() {
        panel?.orderOut(nil)
        target = nil
        keep = .null
    }

    func mouseDown(_ p: CGPoint) { if visible && !(Geo.toCG(panel!.frame).contains(p)) { hide() } }

    func mouseMoved(_ p: CGPoint) {
        last = p
        lastMove = CACurrentMediaTime()
        schedule(0.12)
    }

    private func schedule(_ t: TimeInterval) {
        guard !scheduled else { return }
        scheduled = true
        DispatchQueue.main.asyncAfter(deadline: .now() + t) { [weak self] in
            self?.scheduled = false
            self?.look()
        }
    }

    private func look() {
        if visible {
            if !keep.contains(last) {
                if CACurrentMediaTime() - lastMove > 0.25 { hide() } else { schedule(0.15) }
            }
            return
        }
        guard snapper.state == .ready, Settings.shared.bool("SnapGreenButton") else { return }
        if CACurrentMediaTime() - lastMove < 0.1 { return schedule(0.1) }   // still moving
        guard last != rested else { return }
        rested = last
        // Cheap test first: only the top left corner of the window under the pointer can hold the button.
        guard let w = WindowSnapper.window(at: last), last.x - w.frame.minX < 110, last.y - w.frame.minY < 60,
              w.pid != ProcessInfo.processInfo.processIdentifier,
              !snapper.isExcluded(NSRunningApplication(processIdentifier: w.pid)) else { return }
        let app = AX.app(w.pid)
        var el: AXUIElement?
        guard AXUIElementCopyElementAtPosition(app, Float(last.x), Float(last.y), &el) == .success, let el,
              AXUIElementSetMessagingTimeout(el, 0.5) == .success,
              let sub = AX.value(el, kAXSubroleAttribute) as? String, [kAXFullScreenButtonSubrole, kAXZoomButtonSubrole].contains(sub),
              let button = AX.frame(el), let win = snapper.resolve(w), !win.fullscreen else { return }
        show(for: win, button: button)
    }

    func show(for w: SnapWindow, button: CGRect) {
        guard let screen = w.frame.flatMap({ WindowSnapper.screen(for: $0) }) else { return }
        let axis = WindowSnapper.axis(screen)
        let view = SnapIconGrid(layouts: snapper.store.layouts[axis].filter(\.menu), axis: axis) { [weak self] l in
            guard let self, let t = self.target else { return }
            self.hide()
            do { try self.snapper.run(l, on: t) } catch { Toast.shared.show("Can't arrange the window", error.localizedDescription, ms: 4000) }
        }
        let size = view.fittingSize, u = WindowSnapper.usable(screen)
        // Above the title bar when there's room: macOS shows its own menu below the button.
        var f = CGRect(x: button.minX - 12, y: button.minY - size.height - 6, width: size.width, height: size.height)
        if f.minY < u.minY { f.origin = CGPoint(x: button.maxX + 270, y: button.minY - 4) }
        f = SnapLayouts.inside(f, u)
        if panel == nil {
            let p = roundedPanel(Geo.toNS(f), level: .popUpMenu)
            p.acceptsMouseMovedEvents = true
            excludeFromCapture(p)
            panel = p
        }
        panel?.contentView = view
        panel?.setFrame(Geo.toNS(f), display: true)
        panel?.orderFrontRegardless()
        target = w
        keep = f.union(button).insetBy(dx: -10, dy: -10)
    }
}

/// Layouts as a grid of icon buttons; pointing at one names it.
final class SnapIconGrid: NSView {
    private let layouts: [SnapLayout], axis: SnapAxis, pick: (SnapLayout) -> Void
    private let cols = 7
    private let cell = NSSize(width: 38, height: 32)
    private let pad: CGFloat = 8, caption: CGFloat = 22
    var hover: Int? { didSet { if hover != oldValue { needsDisplay = true } } }

    init(layouts: [SnapLayout], axis: SnapAxis, pick: @escaping (SnapLayout) -> Void) {
        (self.layouts, self.axis, self.pick) = (layouts, axis, pick)
        super.init(frame: .zero)
        frame.size = fittingSize
    }
    required init?(coder: NSCoder) { fatalError() }

    override var isFlipped: Bool { true }
    override var fittingSize: NSSize {
        let rows = max(1, (layouts.count + cols - 1) / cols)
        return NSSize(width: pad * 2 + cell.width * CGFloat(min(cols, max(5, layouts.count))), height: pad * 2 + cell.height * CGFloat(rows) + caption)
    }
    private func rect(_ i: Int) -> NSRect { NSRect(x: pad + CGFloat(i % cols) * cell.width, y: pad + CGFloat(i / cols) * cell.height, width: cell.width, height: cell.height) }

    func center(of id: String) -> NSPoint? { layouts.firstIndex { $0.id == id }.map { NSPoint(x: rect($0).midX, y: rect($0).midY) } }

    override func draw(_ dirtyRect: NSRect) {
        let box = NSBezierPath(roundedRect: bounds.insetBy(dx: 0.5, dy: 0.5), xRadius: 12, yRadius: 12)
        Theme.surface.setFill()
        box.fill()
        Theme.border.setStroke()
        box.stroke()
        for (i, l) in layouts.enumerated() {
            let r = rect(i), on = hover == i
            if on {
                Theme.accent.setFill()
                NSBezierPath(roundedRect: r.insetBy(dx: 2, dy: 2), xRadius: 7, yRadius: 7).fill()
            }
            let img = SnapIcon.image(l, axis, height: 15), tint = on ? Theme.onAccent : Theme.textDim
            let at = NSRect(x: (r.midX - img.size.width / 2).rounded(), y: (r.midY - img.size.height / 2).rounded(), width: img.size.width, height: img.size.height)
            NSImage(size: img.size, flipped: false) { b in
                img.draw(in: b)
                tint.set()
                b.fill(using: .sourceAtop)
                return true
            }.draw(in: at, from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
        }
        let l = hover.map { layouts[$0] }
        let text = l.map { $0.name + ($0.hotkey.isEmpty ? "" : "   " + Hotkey.display($0.hotkey)) } ?? "Arrange this window"
        let a = NSAttributedString(string: text, attributes: [.font: Theme.font(11, .medium), .foregroundColor: l == nil ? Theme.muted : Theme.text])
        a.draw(at: NSPoint(x: pad + 6, y: bounds.height - caption))
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(NSTrackingArea(rect: bounds, options: [.mouseMoved, .mouseEnteredAndExited, .activeAlways], owner: self))
    }
    private func index(_ e: NSEvent) -> Int? {
        let p = convert(e.locationInWindow, from: nil)
        return layouts.indices.first { rect($0).contains(p) }
    }
    override func mouseMoved(with e: NSEvent) { hover = index(e) }
    override func mouseExited(with e: NSEvent) { hover = nil }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func mouseUp(with e: NSEvent) { if let i = index(e) { pick(layouts[i]) } }
}
