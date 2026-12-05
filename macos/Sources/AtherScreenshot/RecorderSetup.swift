import AppKit
import SwiftUI

// First-time setup of a Boya Notra Neo on this Mac: get it ready, find it (and pick yours when several are around),
// connect, then prove it with a short test recording. The Mac remembers that one recorder; coworkers' Neos nearby are
// never touched. Reachable from the Meetings sidebar, the palette ("Collect recordings from Boya Notra Neo") and Settings.

private func col(_ n: NSColor) -> Color { Color(nsColor: n) }

@MainActor
final class RecorderSetupModel: ObservableObject {
    enum Step: Equatable {
        case prepare, searching, pick, connecting, test, done
        case problem(title: String, detail: String, privacy: Bool)
    }

    @Published var step: Step = .prepare
    @Published var found: [NeoFound] = []
    @Published var chosen: UUID?
    @Published var name = ""
    @Published var serial = ""
    @Published var takeID: UUID?

    private var link: NeoLink?
    private var work: Task<Void, Never>?

    func search() {
        work?.cancel()
        found = []
        step = .searching
        let l = link ?? NeoLink()
        link = l
        work = Task {
            do {
                let list = try await l.scan(seconds: 6) { [weak self] in self?.found = $0 }
                found = list
                chosen = list.first?.id
                if list.isEmpty {
                    step = .problem(title: "No Boya Notra Neo found",
                                    detail: "Check the list above, press the Record button once to wake it, and try again.", privacy: false)
                } else {
                    step = .pick
                }
            } catch NeoError.notAllowed {
                step = .problem(title: "Bluetooth isn't allowed", detail: "Allow Ather Screenshot in System Settings › Privacy & Security › Bluetooth, then try again.", privacy: true)
            } catch {
                step = .problem(title: "Bluetooth is off", detail: "Turn Bluetooth on in Control Center, then try again.", privacy: false)
            }
        }
    }

    func connect() {
        guard let id = chosen, let l = link else { return }
        work?.cancel()
        step = .connecting
        let wasCollecting = NeoCollector.shared.hasDevice && Settings.shared.bool("RecorderAutoCollect")
        NeoCollector.shared.stop(toast: false)  // one connection to a recorder at a time
        work = Task {
            do {
                try await l.connect(to: id, timeout: 20)
                name = l.name.isEmpty ? "Boya Notra Neo" : l.name
                serial = l.serial
                let started = Date()
                NeoCollector.shared.adopt(l)  // this Mac's recorder from now on, collecting through this connection
                link = nil
                step = .test
                takeID = await NeoCollector.shared.waitForTake(after: started, timeout: 600)
                if takeID != nil { step = .done }
            } catch {
                if wasCollecting { NeoCollector.shared.start(quiet: true) }  // the recorder set up before goes on as it was
                step = .problem(title: "Couldn't connect to it",
                                detail: "Close the Boya app on your phone (or turn the phone's Bluetooth off): the Neo talks to one device at a time. Then try again.", privacy: false)
            }
        }
    }

    func skipTest() { work?.cancel(); step = .done }

    func cancel() {
        work?.cancel()
        link?.disconnect()
        link = nil
    }
}

final class RecorderSetupWindow: NSObject, NSWindowDelegate {
    private static var shared: RecorderSetupWindow?
    let window: NSWindow
    let model: RecorderSetupModel

    @MainActor
    static func show() {
        let w = shared ?? RecorderSetupWindow()
        shared = w
        activateApp()
        w.window.makeKeyAndOrderFront(nil)
    }

    @MainActor
    override init() {
        model = RecorderSetupModel()
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 520, height: 500), styleMask: [.titled, .closable, .fullSizeContentView], backing: .buffered, defer: false)
        super.init()
        window.title = "Connect a voice recorder"
        window.titlebarAppearsTransparent = true
        window.appearance = NSAppearance(named: .darkAqua)
        window.backgroundColor = Theme.bg
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.contentView = NSHostingView(rootView: RecorderSetupView(m: model) { [weak self] in self?.window.close() })
        window.center()
        AppDelegate.shared?.windowOpened(window)
    }

    func windowWillClose(_ notification: Notification) {
        MainActor.assumeIsolated { model.cancel() }
        RecorderSetupWindow.shared = nil
    }
}

