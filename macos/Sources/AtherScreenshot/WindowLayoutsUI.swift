import SwiftUI
import UniformTypeIdentifiers

// The Window layouts window: every layout with its area, trigger areas and shortcut, for landscape and portrait displays;
// adding, ordering, Magnet's shortcuts and setup, and the layouts file. Also the row in Settings › Windows.

private func c(_ n: NSColor) -> Color { Color(nsColor: n) }

/// Redraws views when snapping is allowed, paused or turned off, or a shortcut turns out to be taken.
final class SnapStatus: ObservableObject {
    static let shared = SnapStatus()
}

// MARK: - what can be done with the whole set

enum SnapSetup {
    /// Captures that use a letter Magnet uses for a window, and where they go when Magnet's shortcuts are chosen.
    static let moved: [(cmd: Cmd, from: String, to: String)] = [
        (.regionUpload, "Ctrl+Alt+U", "Ctrl+Alt+Shift+U"), (.palette, "Ctrl+Alt+K", "Ctrl+Alt+Shift+K"), (.regionEdit, "Ctrl+Alt+E", "Ctrl+Alt+Shift+E"),
        (.recordGif, "Ctrl+Alt+G", "Ctrl+Alt+Shift+G"), (.ocr, "Ctrl+Alt+T", "Ctrl+Alt+Shift+T"),
    ]

    static func usesMagnetKeys(_ l: SnapLayouts) -> Bool { l.layout(hotkey: "Ctrl+Alt+U", on: .landscape)?.id == "topLeft" }

    static func setMagnetKeys(_ on: Bool, store: SnapStore = .shared, settings: Settings = .shared) {
        for m in moved where settings.hotkey(m.cmd) == (on ? m.from : m.to) { settings.set("Hotkey." + m.cmd.rawValue, on ? m.to : m.from) }
        store.update { on ? $0.useKeys(of: .magnetDefaults, from: .defaults) : $0.useKeys(of: .defaults, from: .magnetDefaults) }
    }

    /// The setup from the Magnet app on this Mac, if it was ever used.
    static func magnet() -> SnapLayouts? {
        guard let d = UserDefaults(suiteName: MagnetImport.bundleID), let h = d.data(forKey: "horizontalCommands") else { return nil }
        return MagnetImport.read(horizontal: h, vertical: d.data(forKey: "verticalCommands"))
    }

    static func importMagnet() {
        guard let l = magnet() else {
            return Toast.shared.show("No Magnet setup found", "Magnet 3 hasn't been used on this Mac. “Use Magnet's shortcuts” gives you its defaults.", ms: 5000)
        }
        guard confirm("Use your Magnet setup?", "Your window layouts are replaced by the \(l.landscape.count) landscape and \(l.portrait.count) portrait ones from Magnet, with their shortcuts and trigger areas. Captures that use the same shortcuts move to ⌃⌥⇧: \(movedText).", "Import") else { return }
        use(l)
        Toast.shared.show("Magnet setup imported", WindowSnapper.shared.state == .paused("Magnet") ? "Quit Magnet to start using it here." : "Your layouts work in Ather Screenshot now.", ms: 5000)
    }

    /// Takes a set as it is; captures give way to its shortcuts.
    static func use(_ l: SnapLayouts, store: SnapStore = .shared, settings: Settings = .shared) {
        let keys = l.hotkeys.compactMap(Hotkey.parse)
        for m in moved where settings.hotkey(m.cmd) == m.from && keys.contains(where: { $0 == Hotkey.parse(m.from) }) && !keys.contains(where: { $0 == Hotkey.parse(m.to) }) {
            settings.set("Hotkey." + m.cmd.rawValue, m.to)
        }
        store.set(l)
    }

    static var movedText: String { moved.map { "\(cmdDef($0.cmd).title) (\(Hotkey.display($0.to)))" }.joined(separator: ", ") }

