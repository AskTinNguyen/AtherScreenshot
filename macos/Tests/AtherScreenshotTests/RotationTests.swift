import AppKit
import Carbon.HIToolbox
import XCTest
@testable import AtherScreenshot

// Rotating a picture in the editor: quarter turns of the screenshot, its crop, layers and annotations.
final class RotationTests: XCTestCase {
    override func setUp() {
        _ = NSApplication.shared
        Editor.keepOffscreen = true
    }

    override func tearDown() {
        for e in Editor.instances { e.window.close() }
        Editor.instances.removeAll()
        Editor.keepOffscreen = false
    }

    // MARK: helpers

    // Every pixel different, so a turn that blurs, shifts or mirrors shows.
    private func pattern(_ w: Int, _ h: Int, clear: Bool = false) -> CGImage {
        let ctx = makeContext(width: w, height: h)!
        for y in 0..<h { for x in 0..<w where !(clear && x < 10) {
            ctx.setFillColor(CGColor(srgbRed: CGFloat(x % 256) / 255, green: CGFloat(y % 256) / 255, blue: CGFloat((x * 7 + y * 13) % 256) / 255, alpha: 1))
            ctx.fill(CGRect(x: x, y: y, width: 1, height: 1))
        } }
        return ctx.makeImage()!
    }

    // Pixels from the top left, BGRA.
    private func pixels(_ img: CGImage) -> [UInt32] {
        let ctx = makeContext(width: img.width, height: img.height, flipped: false)!
        ctx.interpolationQuality = .none
        ctx.draw(img, in: CGRect(x: 0, y: 0, width: img.width, height: img.height))
        let row = ctx.bytesPerRow / 4, p = ctx.data!.bindMemory(to: UInt32.self, capacity: row * img.height)
        return (0..<img.height).flatMap { y in (0..<img.width).map { p[y * row + $0] } }
    }

    // The reference: the image turned pixel by pixel.
    private func turnedPixels(_ img: CGImage, _ turns: Int) -> [UInt32] {
        var p = pixels(img), w = img.width, h = img.height
        for _ in 0..<(turns & 3) {
            var q = [UInt32](repeating: 0, count: p.count)
            for y in 0..<h { for x in 0..<w { q[x * h + (h - 1 - y)] = p[y * w + x] } }
            (p, w, h) = (q, h, w)
        }
        return p
    }

    private func editor(_ img: CGImage) -> Editor {
        let e = Editor.open(img, scale: 1)
        e.library = Library(persists: false)
        e.pasteboard = NSPasteboard(name: NSPasteboard.Name("ather-rotation-test"))
        e.styled = false
        e.window.setContentSize(NSSize(width: 1300, height: 860))
        e.window.contentView?.layoutSubtreeIfNeeded()
        return e
    }