struct RecorderSetupView: View {
    @ObservedObject var m: RecorderSetupModel
    @ObservedObject var collector = NeoCollector.shared
    var close: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
            stepper.padding(.top, 14)
            Divider().overlay(col(Theme.border)).padding(.vertical, 18)
            content.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .padding(.horizontal, 30).padding(.top, 34).padding(.bottom, 24)
        .frame(width: 520, height: 500)
        .background(col(Theme.bg))
        .foregroundColor(col(Theme.text))
    }

    private var header: some View {
        HStack(spacing: 14) {
            ZStack {
                RoundedRectangle(cornerRadius: 12).fill(col(Theme.raised)).frame(width: 46, height: 46)
                Image(systemName: "record.circle").font(.system(size: 22, weight: .medium)).foregroundColor(col(Theme.accent))
            }
            VStack(alignment: .leading, spacing: 3) {
                Text("Connect your Boya Notra Neo").font(.system(size: 18, weight: .semibold))
                Text("Its recordings come to this Mac over Bluetooth and open in Meetings.").font(.system(size: 12.5)).foregroundColor(col(Theme.muted))
            }
        }
    }

    private var stepIndex: Int {
        switch m.step {
        case .prepare, .searching, .problem: 0
        case .pick, .connecting: 1
        case .test: 2
        case .done: 3
        }
    }

    private var stepper: some View {
        HStack(spacing: 8) {
            ForEach(Array(["Get ready", "Pick yours", "Test"].enumerated()), id: \.offset) { i, title in
                HStack(spacing: 6) {
                    ZStack {
                        Circle().fill(i < stepIndex ? col(Theme.accent) : i == stepIndex ? col(Theme.raised) : .clear).frame(width: 20, height: 20)
                        Circle().stroke(i <= stepIndex ? col(Theme.accent) : col(Theme.border), lineWidth: 1.5).frame(width: 20, height: 20)
                        if i < stepIndex { Image(systemName: "checkmark").font(.system(size: 10, weight: .bold)).foregroundColor(col(Theme.onAccent)) }
                        else { Text("\(i + 1)").font(.system(size: 10.5, weight: .semibold)).foregroundColor(i == stepIndex ? col(Theme.text) : col(Theme.muted)) }
                    }
                    Text(title).font(.system(size: 12, weight: i == stepIndex ? .semibold : .regular)).foregroundColor(i <= stepIndex ? col(Theme.text) : col(Theme.muted))
                }
                if i < 2 { Rectangle().fill(i < stepIndex ? col(Theme.accent) : col(Theme.border)).frame(height: 1.5).frame(maxWidth: .infinity) }
            }
        }
    }

    @ViewBuilder private var content: some View {
        switch m.step {
        case .prepare: prepare
        case .searching: searching
        case .pick: pick
        case .connecting: busy("Connecting…", "Keep the recorder near this Mac.")
        case .test: test
        case .done: done
        case let .problem(title, detail, privacy): problem(title, detail, privacy)
        }
    }

    private var checklist: some View {
        VStack(alignment: .leading, spacing: 11) {
            check("power", "Turn the recorder on and keep it near this Mac.")
            check("cable.connector.slash", "Unplug its USB cable: on USB it switches Bluetooth off.")
            check("iphone.slash", "Close the Boya app on your phone, or turn the phone's Bluetooth off. The Neo talks to one device at a time.")
        }
    }

    private func check(_ icon: String, _ text: String) -> some View {
        HStack(alignment: .top, spacing: 11) {
            Image(systemName: icon).font(.system(size: 13)).foregroundColor(col(Theme.accent)).frame(width: 18)
            Text(text).font(.system(size: 13)).foregroundColor(col(Theme.textDim)).fixedSize(horizontal: false, vertical: true)
        }
    }

    private var prepare: some View {
        VStack(alignment: .leading, spacing: 18) {
            checklist
            Spacer()
            HStack {
                Text("The first time, macOS asks to let Ather Screenshot use Bluetooth.").font(.system(size: 11.5)).foregroundColor(col(Theme.muted))
                Spacer()
                Button("Find my recorder") { m.search() }.buttonStyle(AccentButton()).keyboardShortcut(.defaultAction)
            }
        }
    }

    private var searching: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 10) {
                ProgressView().controlSize(.small)
                Text(m.found.isEmpty ? "Looking for Boya Notra Neo recorders…" : "Found \(m.found.count). Still looking…").font(.system(size: 13, weight: .medium))
            }
            foundList(selectable: false)
            Spacer()
        }
    }

    private var pick: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(m.found.count == 1 ? "Found your recorder." : "Found \(m.found.count) recorders. Which one is yours?").font(.system(size: 14, weight: .semibold))
            if m.found.count > 1 {
                Text("The closest is at the top. Not sure? Hold yours right next to this Mac and scan again.").font(.system(size: 12)).foregroundColor(col(Theme.muted))
            }
            foundList(selectable: true)
            Spacer()
            HStack {
                Button("Scan again") { m.search() }.buttonStyle(QuietButton())
                Spacer()
                Button("Use this recorder") { m.connect() }.buttonStyle(AccentButton()).keyboardShortcut(.defaultAction).disabled(m.chosen == nil)
            }
        }
    }

    private func foundList(selectable: Bool) -> some View {
        ScrollView {
            VStack(spacing: 6) {
                ForEach(Array(m.found.enumerated()), id: \.element.id) { i, f in
                    let on = selectable && m.chosen == f.id
                    HStack(spacing: 12) {
                        Image(systemName: on ? "largecircle.fill.circle" : "circle").foregroundColor(on ? col(Theme.accent) : col(Theme.muted)).opacity(selectable ? 1 : 0)
                        VStack(alignment: .leading, spacing: 2) {
                            HStack(spacing: 6) {
                                Text("Boya Notra Neo").font(.system(size: 13, weight: .semibold))
                                if i == 0 && m.found.count > 1 {
                                    Text("Closest").font(.system(size: 10, weight: .semibold)).padding(.horizontal, 6).padding(.vertical, 2)
                                        .foregroundColor(col(Theme.onAccent)).background(Capsule().fill(col(Theme.accent)))
                                }
                            }
                            Text(distance(f)).font(.system(size: 11)).foregroundColor(col(Theme.muted))
                        }
                        Spacer()
                        SignalBars(bars: f.bars)
                    }
                    .padding(.horizontal, 12).padding(.vertical, 10)
                    .background(RoundedRectangle(cornerRadius: 9).fill(on ? col(Theme.selected) : col(Theme.surface)))
                    .overlay(RoundedRectangle(cornerRadius: 9).stroke(on ? col(Theme.accent).opacity(0.6) : col(Theme.border), lineWidth: 1))
                    .contentShape(Rectangle())
                    .onTapGesture { if selectable { m.chosen = f.id } }
                    .onTapGesture(count: 2) { if selectable { m.chosen = f.id; m.connect() } }
                }
            }
        }
        .frame(maxHeight: 190)
    }

    private func distance(_ f: NeoFound) -> String {
        switch f.bars {
        case 4: "Right next to this Mac"
        case 3: "Close by"
        case 2: "In the room"
        default: "Far away"
        }
    }

    private func busy(_ title: String, _ detail: String) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) { ProgressView().controlSize(.small); Text(title).font(.system(size: 14, weight: .semibold)) }
            Text(detail).font(.system(size: 12.5)).foregroundColor(col(Theme.muted))
            Spacer()
        }
    }

    private var connectedLine: some View {
        HStack(spacing: 10) {
            Image(systemName: "checkmark.circle.fill").foregroundColor(col(Theme.accent))
            Text("Connected to \(m.name)").font(.system(size: 13.5, weight: .semibold))
            if !m.serial.isEmpty { Text("· \(m.serial)").font(.system(size: 12).monospaced()).foregroundColor(col(Theme.muted)) }
        }
    }

    private var test: some View {
        VStack(alignment: .leading, spacing: 16) {
            connectedLine
            Text("Now make a short test recording on it:").font(.system(size: 13.5, weight: .semibold))
            VStack(alignment: .leading, spacing: 10) {
                numbered(1, "Hold the Record button until it vibrates once.")
                numbered(2, "Say a few words.")
                numbered(3, "Hold the Record button until it vibrates twice.")
            }
            HStack(spacing: 10) {
                if case let .receiving(got, of) = collector.phase {
                    ProgressView(value: Double(got), total: Double(max(of, 1))).tint(col(Theme.accent)).frame(width: 160)
                    Text("Receiving it…").font(.system(size: 12.5))
                } else {
                    ProgressView().controlSize(.small)
                    Text("Waiting for the recording…").font(.system(size: 12.5)).foregroundColor(col(Theme.muted))
                }
            }
            .padding(.top, 4)
            Spacer()
            HStack {
                Text("Serial number on the back should match, if you want to be sure it's yours.").font(.system(size: 11)).foregroundColor(col(Theme.muted))
                Spacer()
                Button("Skip the test") { m.skipTest() }.buttonStyle(QuietButton())
            }
        }
    }

    private func numbered(_ n: Int, _ text: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Text("\(n)").font(.system(size: 11, weight: .bold)).frame(width: 20, height: 20)
                .background(Circle().fill(col(Theme.raised))).foregroundColor(col(Theme.accent))
            Text(text).font(.system(size: 13)).foregroundColor(col(Theme.textDim))
        }
    }

    private var done: some View {
        VStack(alignment: .leading, spacing: 14) {
            connectedLine
            Text(m.takeID != nil ? "It works: your test recording is in Meetings." : "You're set up.").font(.system(size: 16, weight: .semibold))
            VStack(alignment: .leading, spacing: 9) {
                check("arrow.down.circle", "While Ather Screenshot is running, each recording you stop on the Neo lands in Meetings, transcribed on this Mac.")
                check("hand.raised", "Want the Boya app back? Pause the recorder in the Meetings sidebar.")
                check("lock", "Only this recorder: other Neos nearby are left alone.")
            }
            Spacer()
            HStack {
                Spacer()
                if let id = m.takeID {
                    Button("Open the recording") { MeetingsWindow.show(select: id); close() }.buttonStyle(QuietButton())
                }
                Button("Done") { MeetingsWindow.show(); close() }.buttonStyle(AccentButton()).keyboardShortcut(.defaultAction)
            }
        }
    }

    private func problem(_ title: String, _ detail: String, _ privacy: Bool) -> some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 10) {
                Image(systemName: "exclamationmark.triangle.fill").foregroundColor(.orange)
                Text(title).font(.system(size: 14, weight: .semibold))
            }
            Text(detail).font(.system(size: 12.5)).foregroundColor(col(Theme.muted)).fixedSize(horizontal: false, vertical: true)
            if !privacy { checklist.padding(.top, 4) }
            Spacer()
            HStack {
                if privacy { Button("Open Privacy Settings") { NeoCollector.openBluetoothPrivacy() }.buttonStyle(QuietButton()) }
                Spacer()
                Button("Try again") { m.search() }.buttonStyle(AccentButton()).keyboardShortcut(.defaultAction)
            }
        }
    }
}

