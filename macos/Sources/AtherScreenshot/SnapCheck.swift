import AppKit

// Window snapping checked for real: `--snap-check <outDir>` runs the snapping engine against windows of a second process
// with posted mouse and key events, compares where they land, and writes results.txt and pictures. Everything happens
// over a plain backdrop, so nothing of the desktop is in the pictures. It takes the mouse for about a minute, needs
// Accessibility, and changes no settings: run it with `open -n "build/Ather Screenshot.app" --args --snap-check <dir>`.
enum SnapCheck {
    // MARK: the second process: a backdrop and two windows (one can't get narrower than 900 points, one has a fixed size)

    static func runTarget() -> Never {
        let app = NSApplication.shared
        app.setActivationPolicy(.regular)
        app.finishLaunching()
        let menu = NSMenu()
        menu.addItem(NSMenuItem())
        app.mainMenu = menu
        var keep: [NSWindow] = []
        for s in NSScreen.screens {
            let b = NSWindow(contentRect: s.frame, styleMask: .borderless, backing: .buffered, defer: false)
            b.backgroundColor = NSColor(srgbRed: 0.16, green: 0.2, blue: 0.27, alpha: 1)
            b.ignoresMouseEvents = true
            b.collectionBehavior = [.stationary, .canJoinAllSpaces]
            b.orderFrontRegardless()
            keep.append(b)
        }
        func window(_ title: String, _ f: CGRect, _ color: NSColor, _ style: NSWindow.StyleMask = [.titled, .closable, .miniaturizable, .resizable]) -> NSWindow {
            let w = NSWindow(contentRect: f, styleMask: style, backing: .buffered, defer: false)
            w.title = title
            w.isReleasedWhenClosed = false
            w.animationBehavior = .none
            let v = NSView()
            v.wantsLayer = true
            v.layer?.backgroundColor = color.cgColor
            let l = NSTextField(labelWithString: title)
            l.font = .systemFont(ofSize: 30, weight: .bold)
            l.textColor = .white
            l.translatesAutoresizingMaskIntoConstraints = false
            v.addSubview(l)
            l.centerXAnchor.constraint(equalTo: v.centerXAnchor).isActive = true
            l.centerYAnchor.constraint(equalTo: v.centerYAnchor).isActive = true
            w.contentView = v
            w.orderFrontRegardless()
            keep.append(w)
            return w
        }
        let u = NSScreen.screens[0].visibleFrame
        let wide = window("Wide", CGRect(x: u.minX + 120, y: u.minY + 60, width: 900, height: 400), .systemPurple)
        wide.contentMinSize = NSSize(width: 900, height: 300)
        _ = window("Fixed", CGRect(x: u.minX + 200, y: u.minY + 120, width: 320, height: 240), .systemOrange, [.titled, .closable])
        _ = window("Report", CGRect(x: u.minX + 420, y: u.minY + 260, width: 560, height: 380), .systemBlue)
        app.activate(ignoringOtherApps: true)
        app.run()
        exit(0)
    }

    // MARK: the check

    private static var out = URL(fileURLWithPath: "/tmp")
    private static var lines: [String] = []
    private static var failed = 0, passed = 0

    private static func note(_ s: String) {
        lines.append(s)
        try? (lines.joined(separator: "\n") + "\n").write(to: out.appendingPathComponent("results.txt"), atomically: true, encoding: .utf8)
    }
    private static func check(_ what: String, _ got: CGRect?, _ want: CGRect, within d: CGFloat = 1) {
        let ok = got.map { WindowSnapper.near($0, want, d) } ?? false
        if ok { passed += 1 } else { failed += 1 }
        func t(_ r: CGRect) -> String { "\(Int(r.minX)),\(Int(r.minY)) \(Int(r.width))×\(Int(r.height))" }
        note("\(ok ? "ok  " : "FAIL") \(what): \(got.map(t) ?? "no window")" + (ok ? "" : ", expected \(t(want))"))
    }
    private static func check(_ what: String, _ ok: Bool) {
        if ok { passed += 1 } else { failed += 1 }
        note("\(ok ? "ok  " : "FAIL") \(what)")
    }

