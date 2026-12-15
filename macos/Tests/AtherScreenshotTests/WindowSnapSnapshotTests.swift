import AppKit
import SwiftUI
import XCTest
@testable import AtherScreenshot

// The window layouts editor, its settings, the palette's Windows tab, the green-button menu and the drag preview rendered to
// PNGs for a visual check: ATHER_TEST_OUT=<dir> xcrun swift test --filter WindowSnapSnapshot
final class WindowSnapSnapshotTests: XCTestCase {
    private var out: URL!

    override func setUpWithError() throws {
        guard let dir = ProcessInfo.processInfo.environment["ATHER_TEST_OUT"] else { throw XCTSkip("set ATHER_TEST_OUT") }
        out = URL(fileURLWithPath: dir)
        _ = NSApplication.shared
    }

    private func snap(_ v: NSView, _ size: NSSize, _ name: String) throws {
        let w = NSWindow(contentRect: NSRect(origin: .zero, size: size), styleMask: [.titled], backing: .buffered, defer: false)
        w.isReleasedWhenClosed = false
        w.appearance = NSAppearance(named: .darkAqua)
        w.backgroundColor = Theme.bg
        w.contentView = v
        w.setContentSize(size)
        w.orderFront(nil)
        defer { w.close() }
        RunLoop.main.run(until: Date().addingTimeInterval(0.6))
        v.layoutSubtreeIfNeeded()
        v.display()
        let rep = try XCTUnwrap(v.bitmapImageRepForCachingDisplay(in: v.bounds))
        v.cacheDisplay(in: v.bounds, to: rep)
        try rep.representation(using: .png, properties: [:])?.write(to: out.appendingPathComponent(name + ".png"))
    }

    func testEditor() throws {
        let size = NSSize(width: 940, height: 680)
        try snap(NSHostingView(rootView: LayoutsView(selected: "leftThird", state: .ready)), size, "layouts-landscape")
        try snap(NSHostingView(rootView: LayoutsView(axis: .portrait, selected: "topTwoThirds", state: .ready)), size, "layouts-portrait")
        try snap(NSHostingView(rootView: LayoutsView(selected: "restore", state: .needsAccess)), size, "layouts-needs-access")
        try snap(NSHostingView(rootView: LayoutsView(selected: "maximize", state: .paused("Magnet"))), size, "layouts-paused")
    }

    func testSettings() throws {
        try snap(NSHostingView(rootView: SettingsView(query: "snap")), NSSize(width: 680, height: 620), "settings-windows")
    }

    func testPaletteAndIcons() throws {
        let items = SnapStore.shared.layouts.landscape.map { l in
            PaletteItem(id: "snap:" + l.id, title: "Window: " + l.name, image: SnapIcon.image(l, .landscape, height: 14), hint: Hotkey.display(l.hotkey), tab: 0) {}
        }
        Palette.shared.show(items, placeholder: "Type a command…", mruKey: "WindowSnapSnapshotMRU")
        defer { Palette.shared.close() }
        let v = try XCTUnwrap(NSApp.windows.first { $0.isVisible && $0 is KeyablePanel }?.contentView)
        RunLoop.main.run(until: Date().addingTimeInterval(0.2))
        let rep = try XCTUnwrap(v.bitmapImageRepForCachingDisplay(in: v.bounds))
        v.cacheDisplay(in: v.bounds, to: rep)
        try rep.representation(using: .png, properties: [:])?.write(to: out.appendingPathComponent("palette-windows.png"))
    }

    func testGreenButtonMenuAndPreview() throws {
        for a in SnapAxis.allCases {
            let g = SnapIconGrid(layouts: SnapLayouts.defaults[a], axis: a) { _ in }
            g.hover = 8
            let host = NSView(frame: NSRect(origin: .zero, size: g.fittingSize))
            host.wantsLayer = true
            host.layer?.backgroundColor = Theme.surface.cgColor
            host.addSubview(g)
            try snap(host, g.fittingSize, "green-button-menu-\(a.rawValue)")
        }
    }

    /// The setup of the Magnet app on this Mac, read only (ATHER_MAGNET=1): what the import would bring in.
    func testMagnetSetupOnThisMac() throws {
        try XCTSkipIf(ProcessInfo.processInfo.environment["ATHER_MAGNET"] == nil)
        let l = try XCTUnwrap(SnapSetup.magnet())
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("ather-magnet-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }
        let store = SnapStore(folder: folder)
        store.set(l)
        XCTAssertEqual(SnapStore(folder: folder).layouts, l, "survives the file")
        for a in SnapAxis.allCases {
            for x in l[a] { print("magnet \(a.rawValue): \(x.name) \(x.kind) \(x.area) zones \(x.zones.count) \(Hotkey.display(x.hotkey))") }
        }
        try snap(NSHostingView(rootView: LayoutsView(store: store, selected: l.landscape.last?.id, state: .ready)), NSSize(width: 940, height: 1100), "magnet-import")
    }
}