struct SignalBars: View {
    let bars: Int
    var body: some View {
        HStack(alignment: .bottom, spacing: 2) {
            ForEach(0..<4, id: \.self) { i in
                RoundedRectangle(cornerRadius: 1).fill(i < bars ? col(Theme.accent) : col(Theme.border)).frame(width: 4, height: CGFloat(5 + i * 3))
            }
        }
        .accessibilityLabel("Signal \(bars) of 4")
    }
}

// MARK: - The recorder card in the Meetings sidebar

struct RecorderCard: View {
    @ObservedObject var c = NeoCollector.shared

    var body: some View {
        if !c.hasDevice {
            Button { RecorderSetupWindow.show() } label: {
                Label("Connect a voice recorder…", systemImage: "record.circle").frame(maxWidth: .infinity, alignment: .leading)
            }
            .buttonStyle(.plain).foregroundColor(col(Theme.textDim)).padding(.horizontal, 12).padding(.vertical, 10)
        } else {
            HStack(spacing: 10) {
                ZStack {
                    Circle().fill(dotColor.opacity(0.18)).frame(width: 26, height: 26)
                    Image(systemName: icon).font(.system(size: 12, weight: .semibold)).foregroundColor(dotColor)
                }
                VStack(alignment: .leading, spacing: 2) {
                    Text("Boya Notra Neo").font(.system(size: 12.5, weight: .semibold)).foregroundColor(col(Theme.text))
                    Text(c.statusText).font(.system(size: 11)).foregroundColor(col(Theme.muted)).lineLimit(2)
                }
                Spacer(minLength: 4)
                Toggle("", isOn: Binding(get: { c.running }, set: { $0 ? c.start() : c.stop() }))
                    .toggleStyle(.switch).controlSize(.mini).labelsHidden().tint(col(Theme.accent))
                    .help(c.running ? "Pause: let go of the recorder so the Boya app can use it" : "Collect new recordings")
                Menu {
                    if c.recordingSince == nil {
                        Button("Start recording on the recorder") { c.startRecording() }
                    } else {
                        Button("Stop recording on the recorder") { Task { await c.stopRecording() } }
                    }
                    Button("Check for a new recording now") { c.checkNow() }
                    Button(c.running ? "Pause (let the Boya app use it)" : "Resume collecting") { c.running ? c.stop() : c.start() }
                    Divider()
                    Menu("Microphone level") {
                        ForEach(NeoCollector.gainSteps, id: \.db) { step in
                            Button((c.wantedGain == step.db ? "✓ " : "") + step.label) { c.setMicGain(step.db) }
                        }
                        Divider()
                        Button((c.wantedGain == 0 ? "✓ " : "") + "As set on the recorder") { c.setMicGain(0) }
                    }
                    if !c.deviceSerial.isEmpty { Text("Serial \(c.deviceSerial)") }
                    if !c.deviceInfo.isEmpty { Text(c.deviceInfo) }
                    Button("Save the recorder's settings (for troubleshooting)") {
                        c.logSettings("saved from the menu")
                        Toast.shared.show("Recorder settings saved", NeoCollector.settingsLog.path)
                    }
                    Button("Set up a different recorder…") { c.forget(); RecorderSetupWindow.show() }
                    Button("Forget this recorder") { c.forget() }
                } label: { Image(systemName: "ellipsis.circle").foregroundColor(col(Theme.muted)) }
                    .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            }
            .padding(.horizontal, 12).padding(.vertical, 10)
        }
    }