    static func run(_ dir: String) -> Never {
        out = URL(fileURLWithPath: dir, isDirectory: true)
        try? FileManager.default.createDirectory(at: out, withIntermediateDirectories: true)
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        app.finishLaunching()
        note("Accessibility: \(AXIsProcessTrusted())")
        guard AXIsProcessTrusted() else { note("FAIL needs Accessibility"); exit(2) }
        let p = Process()
        p.executableURL = Bundle.main.executableURL
        p.arguments = ["--snap-target"]
        // Not while someone is using the Mac: the mouse and keyboard must have been still for a while.
        func idle() -> Double { CGEventSource.secondsSinceLastEventType(.hidSystemState, eventType: CGEventType(rawValue: ~0)!) }
        for _ in 0..<600 where idle() < 30 { Thread.sleep(forTimeInterval: 1) }
        guard idle() >= 30 else { note("FAIL the Mac is in use: try again later"); exit(2) }
        let mouse = Geo.mouse
        Task { @MainActor in
            do {
                try p.run()
                try await sleep(1.5)
                try await steps(p.processIdentifier)
            } catch { check("stopped: \(error.localizedDescription)", false) }
            WindowSnapper.shared.stop()
            p.terminate()
            CGWarpMouseCursorPosition(mouse)
            note("\(passed) passed, \(failed) failed")
            exit(failed == 0 ? 0 : 1)
        }
        app.run()
        exit(1)
    }

    private static func sleep(_ s: Double) async throws { try await Task.sleep(nanoseconds: UInt64(s * 1e9)) }

    /// Pictures come from whoever runs the check, so this doesn't ask macOS for the screen itself: with SNAP_CHECK_PICTURES=1
    /// a file "<name>.want" says which rectangle to take, and the check waits until it is gone.
    @MainActor
    private static func picture(_ name: String) async throws {
        guard ProcessInfo.processInfo.environment["SNAP_CHECK_PICTURES"] == "1", let s = NSScreen.screens.first else { return }
        NSApp.windows.filter { $0.isVisible && $0.sharingType == .none }.forEach { $0.sharingType = .readOnly }
        let r = WindowSnapper.usable(s), want = out.appendingPathComponent(name + ".want")
        try "\(Int(r.minX)),\(Int(r.minY)),\(Int(r.width)),\(Int(r.height))".write(to: want, atomically: true, encoding: .utf8)
        for _ in 0..<40 where FileManager.default.fileExists(atPath: want.path) { try await sleep(0.1) }
    }

    /// The mouse only goes down on our own test window: someone at the Mac, an alert or an app coming forward stops the check
    /// before it can click or drag anything else.
    @MainActor
    private static func press(_ p: CGPoint, pid: pid_t) async throws {
        func ours() -> Bool {
            let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
            if list.contains(where: { ["UserNotificationCenter", "SecurityAgent", "loginwindow"].contains($0[kCGWindowOwnerName as String] as? String) }) { return false }
            return WindowSnapper.window(at: p)?.pid == pid
        }
        if !ours() {
            NSRunningApplication(processIdentifier: pid)?.activate()
            try await sleep(0.4)
        }
        guard ours() else { throw WindowSnapper.Failure(text: "another window or an alert is in the way at \(Int(p.x)),\(Int(p.y))") }
        post(.leftMouseDown, p)
    }

    /// The modifiers are always set: an event without them has those of the last shortcut posted, and macOS tiles windows
    /// dragged with ⌥ itself.
    private static var held: CGEventFlags = []
    private static func post(_ t: CGEventType, _ p: CGPoint) {
        let e = CGEvent(mouseEventSource: nil, mouseType: t, mouseCursorPosition: p, mouseButton: .left)
        e?.flags = held
        e?.post(tap: .cghidEventTap)
    }
    @MainActor
    private static func glide(_ t: CGEventType, from a: CGPoint, to b: CGPoint, steps: Int = 30) async throws {
        for i in 1...steps {
            let k = CGFloat(i) / CGFloat(steps)
            post(t, CGPoint(x: a.x + (b.x - a.x) * k, y: a.y + (b.y - a.y) * k))
            try await sleep(0.012)
        }
    }
    private static func key(_ text: String) {
        guard let hk = Hotkey.parse(text) else { return }
        var f: CGEventFlags = []
        if hk.mods.contains(.control) { f.insert(.maskControl) }
        if hk.mods.contains(.option) { f.insert(.maskAlternate) }
        if hk.mods.contains(.shift) { f.insert(.maskShift) }
        if hk.mods.contains(.command) { f.insert(.maskCommand) }
        if ["Left", "Right", "Up", "Down"].contains(hk.keyName ?? "") { f.formUnion([.maskSecondaryFn, .maskNumericPad]) }   // as a real arrow key
        for down in [true, false] {
            let e = CGEvent(keyboardEventSource: nil, virtualKey: CGKeyCode(hk.keyCode), keyDown: down)
            e?.flags = f
            e?.post(tap: .cghidEventTap)
        }
    }