    static func confirm(_ title: String, _ text: String, _ ok: String) -> Bool {
        let a = NSAlert()
        a.messageText = title
        a.informativeText = text
        a.addButton(withTitle: ok)
        a.addButton(withTitle: "Cancel")
        return a.runModal() == .alertFirstButtonReturn
    }

    /// macOS 15 and later tile windows dragged to an edge too (on unless turned off): two previews at once.
    static var macOSTiles: Bool {
        guard #available(macOS 15, *) else { return false }
        let d = UserDefaults(suiteName: "com.apple.WindowManager")
        return ["EnableTilingByEdgeDrag", "EnableTopTilingByEdgeDrag"].contains { d?.object(forKey: $0) as? Bool ?? true }
    }
    static func openDesktopSettings() {
        NSWorkspace.shared.open(URL(string: "x-apple.systempreferences:com.apple.Desktop-Settings.extension")!)
    }
}

// MARK: - status, shared by the window and Settings

struct SnapStatusView: View {
    @ObservedObject private var status = SnapStatus.shared
    @ObservedObject private var s = Settings.shared
    var preset: WindowSnapper.State? = nil   // snapshots

    var body: some View {
        let state = preset ?? WindowSnapper.shared.state
        VStack(alignment: .leading, spacing: 6) {
            switch state {
            case .ready: EmptyView()
            case .off: line("pause.circle", "Window layouts are turned off.") { Button("Turn on") { s.set("WindowSnap", true) } }
            case .needsAccess:
                line("hand.raised", "Moving other apps' windows needs Accessibility. Shortcuts and dragging start working as soon as it's allowed.") {
                    Button("Allow…") { QuickPromptsMac.askForAccessibility() }
                }
            case .paused(let name):
                line("pause.circle", "Paused while \(name) is running, so windows aren't moved twice.") {
                    Button("Quit \(name)") {
                        NSWorkspace.shared.runningApplications.filter { WindowSnapper.managers[$0.bundleIdentifier ?? ""] == name }.forEach { $0.terminate() }
                    }
                }
            }
            if state == .ready, s.bool("SnapDrag"), WindowSnapper.shared.macOSTiled || SnapSetup.macOSTiles {
                line("macwindow.on.rectangle", "macOS also tiles windows dragged to the edges. Turn it off in Desktop & Dock › Windows to see only one preview.") {
                    Button("Open…") { SnapSetup.openDesktopSettings() }
                }
            }
        }
    }

    private func line(_ icon: String, _ text: String, @ViewBuilder _ action: () -> some View) -> some View {
        HStack(spacing: 10) {
            Image(systemName: icon).foregroundColor(.orange)
            Text(text).font(.system(size: 12)).foregroundColor(c(Theme.textDim)).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 8)
            action()
        }
        .padding(.horizontal, 12).padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 8).fill(c(Theme.raised)))
    }
}

struct SnapSettingsRow: View {
    @ObservedObject private var store = SnapStore.shared

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Layouts, shortcuts and trigger areas")
                    Text("\(store.layouts.landscape.count) for landscape displays, \(store.layouts.portrait.count) for portrait").font(.system(size: 11)).foregroundColor(c(Theme.muted))
                }
                Spacer()
                Button("Window layouts…") { LayoutsWindow.show() }
            }
            SnapStatusView()
        }
    }
}

// MARK: - the window

struct LayoutsView: View {
    @ObservedObject var store = SnapStore.shared
    @ObservedObject private var status = SnapStatus.shared
    @State var axis = SnapAxis.landscape
    @State var selected: String? = "left"
    var state: WindowSnapper.State? = nil   // snapshots