    private var icon: String {
        switch c.phase {
        case .receiving: "arrow.down"
        case .waiting: "checkmark"
        case .off: "pause.fill"
        case .connecting: "dot.radiowaves.left.and.right"
        default: "exclamationmark"
        }
    }

    private var dotColor: Color {
        switch c.phase {
        case .waiting, .receiving: col(Theme.accent)
        case .off, .connecting: col(Theme.muted)
        case .away: .orange
        case .blocked: .red
        }
    }
}

// MARK: - Settings › Meetings: the voice recorder row

struct RecorderSettingsRow: View {
    @ObservedObject var c = NeoCollector.shared
    @State private var clean = Settings.shared.bool("RecorderCleanSound")

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            row
            if c.hasDevice {
                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Microphone level")
                        Text(c.micGain.map { "The recorder is at \($0) dB. Lower it if your voice sounds crunchy or clipped." + (c.deviceInfo.isEmpty ? "" : " (\(c.deviceInfo))") }
                             ?? "Lower it if your voice sounds crunchy or clipped. Applied when the recorder is connected.")
                            .font(.system(size: 11)).foregroundColor(col(Theme.muted)).fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer()
                    Picker("", selection: Binding(get: { c.wantedGain }, set: { c.setMicGain($0) })) {
                        Text("As set on the recorder").tag(0)
                        ForEach(NeoCollector.gainSteps, id: \.db) { Text($0.db == 24 ? "Standard (24 dB)" : "Lower (18 dB)").tag($0.db) }
                    }
                    .labelsHidden().fixedSize()
                }
                if let nr = c.noiseReduction {
                    Toggle(isOn: Binding(get: { nr }, set: { c.setNoiseReduction($0) })) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("Recorder's own noise reduction")
                            Text("Usually better off: Clean up the sound removes noise more carefully afterwards, and can't bring back what the recorder already removed.")
                                .font(.system(size: 11)).foregroundColor(col(Theme.muted)).fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    .toggleStyle(.switch).tint(col(Theme.accent))
                }
                Toggle(isOn: Binding(get: { clean }, set: { clean = $0; Settings.shared.set("RecorderCleanSound", $0) })) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Clean up the sound of new recordings")
                        Text("Removes background noise and evens out levels on this Mac. The original is kept: Clean up › Use the original sound.")
                            .font(.system(size: 11)).foregroundColor(col(Theme.muted)).fixedSize(horizontal: false, vertical: true)
                    }
                }
                .toggleStyle(.switch).tint(col(Theme.accent))
            }
        }
    }

    private var row: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text("Voice recorder (Boya Notra Neo)")
                Text(c.hasDevice ? (c.deviceSerial.isEmpty ? c.statusText : "\(c.deviceSerial) · \(c.statusText)")
                                 : "Bring its recordings into Meetings over Bluetooth, transcribed on this Mac.")
                    .font(.system(size: 11)).foregroundColor(col(Theme.muted))
            }
            Spacer()
            if c.hasDevice {
                Toggle("Collect", isOn: Binding(get: { c.running }, set: { $0 ? c.start() : c.stop() })).toggleStyle(.switch).tint(col(Theme.accent))
                Button("Forget") { c.forget() }
            } else {
                Button("Connect…") { RecorderSetupWindow.show() }
            }
        }
    }
}