    @MainActor
    private static func steps(_ pid: pid_t) async throws {
        let snap = WindowSnapper.shared, s = Settings.shared
        snap.start()
        snap.registerHotkeys()
        note("State: \(snap.state); shortcuts not active: \(snap.problems.values.sorted())")
        guard snap.state == .ready else { return check("ready to snap", false) }
        func named(_ t: String) throws -> SnapWindow {
            guard let e = AX.windows(pid).first(where: { AX.value($0, kAXTitleAttribute) as? String == t }) else { throw WindowSnapper.Failure(text: "no window \(t)") }
            return .other(e, pid: pid)
        }
        let w = try named("Report"), screen = NSScreen.screens[0], axis = WindowSnapper.axis(screen), u = WindowSnapper.usable(screen), d = Geo.toCG(screen.frame)
        let gap = CGFloat(s.int("SnapGap")), layouts = snap.store.layouts[axis]
        func want(_ id: String) -> CGRect { SnapLayouts.frame(layouts.first { $0.id == id }!.area, axis, in: u, gap: gap) }
        guard let home = w.frame else { return check("the test window can be read", false) }
        note("Display \(Int(d.width))×\(Int(d.height)), usable \(u), \(axis), gap \(Int(gap)), \(NSScreen.screens.count) display(s)")

        note("\n— every layout")
        for l in layouts where l.kind == .area {
            try snap.run(l, on: w)
            try await sleep(0.2)
            check(l.name, w.frame, want(l.id))
        }
        try snap.run(snap.layout("center", on: axis), on: w)
        check("Center keeps the size", w.frame, SnapLayouts.centered(want(layouts.last { $0.kind == .area }!.id), in: u))
        try snap.run(snap.layout("restore", on: axis), on: w)
        try await sleep(0.2)
        check("Restore, after all of that", w.frame, home)

        note("\n— shortcuts, pressed")
        NSRunningApplication(processIdentifier: pid)?.activate()
        if case .other(let e, _) = w { AXUIElementPerformAction(e, kAXRaiseAction as CFString); AXUIElementSetAttributeValue(e, kAXMainAttribute as CFString, kCFBooleanTrue) }
        try await sleep(0.5)
        for id in ["left", "right", "up", "down", "topRight", "centerThird", "rightTwoThirds", "maximize"] where layouts.contains(where: { $0.id == id }) {
            let l = layouts.first { $0.id == id }!
            key(l.hotkey)
            try await sleep(0.45)
            check("\(Hotkey.display(l.hotkey)) \(l.name)", w.frame, want(id))
        }
        key("Ctrl+Alt+Delete")
        try await sleep(0.45)
        check("⌃⌥⌫ Restore", w.frame, home)

        note("\n— drags")
        func title(_ f: CGRect) -> CGPoint { CGPoint(x: f.midX, y: f.minY + 10) }
        func drag(_ id: String, through: [CGPoint] = [], to p: CGPoint, shot: String? = nil) async throws {
            guard let f = w.frame else { return }
            let a = title(f)
            post(.mouseMoved, a)
            try await sleep(0.1)
            try await press(a, pid: pid)
            try await sleep(0.1)
            var at = a
            for q in through + [p] { try await glide(.leftMouseDragged, from: at, to: q); at = q }
            try await sleep(0.3)
            if let shot {
                try await picture(shot)
            }
            post(.leftMouseUp, p)
            try await sleep(1.2)
            check("drag to \(Int(p.x)),\(Int(p.y)) → \(id)", w.frame, want(id))
        }
        note("     macOS's own tiling: \(SnapSetup.macOSTiles ? "on" : "off") in its settings")
        let edge = d.maxY - 2
        try await drag("left", to: CGPoint(x: d.minX + 1, y: d.midY), shot: "1-drag-left-half")
        try await drag("right", to: CGPoint(x: d.maxX - 2, y: d.midY))
        try await drag("topRight", to: CGPoint(x: d.maxX - 2, y: d.minY + 6), shot: "2-drag-corner-quarter")
        try await drag("bottomLeft", to: CGPoint(x: d.minX + 1, y: edge))
        try await drag("maximize", to: CGPoint(x: d.midX, y: d.minY + 1), shot: "3-drag-top-maximize")
        try await drag("up", to: CGPoint(x: d.minX + 1, y: d.minY + d.height * 0.16))
        try await drag("leftThird", to: CGPoint(x: d.minX + d.width * 0.15, y: edge), shot: "4-drag-bottom-third")
        try await drag("leftTwoThirds", through: [CGPoint(x: d.minX + d.width * 0.15, y: edge)], to: CGPoint(x: d.minX + d.width * 0.33, y: edge), shot: "5-slide-to-two-thirds")
        try await drag("centerThird", to: CGPoint(x: d.midX, y: edge))
        let above = CGPoint(x: d.midX, y: d.minY + d.height * 10.5 / 12)
        try await drag("centerTwoThirds", through: [CGPoint(x: d.midX, y: edge)], to: above)

        check("macOS's own tiling stayed out of it", snap.macOSTiled == SnapSetup.macOSTiles)

        // Away from the edge: the old size comes back while it moves, and nothing snaps.
        if let f = w.frame {
            let a = title(f), b = CGPoint(x: d.midX + 60, y: d.midY - 120)
            try await press(a, pid: pid)
            try await sleep(0.1)
            try await glide(.leftMouseDragged, from: a, to: b)
            post(.leftMouseUp, b)
            try await sleep(0.8)
            let g = w.frame ?? .zero
            check("dragged away: its old size is back (\(Int(g.width))×\(Int(g.height)))", abs(g.width - home.width) <= 1 && abs(g.height - home.height) <= 1)
            check("dragged away: still under the pointer", g.contains(b) && b.y - g.minY < 40)
            try await picture("6-dragged-away-old-size")
            // Dropped short of the edge: it stays where it is put.
            let near = CGPoint(x: b.x, y: b.y + 60)
            try await press(b, pid: pid)
            try await glide(.leftMouseDragged, from: b, to: near)
            post(.leftMouseUp, near)
            try await sleep(0.4)
            check("dropped in the middle: not snapped", w.frame, g.offsetBy(dx: 0, dy: 60), within: 12)
        }

        // Straight to where Center Two Thirds is, without touching the edge.
        if let f = w.frame {
            let a = title(f)
            try await press(a, pid: pid)
            try await glide(.leftMouseDragged, from: a, to: above)
            post(.leftMouseUp, above)
            try await sleep(0.8)
            check("dropped above the bottom edge: not snapped", w.frame.map { $0.size == f.size } ?? false)
            try snap.run(snap.layout("right", on: axis), on: w)
        }

        // A snapped window resized by its left edge, slowly: it's no drag, so neither its old size nor a layout gets in.
        if let f = w.frame {
            let a = CGPoint(x: f.minX + 1, y: f.midY), b = CGPoint(x: d.minX + 2, y: f.midY)
            post(.mouseMoved, a)
            try await sleep(0.3)
            try await press(a, pid: pid)
            try await glide(.leftMouseDragged, from: a, to: CGPoint(x: a.x - 12, y: a.y), steps: 12)
            try await glide(.leftMouseDragged, from: CGPoint(x: a.x - 12, y: a.y), to: b)
            post(.leftMouseUp, b)
            try await sleep(0.8)
            check("resized by its edge to the display's edge: not snapped", w.frame, CGRect(x: u.minX, y: f.minY, width: f.maxX - u.minX, height: f.height), within: 4)
            try snap.run(snap.layout("center", on: axis), on: w)
            _ = try snap.run(frame: home, on: w)
        }

        // One of Ather Screenshot's own windows, and one of them that has a fixed size.
        do {
            let style: NSWindow.StyleMask = [.titled, .closable, .resizable]
            let o = NSWindow(contentRect: Geo.toNS(CGRect(x: u.midX - 200, y: u.midY - 150, width: 420, height: 300)), styleMask: style, backing: .buffered, defer: false)
            o.isReleasedWhenClosed = false
            o.title = "Ours"
            o.level = .normal
            NSApp.activate(ignoringOtherApps: true)
            o.makeKeyAndOrderFront(nil)
            try await sleep(0.5)
            let me = ProcessInfo.processInfo.processIdentifier, a = title(Geo.toCG(o.frame)), b = CGPoint(x: d.minX + d.width * 0.15, y: edge)
            try await press(a, pid: me)
            try await glide(.leftMouseDragged, from: a, to: b)
            try await sleep(0.3)
            post(.leftMouseUp, b)
            try await sleep(1.2)
            check("a window of Ather Screenshot's own, dragged → leftThird", Geo.toCG(o.frame), want("leftThird"))
            o.styleMask.remove(.resizable)
            let size = o.frame.size
            try snap.run(snap.layout("bottomRight", on: axis), on: .ours(o))
            check("one with a fixed size keeps it", o.frame.size == size)
            o.close()
            NSRunningApplication(processIdentifier: pid)?.activate()
            try await sleep(0.5)
        }

        // macOS tiles a window dragged with ⌥ (and, unless turned off, any window dragged to an edge). That shows how the
        // two get along without changing a setting.
        note("\n— ⌥ held")
        let before = w.frame ?? .zero
        held = .maskAlternate
        do {
            let a = title(before), b = CGPoint(x: d.minX + d.width * 0.15, y: edge)
            try await press(a, pid: pid)
            try await glide(.leftMouseDragged, from: a, to: b)
            try await sleep(0.3)
            post(.leftMouseUp, b)
            try await sleep(1.2)
            check("the window is left to macOS", !WindowSnapper.near(w.frame ?? .zero, want("leftThird"), 3))
        }
        note("\n— both tiling: the layout wins")
        snap.optionSkips = false
        for _ in 1...2 {
            try await drag("up", to: CGPoint(x: d.minX + 1, y: d.minY + d.height * 0.16))
            try await drag("leftThird", to: CGPoint(x: d.minX + d.width * 0.15, y: edge))
            try await drag("leftTwoThirds", through: [CGPoint(x: d.minX + d.width * 0.15, y: edge)], to: CGPoint(x: d.minX + d.width * 0.33, y: edge))
            try await drag("centerThird", to: CGPoint(x: d.midX, y: edge))
            try await drag("topRight", to: CGPoint(x: d.maxX - 2, y: d.minY + 6))
        }
        check("macOS was tiling as well", snap.macOSTiled)
        snap.optionSkips = true
        held = []

        note("\n— windows that can't take any size")
        let wide = try named("Wide"), fixed = try named("Fixed")
        try snap.run(snap.layout("rightThird", on: axis), on: wide)
        try await sleep(0.3)
        if let f = wide.frame { check("at least 900 wide, right third: against the right edge, on screen (\(Int(f.minX))–\(Int(f.maxX)))", abs(f.maxX - (u.maxX - gap)) <= 1 && f.width >= 900) }
        let size = fixed.frame?.size
        try snap.run(snap.layout("bottomRight", on: axis), on: fixed)
        try await sleep(0.3)
        if let f = fixed.frame { check("fixed size, bottom right: in the corner, size kept", f.size == size && abs(f.maxX - (u.maxX - gap)) <= 1 && abs(f.maxY - (u.maxY - gap)) <= 1) }

        note("\n— two windows side by side")
        try snap.run(snap.layout("leftTwoThirds", on: axis), on: w)
        try snap.run(snap.layout("topLeft", on: axis), on: fixed)
        try snap.run(snap.layout("right", on: axis), on: wide)
        if case .other(let e, _) = w { AXUIElementPerformAction(e, kAXRaiseAction as CFString) }
        try await sleep(0.3)
        try await picture("7-arranged")

        note("\n— agents, and the menu, palette and command line")
        _ = try Agent.arrangeWindow(["window_title": "Report", "layout": "Top Right"])
        try await sleep(0.3)
        check("arrange_window: a layout by name", w.frame, want("topRight"))
        _ = try Agent.arrangeWindow(["window_title": "Report", "x": 200, "y": 100, "width": 800, "height": 600])
        try await sleep(0.3)
        check("arrange_window: an exact size", w.frame, CGRect(x: 200, y: 100, width: 800, height: 600))
        snap.runByUser("center third", pid: pid)
        try await sleep(0.3)
        check("by name, for the app that was in front", w.frame, want("centerThird"))

        note("\n— the green button")
        try snap.run(snap.layout("center", on: axis), on: w)
        _ = try snap.run(frame: CGRect(x: u.midX - 320, y: u.midY - 120, width: 640, height: 420), on: w)
        try await sleep(0.3)
        if case .other(let e, _) = w, let b = AX.element(e, kAXFullScreenButtonAttribute) ?? AX.element(e, kAXZoomButtonAttribute), let f = AX.frame(b) {
            try await glide(.mouseMoved, from: CGPoint(x: f.midX + 120, y: f.midY + 90), to: CGPoint(x: f.midX, y: f.midY))
            try await sleep(0.7)
            check("resting on it shows the layouts", snap.greenMenu.visible)
            try await picture("8-green-button")
            try await sleep(1.2)
            try await picture("9-green-button-later")
            if let cell = snap.greenMenu.point(of: "left") {
                try await glide(.mouseMoved, from: CGPoint(x: f.midX, y: f.midY), to: cell)
                try await sleep(0.3)
                check("still open while the pointer goes to it", snap.greenMenu.visible)
                try await picture("10-green-button-pointing")
                post(.leftMouseDown, cell)
                post(.leftMouseUp, cell)
                try await sleep(0.5)
                check("a click runs the layout", w.frame, want("left"))
                check("and closes it", !snap.greenMenu.visible)
            } else { check("the menu has Left", false) }
        } else { check("the window has a green button", false) }
    }
}