    private var list: [SnapLayout] { store.layouts[axis] }
    private var index: Int? { list.firstIndex { $0.id == selected } }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 12) {
                Picker("", selection: $axis) {
                    Text("Landscape displays").tag(SnapAxis.landscape)
                    Text("Portrait displays").tag(SnapAxis.portrait)
                }
                .pickerStyle(.segmented).labelsHidden().frame(width: 300)
                Spacer()
                addMenu
                setupMenu
            }
            .padding(.horizontal, 16).padding(.vertical, 12)
            .background(c(Theme.surface))
            Rectangle().fill(c(Theme.border)).frame(height: 1)
            SnapStatusView(preset: state).padding(.horizontal, 16).padding(.top, 10)
            HStack(spacing: 0) {
                sidebar.frame(width: 280)
                Rectangle().fill(c(Theme.border)).frame(width: 1).padding(.vertical, 12)
                if let i = index { detail(i) } else {
                    Text(list.isEmpty ? "No layouts here. Add one, or bring back the defaults from Setup." : "Pick a layout to change it.")
                        .foregroundColor(c(Theme.muted)).frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
        }
        .background(c(Theme.bg)).foregroundColor(c(Theme.text))
        .frame(minWidth: 820, minHeight: 560)
        .onChange(of: axis) { if index == nil { selected = list.first?.id } }
    }

    private var addMenu: some View {
        Menu {
            Button("Blank layout") { add([SnapLayout(name: "New Layout", area: GridRect(axis.cols / 4, axis.rows / 4, axis.cols / 2, axis.rows / 2))]) }
            Divider()
            ForEach(SnapLayouts.extras(axis), id: \.title) { e in Button(e.title) { add(e.layouts) } }
        } label: { Label("Add", systemImage: "plus") }
            .menuStyle(.button).fixedSize()
    }

    private var setupMenu: some View {
        Menu("Setup") {
            Button("Import from Magnet…") { SnapSetup.importMagnet(); selected = list.first?.id }
            if SnapSetup.usesMagnetKeys(store.layouts) {
                Button("Use Ather's shortcuts (letters on ⌃⌥⇧)…") {
                    if SnapSetup.confirm("Use Ather's shortcuts?", "The letters move from ⌃⌥ to ⌃⌥⇧, and captures that gave way to them get their own shortcuts back. Shortcuts you changed stay.", "Use Ather's Shortcuts") { SnapSetup.setMagnetKeys(false) }
                }
            } else {
                Button("Use Magnet's shortcuts (letters on ⌃⌥)…") {
                    if SnapSetup.confirm("Use Magnet's shortcuts?", "The letters move from ⌃⌥⇧ to ⌃⌥. These captures use the same keys and move to ⌃⌥⇧: \(SnapSetup.movedText). Shortcuts you changed stay.", "Use Magnet's Shortcuts") { SnapSetup.setMagnetKeys(true) }
                }
            }
            Divider()
            Button("Open a layouts file…") { openFile() }
            Button("Save layouts to a file…") { saveFile() }
            Divider()
            Button("Bring back the defaults…") {
                if SnapSetup.confirm("Bring back the default layouts?", "Your own layouts, areas and shortcuts are removed. Save them to a file first if you may want them again.", "Bring Back Defaults") {
                    SnapSetup.setMagnetKeys(false)
                    store.set(.defaults)
                    selected = list.first?.id
                }
            }
            .disabled(store.isDefault)
        }
        .menuStyle(.button).fixedSize()
    }

    private var sidebar: some View {
        List(selection: $selected) {
            ForEach(list) { l in
                VStack(spacing: 0) {
                    HStack(spacing: 10) {
                        Image(nsImage: SnapIcon.image(l, axis, height: 14)).renderingMode(.template).foregroundColor(c(Theme.textDim)).frame(width: 24)
                        Text(l.name).lineLimit(1)
                        Spacer(minLength: 6)
                        if WindowSnapper.shared.problems[l.hotkey] != nil { Image(systemName: "exclamationmark.triangle.fill").font(.system(size: 10)).foregroundColor(.orange) }
                        Text(l.hotkey.isEmpty ? "" : Hotkey.display(l.hotkey)).font(.system(size: 12, weight: .medium)).foregroundColor(c(Theme.muted))
                    }
                    .padding(.vertical, 4)
                    if l.divider { Rectangle().fill(c(Theme.border)).frame(height: 1).padding(.top, 5) }
                }
                .tag(l.id)
                .contextMenu {
                    Button("Duplicate") { duplicate(l) }
                    Button(l.divider ? "Remove the line below" : "Add a line below") { change(l.id) { $0.divider.toggle() } }
                    Divider()
                    Button("Delete") { remove(l.id) }
                }
            }
            .onMove { from, to in store.update { $0[axis].move(fromOffsets: from, toOffset: to) } }
            .listRowSeparator(.hidden)
        }
        .listStyle(.sidebar).scrollContentBackground(.hidden)
        .onDeleteCommand { if let id = selected { remove(id) } }
    }

    @ViewBuilder
    private func detail(_ i: Int) -> some View {
        let l = list[i]
        ScrollView {
            VStack(alignment: .leading, spacing: 18) {
                TextField("Name", text: field(l.id, \.name)).textFieldStyle(.roundedBorder).font(.system(size: 15, weight: .semibold)).frame(maxWidth: 320)
                if l.kind == .area {
                    HStack(alignment: .top, spacing: 24) {
                        grid("Window area", "Drag across the display.", axis: axis, areas: [l.area], single: true) { a in change(l.id) { $0.area = a[0] } }
                        grid("Trigger areas", "Drop a window here to snap it. Drag to add one, click one to remove it. Thin ones at an edge count only close to it.",
                             axis: axis, areas: l.zones, single: false, dimmed: !l.drag) { a in change(l.id) { $0.zones = a; if !a.isEmpty { $0.drag = true } } }
                    }
                } else {
                    Text(about(l.kind)).font(.system(size: 13)).foregroundColor(c(Theme.textDim)).fixedSize(horizontal: false, vertical: true)
                }
                VStack(alignment: .leading, spacing: 12) {
                    HStack(spacing: 12) {
                        Text("Shortcut").frame(width: 90, alignment: .leading)
                        HotkeyField(text: l.hotkey) { hk in
                            AppDelegate.assign(hk, to: nil)
                            store.update { $0.release(hk, on: [axis], except: l.id); if let i = $0[axis].firstIndex(where: { $0.id == l.id }) { $0[axis][i].hotkey = hk } }
                            AppDelegate.shared?.registerHotkeys()
                        }
                        .frame(width: 150, height: 24)
                        Text(WindowSnapper.shared.problems[l.hotkey] ?? "Click, press the keys. ⌫ clears.").font(.system(size: 11))
                            .foregroundColor(WindowSnapper.shared.problems[l.hotkey] == nil ? c(Theme.muted) : .orange)
                    }
                    if l.kind == .area { Toggle("Snap when a window is dropped on its trigger areas", isOn: field(l.id, \.drag)) }
                    Toggle("Show in the menus", isOn: field(l.id, \.menu))
                }
                .tint(c(Theme.accent))
                HStack {
                    Button("Duplicate") { duplicate(l) }
                    Button("Delete") { remove(l.id) }
                }
            }
            .padding(20).frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    private func about(_ k: SnapLayout.Kind) -> String {
        switch k {
        case .area: ""
        case .center: "Moves the window to the middle of its display and keeps its size."
        case .restore: "Puts the window back where it was before it was first arranged, at its old size."
        case .nextDisplay: "Moves the window to the display on the right. A window in a layout takes the same layout there."
        case .previousDisplay: "Moves the window to the display on the left. A window in a layout takes the same layout there."
        }
    }

    private func grid(_ title: String, _ help: String, axis: SnapAxis, areas: [GridRect], single: Bool, dimmed: Bool = false, _ onChange: @escaping ([GridRect]) -> Void) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title).font(.system(size: 12, weight: .semibold))
            AreaGrid(axis: axis, areas: areas, single: single, onChange: onChange)
                .frame(width: axis == .landscape ? 250 : 128, height: axis == .landscape ? 156 : 206)
                .opacity(dimmed ? 0.4 : 1)
            Text(help).font(.system(size: 11)).foregroundColor(c(Theme.muted)).frame(width: 250, alignment: .leading).fixedSize(horizontal: false, vertical: true)
        }
    }

    // MARK: changes

    private func change(_ id: String, _ body: (inout SnapLayout) -> Void) {
        store.update { if let i = $0[axis].firstIndex(where: { $0.id == id }) { body(&$0[axis][i]) } }
    }
    private func field<T>(_ id: String, _ path: WritableKeyPath<SnapLayout, T>) -> Binding<T> {
        let now = store.layouts[axis].first { $0.id == id } ?? SnapLayout(name: "")
        return Binding(get: { (store.layouts[axis].first { $0.id == id } ?? now)[keyPath: path] }, set: { v in change(id) { $0[keyPath: path] = v } })
    }
    private func add(_ ls: [SnapLayout]) {
        store.update { $0[axis] += ls }
        selected = ls.first?.id
    }
    private func duplicate(_ l: SnapLayout) {
        var d = l
        d.id = UUID().uuidString
        d.name += " copy"
        d.hotkey = ""
        d.zones = []
        store.update { if let i = $0[axis].firstIndex(where: { $0.id == l.id }) { $0[axis].insert(d, at: i + 1) } }
        selected = d.id
    }
    private func remove(_ id: String) {
        let i = list.firstIndex { $0.id == id } ?? 0
        store.update { $0[axis].removeAll { $0.id == id } }
        selected = list.isEmpty ? nil : list[min(i, list.count - 1)].id
    }

    private func openFile() {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.json]
        guard p.runModal() == .OK, let u = p.url else { return }
        guard let d = try? Data(contentsOf: u), let l = SnapStore.decode(d) else { return Toast.shared.show("Not a window layouts file", u.lastPathComponent, ms: 4000) }
        guard SnapSetup.confirm("Use the layouts in “\(u.lastPathComponent)”?", "They replace your window layouts.", "Use Them") else { return }
        SnapSetup.use(l)
        selected = list.first?.id
    }
    private func saveFile() {
        let p = NSSavePanel()
        p.allowedContentTypes = [.json]
        p.nameFieldStringValue = "Window layouts.json"
        guard p.runModal() == .OK, let u = p.url else { return }
        do { try SnapStore.encode(store.layouts).write(to: u, options: .atomic) } catch { Toast.shared.show("Couldn't save the layouts", error.localizedDescription, ms: 5000) }
    }
}

