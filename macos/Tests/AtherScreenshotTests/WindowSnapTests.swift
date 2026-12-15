import AppKit
import XCTest
@testable import AtherScreenshot

// Window layouts without windows: geometry, trigger areas, shortcuts, the Magnet import, the saved file and what agents get.
// Moving real windows is checked by `--snap-check` (SnapCheck.swift).
final class WindowSnapTests: XCTestCase {
    private let wide = CGRect(x: 0, y: 28, width: 1496, height: 892), tall = CGRect(x: 1496, y: -300, width: 1080, height: 1895)
    private let display = CGRect(x: 0, y: 0, width: 1496, height: 967)
    private let all = SnapLayouts.defaults

    private func frame(_ id: String, _ a: SnapAxis = .landscape, gap: CGFloat = 0) -> CGRect {
        SnapLayouts.frame(all[a].first { $0.id == id }!.area, a, in: a == .landscape ? wide : tall, gap: gap)
    }
    private func folder() throws -> URL {
        let d = FileManager.default.temporaryDirectory.appendingPathComponent("ather-snap-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        addTeardownBlock { try? FileManager.default.removeItem(at: d) }
        return d
    }

    // MARK: where windows go

    /// Layouts that belong together cover the display exactly: no overlap, no line of desktop between them, on odd sizes too.
    func testNeighboursMeetExactly() {
        let sets: [[String]] = [["left", "right"], ["up", "down"], ["topLeft", "topRight", "bottomLeft", "bottomRight"]]
        let thirds: [SnapAxis: [[String]]] = [.landscape: [["leftThird", "centerThird", "rightThird"], ["leftThird", "rightTwoThirds"], ["leftTwoThirds", "rightThird"]],
                                              .portrait: [["topThird", "centerThird", "bottomThird"], ["topThird", "bottomTwoThirds"], ["topTwoThirds", "bottomThird"]]]
        for a in SnapAxis.allCases {
            for base in [a == .landscape ? wide : tall, a == .landscape ? CGRect(x: 3, y: 25, width: 1367, height: 701) : CGRect(x: -1081, y: 11, width: 1081, height: 1907)] {
                for set in sets + thirds[a]! {
                    let f = set.map { id in SnapLayouts.frame(all[a].first { $0.id == id }!.area, a, in: base) }
                    XCTAssertEqual(f.reduce(.null) { $0.union($1) }, base, "\(set)")
                    XCTAssertEqual(f.map { $0.width * $0.height }.reduce(0, +), base.width * base.height, "\(set)")
                }
                XCTAssertEqual(SnapLayouts.frame(a.full, a, in: base), base)
            }
        }
    }

    func testGapIsTheSameEverywhere() {
        let l = frame("left", gap: 10), r = frame("right", gap: 10), tl = frame("topLeft", gap: 10), bl = frame("bottomLeft", gap: 10)
        XCTAssertEqual(l.minX - wide.minX, 10, accuracy: 1)
        XCTAssertEqual(l.minY - wide.minY, 10, accuracy: 1)
        XCTAssertEqual(wide.maxY - l.maxY, 10, accuracy: 1)
        XCTAssertEqual(r.minX - l.maxX, 10, accuracy: 1)
        XCTAssertEqual(wide.maxX - r.maxX, 10, accuracy: 1)
        XCTAssertEqual(bl.minY - tl.maxY, 10, accuracy: 1)
        // A gap larger than a cell can't turn a layout inside out.
        let f = SnapLayouts.frame(GridRect(0, 0, 1, 1), .landscape, in: wide, gap: 500)
        XCTAssertTrue(f.width > 0 && f.height > 0 && wide.contains(f))
    }

    func testCenterMoveAndInside() {
        let f = CGRect(x: 10, y: 40, width: 600, height: 400)
        XCTAssertEqual(SnapLayouts.centered(f, in: wide), CGRect(x: 448, y: 274, width: 600, height: 400))
        XCTAssertEqual(SnapLayouts.centered(CGRect(x: 0, y: 0, width: 3000, height: 400), in: wide).width, wide.width)
        let m = SnapLayouts.moved(SnapLayouts.centered(f, in: wide), from: wide, to: tall)
        XCTAssertEqual(m.midX, tall.midX, accuracy: 1)
        XCTAssertEqual(m.midY, tall.midY, accuracy: 1)
        XCTAssertEqual(m.size, f.size)
        XCTAssertTrue(tall.contains(SnapLayouts.moved(wide, from: wide, to: tall)), "shrinks to the smaller display")
        XCTAssertEqual(SnapLayouts.inside(CGRect(x: 1400, y: 900, width: 300, height: 200), wide).origin, CGPoint(x: 1196, y: 720))
        XCTAssertEqual(SnapLayouts.inside(CGRect(x: 50, y: 50, width: 3000, height: 2000), wide).origin, wide.origin)
    }

    /// Windows that can't take the size keep to the layout's side of the display, and stay on it.
    func testWindowsWithTheirOwnSize() {
        let right = frame("rightThird"), center = frame("centerThird")
        func fit(_ w: CGFloat, _ h: CGFloat, _ t: CGRect, _ resizable: Bool = true) -> CGRect {
            WindowSnapper.fit(CGRect(x: t.minX, y: t.minY, width: w, height: h), target: t, usable: wide, resizable: resizable, tolerance: 2)
        }
        XCTAssertEqual(fit(900, 892, right).maxX, wide.maxX)
        XCTAssertEqual(fit(900, 892, center).midX, center.midX, accuracy: 1)
        XCTAssertEqual(fit(900, 892, frame("leftThird")).minX, wide.minX)
        XCTAssertEqual(fit(right.width - 6, right.height - 9, right).origin, right.origin, "a terminal's whole rows stay at the top left")
        let br = frame("bottomRight"), small = fit(320, 240, br, false)
        XCTAssertEqual(CGPoint(x: small.maxX, y: small.maxY), CGPoint(x: wide.maxX, y: wide.maxY))
        XCTAssertEqual(fit(2000, 892, center).minX, wide.minX, "wider than the display: its left side shows")
    }

    /// Dragged out of a layout, a window gets its size back with the same part of its title bar under the pointer.
    func testOldSizeUnderThePointer() {
        let snapped = CGRect(x: 748, y: 28, width: 748, height: 892), grab = CGPoint(x: 748 + 561, y: 40), now = CGPoint(x: 900, y: 300)
        let f = WindowSnapper.unsnapped(snapped, to: CGSize(width: 400, height: 300), grabbed: grab, pointer: now)
        XCTAssertEqual(f, CGRect(x: 600, y: 288, width: 400, height: 300))
        XCTAssertTrue(f.contains(now))
    }

    func testWindowForAnEntryOnTheWindowList() {
        let f = CGRect(x: 100, y: 100, width: 500, height: 400)
        XCTAssertEqual(WindowSnapper.closest(to: f, in: [f.offsetBy(dx: 200, dy: 0), f.offsetBy(dx: 12, dy: 5), CGRect(x: 100, y: 100, width: 700, height: 400)]), 1)
        XCTAssertNil(WindowSnapper.closest(to: f, in: [CGRect(x: 100, y: 100, width: 520, height: 400), f.offsetBy(dx: 600, dy: 0)]))
        XCTAssertNil(WindowSnapper.closest(to: f, in: []))
    }

    func testResizeStartsAtTheBorder() {
        let f = CGRect(x: 100, y: 100, width: 500, height: 400)
        for p in [CGPoint(x: 99, y: 300), CGPoint(x: 598, y: 498), CGPoint(x: 300, y: 102)] { XCTAssertTrue(WindowSnapper.onBorder(p, f)) }
        for p in [CGPoint(x: 300, y: 112), CGPoint(x: 50, y: 300)] { XCTAssertFalse(WindowSnapper.onBorder(p, f)) }
    }

    // MARK: trigger areas

    private func hit(_ x: CGFloat, _ y: CGFloat, _ a: SnapAxis = .landscape) -> String? {
        let d = a == .landscape ? display : CGRect(x: 1496, y: -325, width: 1080, height: 1920)
        return all.hit(CGPoint(x: d.minX + x * d.width, y: d.minY + y * d.height), on: a, display: d, depth: 14)?.id
    }

    func testTriggerAreas() {
        XCTAssertEqual(hit(0, 0.5), "left")
        XCTAssertEqual(hit(1, 0.5), "right")
        XCTAssertEqual(hit(0.5, 0), "maximize")
        XCTAssertEqual(hit(0, 0.16), "up")
        XCTAssertEqual(hit(1, 0.16), "up")
        XCTAssertEqual(hit(0, 0.83), "down")
        XCTAssertEqual([hit(0, 0), hit(1, 0), hit(0, 1), hit(1, 1)], ["topLeft", "topRight", "bottomLeft", "bottomRight"])
        XCTAssertEqual([hit(0.15, 1), hit(0.5, 0.999), hit(0.85, 1)], ["leftThird", "centerThird", "rightThird"])
        XCTAssertEqual([hit(0.33, 1), hit(0.67, 1)], ["leftTwoThirds", "rightTwoThirds"])
        XCTAssertNil(hit(0.5, 0.5))
        XCTAssertNil(hit(0.02, 0.5), "30 points from the edge is not at the edge")
        XCTAssertEqual([hit(0, 0.35, .portrait), hit(0, 0.5, .portrait), hit(1, 0.75, .portrait)], ["topTwoThirds", "centerThird", "bottomThird"].map { $0 == "topTwoThirds" ? hit(0, 0.35, .portrait) : $0 })
        XCTAssertEqual([hit(0.25, 1, .portrait), hit(0.75, 1, .portrait), hit(0.5, 0, .portrait)], ["left", "right", "maximize"])
    }

    func testTheSmallestTriggerAreaWinsAndOffMeansOff() {
        var l = all
        l.landscape = [SnapLayout(id: "big", name: "Big", zones: [GridRect(6, 3, 12, 6)]), SnapLayout(id: "small", name: "Small", zones: [GridRect(11, 5, 2, 2)])]
        let mid = CGPoint(x: display.midX, y: display.midY)
        XCTAssertEqual(l.hit(mid, on: .landscape, display: display, depth: 14)?.id, "small")
        l.landscape[1].drag = false
        XCTAssertEqual(l.hit(mid, on: .landscape, display: display, depth: 14)?.id, "big", "an area in the middle counts as a whole")
    }

    // MARK: shortcuts

    private func command(for hotkey: String) -> Cmd? { kCmds.first { !$0.hotkey.isEmpty && Hotkey.parse($0.hotkey) == Hotkey.parse(hotkey) }?.cmd }

    func testDefaultShortcutsAreValidUniqueAndFree() {
        for set in [all, .magnetDefaults] {
            for a in SnapAxis.allCases {
                let keys = set[a].map(\.hotkey)
                XCTAssertEqual(keys.count, 19)
                XCTAssertEqual(Set(keys).count, keys.count)
                for k in keys { XCTAssertNotNil(Hotkey.parse(k), k) }
            }
        }
        for k in all.hotkeys { XCTAssertNil(command(for: k), "\(k) already runs a command") }
        // With Magnet's shortcuts, the captures that use them are exactly the ones that move.
        let taken = Set(SnapLayouts.magnetDefaults.hotkeys.compactMap { command(for: $0) })
        XCTAssertEqual(taken, Set(SnapSetup.moved.map(\.cmd)))
        for m in SnapSetup.moved {
            XCTAssertEqual(cmdDef(m.cmd).hotkey, m.from)
            XCTAssertNil(command(for: m.to))
            XCTAssertFalse(SnapLayouts.magnetDefaults.hotkeys.contains { Hotkey.parse($0) == Hotkey.parse(m.to) })
        }
    }

    func testMagnetShortcutsAndBack() throws {
        let store = SnapStore(folder: try folder()), s = Settings.shared
        let keep = SnapSetup.moved.map { ($0.cmd, s.hotkey($0.cmd)) }
        defer { for (c, k) in keep { s.set("Hotkey." + c.rawValue, k) } }
        for m in SnapSetup.moved { s.set("Hotkey." + m.cmd.rawValue, m.from) }
        s.set("Hotkey." + Cmd.ocr.rawValue, "Ctrl+Alt+Cmd+9")   // one the person chose stays
        store.update { $0.landscape.append(SnapLayout(id: "mine", name: "Mine", hotkey: "Ctrl+Alt+Cmd+8")) }

        store.update { $0.landscape.append(SnapLayout(id: "own", name: "Own", hotkey: "Ctrl+Alt+J")); $0.landscape[0].hotkey = "Ctrl+Alt+Cmd+7" }
        SnapSetup.setMagnetKeys(true, store: store)
        XCTAssertEqual(store.layouts.layout(hotkey: "Ctrl+Alt+J", on: .landscape)?.id, "own", "a layout's own shortcut isn't taken")
        XCTAssertEqual(store.layouts.find("bottomLeft", on: .landscape)?.hotkey, "")
        XCTAssertEqual(store.layouts.layout(hotkey: "Ctrl+Alt+J", on: .portrait)?.id, "bottomLeft")
        XCTAssertEqual(store.layouts.find("left", on: .landscape)?.hotkey, "Ctrl+Alt+Cmd+7", "a changed one stays")
        XCTAssertTrue(SnapSetup.usesMagnetKeys(store.layouts))
        XCTAssertEqual(store.layouts.layout(hotkey: "Ctrl+Alt+D", on: .landscape)?.id, "leftThird")
        XCTAssertEqual(store.layouts.layout(hotkey: "Ctrl+Alt+Cmd+8", on: .landscape)?.id, "mine")
        XCTAssertEqual(s.hotkey(.regionUpload), "Ctrl+Alt+Shift+U")
        XCTAssertEqual(s.hotkey(.ocr), "Ctrl+Alt+Cmd+9")

        SnapSetup.setMagnetKeys(false, store: store)
        XCTAssertEqual(store.layouts.layout(hotkey: "Ctrl+Alt+Shift+D", on: .portrait)?.id, "topThird")
        XCTAssertEqual(s.hotkey(.regionUpload), "Ctrl+Alt+U")
    }

    func testReleasingAShortcut() {
        var l = all
        l.release("Ctrl+Alt+Left", on: [.landscape], except: "right")
        XCTAssertNil(l.layout(hotkey: "Ctrl+Alt+Left", on: .landscape))
        XCTAssertEqual(l.layout(hotkey: "Ctrl+Alt+Left", on: .portrait)?.id, "left")
        l.release("Ctrl+Alt+Right")
        XCTAssertFalse(l.hotkeys.contains("Ctrl+Alt+Right"))
    }

    func testNames() {
        for q in ["leftTwoThirds", "Left Two Thirds", "left-two-thirds", "LEFT TWO THIRDS"] { XCTAssertEqual(all.find(q, on: .landscape)?.id, "leftTwoThirds", q) }
        XCTAssertEqual(all.find("maximize", on: .portrait)?.kind, .area)
        XCTAssertNil(all.find("", on: .landscape))
        XCTAssertNil(all.find("–", on: .landscape))
        XCTAssertNil(all.find("topThird", on: .landscape))
    }

    // MARK: Magnet

    /// A made-up setup in Magnet's format.
    func testMagnetImport() throws {
        func area(_ f: [[[Int]]]) -> [String: Any] { ["area": ["segments": f.map { ["frame": $0] }]] }
        func command(_ name: String, target: [[[Int]]], zones: [[[Int]]] = [], drag: Bool = true, key: (Int, Int)? = nil, menu: Bool = true) -> [String: Any] {
            var d: [String: Any] = ["category": "command", "name": name, "targetArea": area(target), "visibleInMenuBar": ["enabled": menu]]
            d["activationArea"] = area(zones).merging(["enabled": drag]) { $1 }
            if let key { d["keyboardShortcut"] = ["enabled": true, "shortcut": ["carbonKeyCode": key.0, "carbonModifiers": key.1]] }
            return d
        }
        let list: [[String: Any]] = [
            ["category": "divider"],
            command("command:default.name.left", target: [[[0, 0], [12, 12]]], zones: [[[0, 3], [1, 6]]], key: (123, 4096 + 2048)),
            ["category": "divider"],
            command("Column 1", target: [[[0, 0], [6, 12]]], zones: [[[8, 4], [2, 2]]], drag: false, key: (6, 2048 + 512)),
            command("Odd", target: [[[0, 0], [6, 6]], [[6, 6], [6, 6]]], menu: false),
            command("command:default.name.restore", target: []),
            command("command:default.name.somethingNew", target: [[[0, 0], [6, 6]]]),
            command("Beyond", target: [[[20, 10], [40, 40]]]),
        ]
        let data = try JSONSerialization.data(withJSONObject: list)
        let l = try XCTUnwrap(MagnetImport.read(horizontal: data, vertical: nil))
        XCTAssertEqual(l.landscape.map(\.name), ["Left", "Column 1", "Odd", "Restore", "Beyond"])
        XCTAssertEqual(l.landscape[0].id, "left")
        XCTAssertEqual(l.landscape[0].hotkey, "Ctrl+Alt+Left")
        XCTAssertTrue(l.landscape[0].divider)
        XCTAssertEqual(l.landscape[1].area, GridRect(0, 0, 6, 12))
        XCTAssertEqual(l.landscape[1].zones, [GridRect(8, 4, 2, 2)])
        XCTAssertFalse(l.landscape[1].drag)
        XCTAssertEqual(Hotkey.parse(l.landscape[1].hotkey), Hotkey.parse("Alt+Shift+Z"))
        XCTAssertEqual(l.landscape[2].area, GridRect(0, 0, 12, 12), "pieces become the box around them")
        XCTAssertFalse(l.landscape[2].menu)
        XCTAssertEqual(l.landscape[3].kind, .restore)
        XCTAssertEqual(l.landscape[4].area, GridRect(20, 10, 4, 2), "kept on the grid")
        XCTAssertEqual(l.portrait, SnapLayouts.magnetDefaults.portrait)
        XCTAssertNil(MagnetImport.read(horizontal: Data("[]".utf8), vertical: nil))
        XCTAssertNil(MagnetImport.read(horizontal: Data("nonsense".utf8), vertical: nil))
    }

    // MARK: the file

    func testSavedAndReadBack() throws {
        let d = try folder(), store = SnapStore(folder: d)
        XCTAssertTrue(store.isDefault)
        var changes = 0
        store.onChange = { changes += 1 }
        store.update { $0.landscape[0].name = "Links"; $0.portrait.removeAll { $0.id == "center" } }
        store.update { _ in }
        XCTAssertEqual(changes, 1, "only real changes are saved")
        let again = SnapStore(folder: d)
        XCTAssertEqual(again.layouts, store.layouts)
        XCTAssertEqual(again.layouts.landscape[0].name, "Links")
    }

    func testDeletingEveryLayoutStays() throws {
        let d = try folder(), store = SnapStore(folder: d)
        store.update { $0.landscape = []; $0.portrait = [] }
        let again = SnapStore(folder: d)
        XCTAssertFalse(again.unreadable)
        XCTAssertTrue(again.layouts.landscape.isEmpty && again.layouts.portrait.isEmpty)
    }

    func testTheSameLayoutOnTheOtherOrientation() {
        for (l, p) in [("leftThird", "topThird"), ("rightThird", "bottomThird"), ("leftTwoThirds", "topTwoThirds"), ("rightTwoThirds", "bottomTwoThirds"), ("centerThird", "centerThird"), ("left", "left")] {
            XCTAssertEqual(all.counterpart(of: l, on: .portrait)?.id, p)
            XCTAssertEqual(all.counterpart(of: p, on: .landscape)?.id, l)
            XCTAssertEqual(all.counterpart(of: l, on: .landscape)?.id, l)
        }
        XCTAssertNil(all.counterpart(of: "center", on: .portrait), "only areas")
        XCTAssertNil(all.counterpart(of: "", on: .portrait))
    }

    func testAFileThatCantBeReadIsKept() throws {
        let d = try folder(), u = d.appendingPathComponent("window-layouts.json")
        try Data("{ broken".utf8).write(to: u)
        let store = SnapStore(folder: d)
        XCTAssertTrue(store.isDefault)
        XCTAssertTrue(store.unreadable)
        store.update { $0.landscape[0].name = "New" }
        XCTAssertEqual(try String(contentsOf: d.appendingPathComponent("window-layouts.unreadable.json"), encoding: .utf8), "{ broken")
        XCTAssertEqual(SnapStore(folder: d).layouts.landscape[0].name, "New")
    }

    func testHandEditedFile() throws {
        let l = try XCTUnwrap(SnapStore.decode(Data(#"{"landscape":[{"id":"a","name":"A","area":{"x":-3,"y":2,"w":99,"h":0}},{"id":"a","name":"B"}],"portrait":[]}"#.utf8)))
        XCTAssertEqual(l.landscape[0].area, GridRect(0, 2, 24, 1))
        XCTAssertEqual(Set(l.landscape.map(\.id)).count, 2, "two layouts can't share an id")
        XCTAssertTrue(l.landscape[1].menu && l.landscape[1].drag)
        XCTAssertNil(SnapStore.decode(Data("[]".utf8)))
    }

    func testExtrasFillTheDisplay() {
        for a in SnapAxis.allCases {
            for e in SnapLayouts.extras(a) {
                XCTAssertEqual(e.layouts.map { $0.area.w * $0.area.h }.reduce(0, +), a.cols * a.rows, e.title)
                XCTAssertEqual(e.layouts.dropFirst().reduce(e.layouts[0].area) { $0.union($1.area) }, a.full)
            }
        }
    }

    // MARK: the editor's grid

    func testDrawingAreas() {
        let cell = CGSize(width: 10, height: 10)
        XCTAssertEqual(AreaGrid.area(from: CGPoint(x: 55, y: 35), to: CGPoint(x: 12, y: 5), cell: cell, .landscape), GridRect(1, 0, 5, 4))
        XCTAssertEqual(AreaGrid.area(from: CGPoint(x: -20, y: -9), to: CGPoint(x: 900, y: 900), cell: cell, .landscape), SnapAxis.landscape.full)
        let a = GridRect(0, 0, 4, 4), b = GridRect(8, 0, 4, 4)
        XCTAssertEqual(AreaGrid.result([a], GridRect(2, 2, 1, 1), click: true, single: true), [a], "a stray click doesn't shrink a layout")
        XCTAssertEqual(AreaGrid.result([a], b, click: false, single: true), [b])
        XCTAssertEqual(AreaGrid.result([a], b, click: false, single: false), [a, b])
        XCTAssertEqual(AreaGrid.result([a, b], GridRect(1, 1, 1, 1), click: true, single: false), [b])
        XCTAssertEqual(AreaGrid.result([], GridRect(1, 1, 1, 1), click: true, single: false), [GridRect(1, 1, 1, 1)])
    }

    // MARK: when it works

    func testStates() {
        XCTAssertEqual(WindowSnapper.state(on: false, trusted: true, running: []), .off)
        XCTAssertEqual(WindowSnapper.state(on: true, trusted: false, running: ["com.apple.finder"]), .needsAccess)
        XCTAssertEqual(WindowSnapper.state(on: true, trusted: true, running: ["com.apple.finder"]), .ready)
        XCTAssertEqual(WindowSnapper.state(on: true, trusted: true, running: ["com.crowdcafe.windowmagnet"]), .paused("Magnet"))
    }

    func testMenu() throws {
        let menu = try XCTUnwrap(AppDelegate().windowsMenu().submenu), axis = WindowSnapper.frontAxis()
        let layouts = SnapStore.shared.layouts[axis].filter(\.menu)
        let items = menu.items.filter { i in layouts.contains { $0.id == i.representedObject as? String } }
        XCTAssertEqual(items.map(\.title), layouts.map(\.name))
        XCTAssertFalse(items.contains { $0.isEnabled }, "not running in tests")
        XCTAssertTrue(items.allSatisfy { $0.image != nil })
        let left = try XCTUnwrap(items.first { $0.representedObject as? String == "left" })
        XCTAssertEqual(left.keyEquivalentModifierMask, [.control, .option])
        XCTAssertEqual(menu.items.last?.title, "Window layouts…")
    }

    /// Agents get the layouts and their rectangles, and are told why a window can't be moved.
    func testAgentTools() throws {
        func body(_ j: MCP.JSON) throws -> [String: Any] { try XCTUnwrap(j["structuredContent"] as? [String: Any] ?? j) }
        let d = try body(Agent.listWindowLayouts([:]))
        let list = try XCTUnwrap(d["layouts"] as? [[String: Any]])
        XCTAssertEqual(list.first?["id"] as? String, SnapStore.shared.layouts[WindowSnapper.axis(NSScreen.screens[0])].first?.id)
        XCTAssertNotNil(list.first?["rect"])
        XCTAssertEqual(d["ready"] as? Bool, false, "not started in tests")
        for bad in [[:], ["layout": "left", "x": 1], ["x": 1, "y": 1], ["x": 0, "y": 0, "width": 0, "height": 5], ["layout": "left", "display": 99], ["layout": "left"]] as [MCP.JSON] {
            XCTAssertThrowsError(try Agent.arrangeWindow(bad), "\(bad)")
        }
    }
}