    private func key(_ e: Editor, _ code: Int, _ flags: NSEvent.ModifierFlags) {
        e.canvas.keyDown(with: NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: flags, timestamp: 0, windowNumber: e.window.windowNumber,
                                                context: nil, characters: "", charactersIgnoringModifiers: "", isARepeat: false, keyCode: UInt16(code))!)
    }

    private func layer(_ img: CGImage, _ r: CGRect) -> Annot {
        var a = Annot(tool: .image, color: 6, level: 0, unit: 1, pts: [r.origin, CGPoint(x: r.maxX, y: r.maxY)])
        a.layer = ImageLayer(image: img, source: nil)
        return a
    }

    // MARK: the picture

    func testEveryPixelLandsWhereItShould() {
        for (w, h) in [(120, 70), (121, 70), (71, 71)] {   // even, odd and square
            let img = pattern(w, h)
            for t in 1...3 {
                let e = editor(img)
                for _ in 0..<t { e.canvas.rotate(1) }
                let out = e.export()
                XCTAssertEqual([out.width, out.height], t == 2 ? [w, h] : [h, w])
                XCTAssertTrue(pixels(out) == turnedPixels(img, t), "\(w) × \(h), \(t) turns")
            }
        }
    }

    func testTurningASeeThroughPictureDoesNotFillIt() {
        let img = pattern(60, 40, clear: true), e = editor(img)
        XCTAssertNotNil(e.canvas.state.fill)
        e.canvas.rotate(-1)
        XCTAssertTrue(pixels(e.export()) == turnedPixels(img, 3))
    }

    // Cropping and turning gives the same picture in either order, also with added space.
    func testCropTurnsWithThePicture() {
        let img = pattern(120, 70)
        for crop in [CGRect(x: 10, y: 20, width: 50, height: 30), CGRect(x: -15, y: 0, width: 160, height: 90)] {
            let e = editor(img)
            e.canvas.state.crop = crop
            e.canvas.changed(pixels: true)
            let before = e.export()
            e.canvas.rotate(1)
            XCTAssertTrue(pixels(e.export()) == turnedPixels(before, 1), "\(crop)")
            e.canvas.resetFrame()
            XCTAssertEqual(e.canvas.visible, CGRect(x: 0, y: 0, width: 70, height: 120))
        }
    }

    func testUndoRedoAndKeys() {
        let img = pattern(120, 70), e = editor(img)
        key(e, kVK_ANSI_R, [.command, .shift])
        XCTAssertEqual(e.canvas.state.turns, 1)
        XCTAssertTrue(e.dirty)
        XCTAssertTrue(e.window.title.contains("70 × 120"), e.window.title)
        key(e, kVK_ANSI_Z, .command)
        XCTAssertTrue(pixels(e.export()) == pixels(img))
        key(e, kVK_ANSI_Z, [.command, .shift])
        XCTAssertTrue(pixels(e.export()) == turnedPixels(img, 1))
        key(e, kVK_ANSI_L, [.command, .shift])
        key(e, kVK_ANSI_L, [.command, .shift])
        XCTAssertTrue(pixels(e.export()) == turnedPixels(img, 3))
    }

    func testTrayPicturesTurnOnTheirOwn() {
        let a = pattern(120, 70), b = pattern(90, 50), e = editor(a)
        e.canvas.rotate(1)
        XCTAssertTrue(e.add(b))
        XCTAssertTrue(pixels(e.exportPicture(0)) == turnedPixels(a, 1))
        XCTAssertTrue(pixels(e.exportPicture(1)) == pixels(b))
        e.select(0)
        XCTAssertTrue(pixels(e.export()) == turnedPixels(a, 1))
        e.canvas.undo()
        XCTAssertTrue(pixels(e.export()) == pixels(a))
    }

    // MARK: what's on it

    // Blur, pixelate, boxes and layers turn with what they cover: the turned export is the export, turned.
    func testMarksStayOnWhatTheyMark() {
        let img = pattern(200, 120), e = editor(img)
        var spot = Annot(tool: .spotlight, color: 0, level: 0, unit: 1, pts: [CGPoint(x: 20, y: 30), CGPoint(x: 90, y: 80)])
        e.canvas.state.annots = [layer(pattern(40, 30), CGRect(x: 100, y: 50, width: 40, height: 30)), spot]
        e.canvas.changed(pixels: true)
        let before = e.export()
        e.canvas.rotate(1)
        XCTAssertTrue(close(pixels(e.export()), turnedPixels(before, 1)))
        spot = e.canvas.state.annots[1]
        XCTAssertEqual(spot.rect, CGRect(x: 40, y: 20, width: 50, height: 70))
        for _ in 0..<3 { e.canvas.rotate(1) }
        XCTAssertEqual(e.canvas.state.annots[1].rect, CGRect(x: 20, y: 30, width: 70, height: 50))
        XCTAssertTrue(pixels(e.export()) == pixels(before))
    }

    // Antialiased edges may differ by a hair.
    private func close(_ a: [UInt32], _ b: [UInt32]) -> Bool {
        a.count == b.count && zip(a, b).allSatisfy { x, y in (0..<4).allSatisfy { abs(Int(x >> ($0 * 8) & 255) - Int(y >> ($0 * 8) & 255)) <= 3 } }
    }

    func testTextStaysUprightAndInside() {
        let e = editor(pattern(600, 200))
        var t = Annot(tool: .text, color: 0, level: 0, unit: 1, pts: [CGPoint(x: 20, y: 5)], text: "A note that is much wider than the turned picture is, so it wraps")
        t.wrap = 560
        let step = Annot(tool: .step, color: 0, level: 0, unit: 1, pts: [CGPoint(x: 500, y: 40)], step: 3)
        var hidden = t
        hidden.pts = [CGPoint(x: 20, y: 190)]   // hangs over the edge already
        e.canvas.state.annots = [t, step, hidden]
        e.canvas.rotate(1)
        let r = Render.textRect(e.canvas.state.annots[0])
        XCTAssertTrue(CGRect(x: 0, y: 0, width: 200, height: 600).insetBy(dx: -1, dy: -1).contains(r), "\(r)")
        XCTAssertGreaterThan(r.height, Render.textRect(t).height * 1.5)
        XCTAssertEqual(e.canvas.state.annots[1].pts, [CGPoint(x: 160, y: 500)])
        let c = Render.textRect(e.canvas.state.annots[2]), h = Render.textRect(hidden)
        XCTAssertEqual(c.midX, 200 - h.midY, accuracy: 0.5)
        XCTAssertEqual(c.midY, h.midX, accuracy: 0.5)
        e.canvas.undo()
        XCTAssertEqual(e.canvas.state.annots[0].pts, t.pts)
        XCTAssertEqual(e.canvas.state.annots[0].wrap, 560)
    }

    // Moving text to fit the turned picture isn't for good: turning back puts it back, unless it was changed.
    func testTurningBackRestoresText() {
        let e = editor(pattern(600, 200))
        var t = Annot(tool: .text, color: 0, level: 0, unit: 1, pts: [CGPoint(x: 20, y: 5)], text: "A note that is much wider than the turned picture is, so it wraps")
        t.wrap = 560
        let r = Render.textRect(t)
        func same(_ a: CGRect, _ b: CGRect) -> Bool { abs(a.minX - b.minX) < 0.01 && abs(a.minY - b.minY) < 0.01 && a.size == b.size }
        for turns in [[1, -1], [-1, 1], [1, 1, 1, 1], [1, 1, -1, -1]] {
            e.canvas.state.annots = [t]
            for n in turns { e.canvas.rotate(n) }
            XCTAssertTrue(same(Render.textRect(e.canvas.state.annots[0]), r), "\(turns): \(Render.textRect(e.canvas.state.annots[0])), was \(r)")
        }
        e.canvas.state.annots = [t]
        e.canvas.rotate(1)
        e.canvas.state.annots[0] = e.canvas.state.annots[0].moved(0, 100)   // moved by hand: turns from there
        let moved = Render.textRect(e.canvas.state.annots[0])
        e.canvas.rotate(-1)
        XCTAssertEqual(Render.textRect(e.canvas.state.annots[0]).midX, moved.midY, accuracy: 0.5)
    }

    // A selected image layer turns by itself, around its middle.
    func testSelectedLayerTurnsByItself() {
        let e = editor(pattern(200, 120)), img = pattern(40, 30)
        e.canvas.state.annots = [layer(img, CGRect(x: 100, y: 50, width: 40, height: 30))]
        e.canvas.selected = 0
        e.canvas.rotate(1)
        XCTAssertEqual(e.canvas.state.turns, 0)
        XCTAssertEqual(e.canvas.state.annots[0].rect, CGRect(x: 105, y: 45, width: 30, height: 40))
        let out = e.export()
        XCTAssertEqual(out.width, 200)
        XCTAssertTrue(pixels(out.cropping(to: CGRect(x: 105, y: 45, width: 30, height: 40))!) == turnedPixels(img, 1))
    }

    func testCollageKeepsDeletionsBordersAndOpacity() {
        let e = editor(pattern(1, 1)), imgs = [pattern(160, 100), pattern(90, 130), pattern(120, 120)], c = e.canvas
        e.collage = CollageSpec(images: imgs, sources: imgs.map { _ in nil })
        e.applyCollage(undoable: false)
        XCTAssertEqual(c.state.annots.count, 3)
        c.selected = 1
        c.deleteSelected()
        c.state.annots[0].layer?.border = true
        c.state.annots[0].layer?.opacity = 0.5
        c.state.annots[0].color = 2
        c.selected = 0
        c.rotate(1)
        XCTAssertEqual(c.state.annots.map { $0.layer!.slot }, [0, 2])
        XCTAssertEqual(c.state.annots.map { $0.layer!.turns }, [1, 0])
        XCTAssertEqual(c.state.annots[0].layer?.border, true)
        XCTAssertEqual(c.state.annots[0].layer?.opacity, 0.5)
        XCTAssertEqual(c.state.annots[0].color, 2)
        c.undo()
        c.undo()
        XCTAssertEqual(c.state.annots.count, 3)
        e.applyCollage()
        XCTAssertEqual(c.state.annots.map { $0.layer!.slot }, [0, 1, 2])
    }

    func testCollageKeepsItsTurns() throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("ather-rotation-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir) }
        let urls = try [(160, 100), (90, 130)].enumerated().map { i, s in
            let u = dir.appendingPathComponent("\(i).png")
            try pattern(s.0, s.1).pngData()!.write(to: u)
            return u
        }
        let e = try XCTUnwrap(Editor.openCollage(urls)), c = e.canvas
        c.selected = 0
        c.rotate(1)   // one screenshot of it
        func aspect(_ slot: Int) -> CGFloat { let r = c.state.annots.first { $0.layer?.slot == slot }!.rect; return r.width / r.height }
        XCTAssertEqual(aspect(0), 100.0 / 160, accuracy: 0.03)
        XCTAssertEqual(c.state.annots[c.selected!].layer?.slot, 0)
        c.selected = nil
        let size = c.visible.size
        c.rotate(1)   // all of it
        XCTAssertEqual(c.visible.size, CGSize(width: size.height, height: size.width))
        XCTAssertEqual(aspect(0), 160.0 / 100, accuracy: 0.03)
        let whole = c.visible, rects = c.state.annots.map(\.rect)
        e.applyCollage()   // laid out again (a new gap, a swap): stays turned
        XCTAssertEqual(c.visible, whole)
        XCTAssertEqual(c.state.annots.map(\.rect), rects)
        XCTAssertEqual(c.state.annots.map { $0.layer!.turns }, [2, 1])
        for a in c.state.annots { XCTAssertTrue(whole.insetBy(dx: -1, dy: -1).contains(a.rect)) }
    }

    // Turning while auto-redact is still reading: the boxes must land on the text's new place.
    func testAutoRedactFollowsATurnMadeMeanwhile() throws {
        let ctx = makeContext(width: 900, height: 300)!
        ctx.setFillColor(.white)
        ctx.fill(CGRect(x: 0, y: 0, width: 900, height: 300))
        withNSContext(ctx, flipped: true) {
            NSAttributedString(string: "jane.doe@example.com", attributes: [.font: NSFont.systemFont(ofSize: 40), .foregroundColor: NSColor.black]).draw(at: CGPoint(x: 40, y: 30))
        }
        let e = editor(ctx.makeImage()!)
        e.autoRedact()
        e.canvas.rotate(1)
        let end = Date().addingTimeInterval(30)
        while e.canvas.state.annots.isEmpty, Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.05)) }
        let box = try XCTUnwrap(e.canvas.state.annots.first).rect
        // The text's middle, about (245, 54), is at (246, 245) once turned right.
        XCTAssertTrue(box.contains(CGPoint(x: 300 - 54, y: 245)), "\(box)")
        XCTAssertGreaterThan(box.height, box.width)
    }

    func testToolbarButtonTurnsAndFitsTheSmallestWindow() {
        let e = editor(pattern(100, 100))
        func stacks(_ v: NSView) -> [NSStackView] { v.subviews.flatMap { ($0 as? NSStackView).map { [$0] } ?? stacks($0) } }
        let bars = stacks(e.window.contentView!).filter { $0.superview is EditorToolbar }
        XCTAssertEqual(bars.count, 2)
        XCTAssertLessThanOrEqual(bars.reduce(28) { $0 + $1.fittingSize.width }, e.window.minSize.width)
        let button = bars.flatMap(\.arrangedSubviews).compactMap { $0 as? NSButton }.first { $0.toolTip?.hasPrefix("Rotate right") == true }
        XCTAssertNotNil(button?.image)
        button?.performClick(nil)
        XCTAssertEqual(e.canvas.state.turns, 1)
    }
}