/// A display as a grid: drag to pick an area (or add one), click an area to remove it.
struct AreaGrid: View {
    let axis: SnapAxis
    let areas: [GridRect]
    let single: Bool
    let onChange: ([GridRect]) -> Void
    @State private var dragging: GridRect?

    var body: some View {
        GeometryReader { g in
            let cw = g.size.width / CGFloat(axis.cols), ch = g.size.height / CGFloat(axis.rows)
            Canvas { ctx, size in
                let screen = Path(roundedRect: CGRect(origin: .zero, size: size).insetBy(dx: 0.5, dy: 0.5), cornerRadius: 6)
                ctx.fill(screen, with: .color(c(Theme.surface)))
                var lines = Path(), strong = Path()
                for i in 1..<axis.cols {
                    let x = (CGFloat(i) * cw).rounded() + 0.5
                    if i % (axis.cols / 4) == 0 { strong.move(to: CGPoint(x: x, y: 0)); strong.addLine(to: CGPoint(x: x, y: size.height)) }
                    else { lines.move(to: CGPoint(x: x, y: 0)); lines.addLine(to: CGPoint(x: x, y: size.height)) }
                }
                for i in 1..<axis.rows {
                    let y = (CGFloat(i) * ch).rounded() + 0.5
                    if i % (axis.rows / 4) == 0 { strong.move(to: CGPoint(x: 0, y: y)); strong.addLine(to: CGPoint(x: size.width, y: y)) }
                    else { lines.move(to: CGPoint(x: 0, y: y)); lines.addLine(to: CGPoint(x: size.width, y: y)) }
                }
                ctx.stroke(lines, with: .color(c(Theme.border).opacity(0.5)), lineWidth: 1)
                ctx.stroke(strong, with: .color(c(Theme.border)), lineWidth: 1)
                let shown = single && dragging != nil ? [] : areas
                for a in shown + (dragging.map { [$0] } ?? []) {
                    let r = CGRect(x: CGFloat(a.x) * cw, y: CGFloat(a.y) * ch, width: CGFloat(a.w) * cw, height: CGFloat(a.h) * ch).insetBy(dx: 1, dy: 1)
                    let p = Path(roundedRect: r, cornerRadius: min(4, min(r.width, r.height) / 3))
                    ctx.fill(p, with: .color(c(Theme.accent).opacity(a == dragging ? 0.45 : 0.3)))
                    ctx.stroke(p, with: .color(c(Theme.accent)), lineWidth: 1.5)
                }
                ctx.stroke(screen, with: .color(c(Theme.muted)), lineWidth: 1)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { d in
                dragging = Self.area(from: d.startLocation, to: d.location, cell: CGSize(width: cw, height: ch), axis)
            }.onEnded { d in
                let a = Self.area(from: d.startLocation, to: d.location, cell: CGSize(width: cw, height: ch), axis)
                dragging = nil
                let click = abs(d.translation.width) < 4 && abs(d.translation.height) < 4
                onChange(Self.result(areas, a, click: click, single: single))
            })
        }
        .accessibilityElement()
        .accessibilityLabel(single ? "Window area" : "Trigger areas")
        .accessibilityValue(areas.map { "columns \($0.x + 1) to \($0.x + $0.w), rows \($0.y + 1) to \($0.y + $0.h)" }.joined(separator: "; "))
    }

