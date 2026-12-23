import AppKit
import SwiftUI
import XCTest
@testable import AtherScreenshot

// The voice recorder setup steps and Settings › AI agents' Connect buttons rendered to PNGs for a visual check:
// ATHER_TEST_OUT=<dir> xcrun swift test --filter RecorderSnapshot
final class RecorderSnapshotTests: XCTestCase {
    @MainActor
    func testSetupSteps() throws {
        guard let dir = ProcessInfo.processInfo.environment["ATHER_TEST_OUT"] else { throw XCTSkip("set ATHER_TEST_OUT") }
        _ = NSApplication.shared
        let m = RecorderSetupModel()
        m.found = [NeoFound(id: UUID(), rssi: -48), NeoFound(id: UUID(), rssi: -71), NeoFound(id: UUID(), rssi: -88)]
        m.chosen = m.found[0].id
        m.name = "Boya Notra Neo"
        m.serial = "GL3420000000X"
        let steps: [(String, RecorderSetupModel.Step)] = [
            ("1-prepare", .prepare), ("2-pick", .pick), ("3-test", .test), ("4-done", .done),
            ("5-problem", .problem(title: "No Boya Notra Neo found", detail: "Check the list above, press the Record button once to wake it, and try again.", privacy: false)),
        ]
        for (name, step) in steps {
            m.step = step
            let v = NSHostingView(rootView: RecorderSetupView(m: m) {})
            v.frame = NSRect(x: 0, y: 0, width: 520, height: 500)
            v.appearance = NSAppearance(named: .darkAqua)
            snap(v, URL(fileURLWithPath: dir).appendingPathComponent("recorder-setup-\(name).png"))
        }
        let row = NSHostingView(rootView: Form { AgentClientsRow() }.formStyle(.grouped).frame(width: 560))
        row.frame = NSRect(x: 0, y: 0, width: 560, height: 330)
        row.appearance = NSAppearance(named: .darkAqua)
        snap(row, URL(fileURLWithPath: dir).appendingPathComponent("settings-agent-clients.png"))
    }

    @MainActor
    private func snap(_ view: NSView, _ url: URL) {
        RunLoop.main.run(until: Date().addingTimeInterval(0.2))
        view.layoutSubtreeIfNeeded()
        view.display()
        guard let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return XCTFail("no rep") }
        view.cacheDisplay(in: view.bounds, to: rep)
        try? rep.representation(using: .png, properties: [:])?.write(to: url)
    }
}