    static func area(from a: CGPoint, to b: CGPoint, cell: CGSize, _ axis: SnapAxis) -> GridRect {
        func at(_ p: CGPoint) -> GridRect {
            GridRect(min(max(Int(p.x / cell.width), 0), axis.cols - 1), min(max(Int(p.y / cell.height), 0), axis.rows - 1), 1, 1)
        }
        return at(a).union(at(b))
    }

    static func result(_ areas: [GridRect], _ a: GridRect, click: Bool, single: Bool) -> [GridRect] {
        if single { return click ? areas : [a] }   // a stray click must not shrink a layout to one cell
        if click, let i = areas.lastIndex(where: { a.x >= $0.x && a.x < $0.x + $0.w && a.y >= $0.y && a.y < $0.y + $0.h }) {
            var r = areas
            r.remove(at: i)
            return r
        }
        return areas.contains(a) ? areas : areas + [a]
    }
}

final class LayoutsWindow: NSObject, NSWindowDelegate {
    static var shared: LayoutsWindow?
    let window: NSWindow

    static func show() {
        if shared == nil { shared = LayoutsWindow() }
        activateApp()
        shared?.window.makeKeyAndOrderFront(nil)
    }

    private override init() {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 900, height: 640), styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: false)
        super.init()
        window.title = "Window Layouts"
        window.appearance = NSAppearance(named: .darkAqua)
        window.backgroundColor = Theme.bg
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.contentView = NSHostingView(rootView: LayoutsView())
        window.center()
        AppDelegate.shared?.windowOpened(window)
    }

    func windowWillClose(_ notification: Notification) {
        AppDelegate.shared?.suspendHotkeys(false)
        LayoutsWindow.shared = nil
    }
}
