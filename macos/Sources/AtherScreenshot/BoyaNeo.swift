import AppKit
import CoreBluetooth
import CryptoKit
import Foundation
import zlib

// Boya Notra Neo voice recorder: collect its recordings over Bluetooth LE into Meetings.
//
// The Neo's USB-C port carries only a USB audio device (mic + speaker), never files, so Bluetooth is the only way in
// besides the vendor app. The protocol below was reimplemented from public interoperability notes
// (github.com/steelburn/geeny, research/PROTOCOL.md); no vendor or third-party code is included.
//
// What the device allows: it offers only the newest recording it considers unsynced, there's no file list, and it
// may offer the same recording again later. So collecting means: stay connected, poll for a pending file, pull it,
// and skip any whose checksum was already collected.

// MARK: - Wire format (pure, unit-tested)

enum NeoWire {
    static let service = CBUUID(string: "D8528400-66F0-40FF-8F3D-BC7A9853E04A")
    static let writeChar = CBUUID(string: "D8528401-66F0-40FF-8F3D-BC7A9853E04A")
    static let notifyChar = CBUUID(string: "D8528402-66F0-40FF-8F3D-BC7A9853E04A")
    static let deviceName = "boya notra neo"

    static let appNode: [UInt8] = [0x01, 0x01, 0x1D, 0x00]
    static let devNode: [UInt8] = [0x01, 0x02, 0x25, 0x00]
    static let broadcast: [UInt8] = [0, 0, 0, 0]

    static let flagStatus: UInt8 = 0x10   // command / ack
    static let flagData: UInt8 = 0x11     // device's data response
    static let flagRequest: UInt8 = 0x12  // heartbeat

    static let chHeartbeat: UInt16 = 0x0000
    static let chInfo: UInt16 = 0x0015
    static let chSerial: UInt16 = 0x0017
    static let chName: UInt16 = 0x0018
    static let chSettings: UInt16 = 0x001E  // writes: attr | len | value | crc16
    static let chStatus: UInt16 = 0x0021    // reads: the device's own settings and status, as attr | len | value…
    static let chFile: UInt16 = 0x8007

    static let attrBattery: UInt8 = 0x01
    static let attrMicGain: UInt8 = 0x04    // dB: 24 as shipped, 18 the vendor app's lower step (both verified on hardware)
    static let attrNoiseReduction: UInt8 = 0x05  // the recorder's own noise reduction: 1 on, 0 off
    static let attrStorage: UInt8 = 0x15    // total KB u32, free KB u32, 2 reserved
    static let attrRecord: UInt8 = 0x16     // 2 starts a recording (red light), 0 stops it; confirmed from this app on a real Neo (2026-12-05)

    /// (total, free) in KB from the storage attribute.
    static func storage(_ v: [UInt8]?) -> (totalKB: Int, freeKB: Int)? {
        guard let v, v.count >= 8 else { return nil }
        let total = Int(u32(v, 0)), free = Int(u32(v, 4))
        return total > 0 && free <= total ? (total, free) : nil
    }

    struct Frame: Equatable {
        var flags: UInt8
        var msgID: UInt16
        var src: [UInt8]
        var dst: [UInt8]
        var channel: UInt16
        var payload: [UInt8]
    }

    /// 0x55 | flags | len u16 | msgID u16 | src 4 | dst 4 | channel u16 | payload | 8-bit sum of everything before.
    static func encode(_ f: Frame) -> [UInt8] {
        var b: [UInt8] = [0x55, f.flags]
        b += le16(UInt16(f.payload.count)) + le16(f.msgID) + f.src + f.dst + le16(f.channel) + f.payload
        b.append(sum8(b))
        return b
    }

    static func decode(_ b: [UInt8]) -> Frame? {
        guard b.count >= 17, b[0] == 0x55 else { return nil }
        let len = Int(u16(b, 2))
        guard b.count >= 17 + len, sum8(b[0..<(16 + len)]) == b[16 + len] else { return nil }
        return Frame(flags: b[1], msgID: u16(b, 4), src: Array(b[6..<10]), dst: Array(b[10..<14]), channel: u16(b, 14),
                     payload: Array(b[16..<(16 + len)]))
    }

    /// Notifications may split or join frames: resync on 0x55 and accept only frames whose length and sum check out.
    struct Assembler {
        var buf: [UInt8] = []
        mutating func feed(_ chunk: [UInt8]) -> [Frame] {
            buf += chunk
            var out: [Frame] = []
            while true {
                guard let i = buf.firstIndex(of: 0x55) else { buf.removeAll(); return out }
                if i > 0 { buf.removeFirst(i) }
                guard buf.count >= 17 else { return out }
                let total = 17 + Int(u16(buf, 2))
                guard buf.count >= total else { return out }
                if let f = decode(Array(buf[0..<total])) { out.append(f); buf.removeFirst(total) } else { buf.removeFirst() }
            }
        }
    }

    /// A settings write: the attribute as attr | len | value, then its CRC-16.
    static func settingPayload(_ attr: UInt8, _ value: [UInt8]) -> [UInt8] {
        let tlv = [attr, UInt8(value.count)] + value
        return tlv + le16(crc16(tlv))
    }

    /// attr | len | value, repeated; stops at the first entry that runs past the end.
    static func parseTLV(_ b: [UInt8]) -> [UInt8: [UInt8]] {
        var out: [UInt8: [UInt8]] = [:]
        var i = 0
        while i + 2 <= b.count {
            let n = Int(b[i + 1])
            guard i + 2 + n <= b.count else { break }
            out[b[i]] = Array(b[(i + 2)..<(i + 2 + n)])
            i += 2 + n
        }
        return out
    }

    /// The keep-alive. Its msg id and in-payload counter are separate sequences; anything else freezes the command channel.
    static func heartbeat(index: Int) -> [UInt8] {
        let id = UInt16(truncatingIfNeeded: 0x0015 + index)
        let counter = UInt16(truncatingIfNeeded: 0xFC15 + 0x18 * index)
        let payload: [UInt8] = [0x00, 0x60, 0x09, 0x00, 0x02, 0x0A] + le16(counter) + [0, 0, 0, 0, 0x2C]
        return encode(Frame(flags: flagRequest, msgID: id, src: appNode, dst: broadcast, channel: chHeartbeat, payload: payload))
    }

    /// Payload of a file-channel frame: aa | crc32(body) | body | crc16(aa…body).
    static func filePayload(_ body: [UInt8]) -> [UInt8] {
        let crc = UInt32(body.withUnsafeBufferPointer { zlib.crc32(0, $0.baseAddress, uInt($0.count)) })
        let framed: [UInt8] = [0xAA] + le32(crc) + body
        return framed + le16(crc16(framed))
    }

    /// (kind, body) of a file-channel payload, or nil.
    static func parseFile(_ p: [UInt8]) -> (kind: UInt8, body: [UInt8])? {
        guard p.count >= 10, p[0] == 0xAA else { return nil }
        let len = Int(u16(p, 6))
        guard len > 0, p.count >= 8 + len else { return nil }
        return (p[5], Array(p[8..<(8 + len)]))
    }

    /// CRC-16/ARC (reflected 0x8005, init 0), little-endian on the wire.
    static func crc16<C: Collection>(_ data: C) -> UInt16 where C.Element == UInt8 {
        var c: UInt16 = 0
        for byte in data {
            c ^= UInt16(byte)
            for _ in 0..<8 { c = (c & 1) != 0 ? (c >> 1) ^ 0xA001 : c >> 1 }
        }
        return c
    }

    static func sum8<C: Collection>(_ data: C) -> UInt8 where C.Element == UInt8 { data.reduce(0) { $0 &+ $1 } }
    static func le16(_ v: UInt16) -> [UInt8] { [UInt8(v & 0xFF), UInt8(v >> 8)] }
    static func le32(_ v: UInt32) -> [UInt8] { (0..<4).map { UInt8((v >> (8 * $0)) & 0xFF) } }
    static func u16(_ b: [UInt8], _ i: Int) -> UInt16 { UInt16(b[i]) | UInt16(b[i + 1]) << 8 }
    static func u32(_ b: [UInt8], _ i: Int) -> UInt32 { (0..<4).reduce(UInt32(0)) { $0 | UInt32(b[i + $1]) << (8 * $1) } }
}

// MARK: - Bluetooth link

enum NeoError: LocalizedError {
    case bluetoothOff, notAllowed, notFound, disconnected, noPending, incomplete(Int, Int)
    var errorDescription: String? {
        switch self {
        case .bluetoothOff: "Bluetooth is off on this Mac."
        case .notAllowed: "Ather Screenshot isn't allowed to use Bluetooth. Turn it on in System Settings › Privacy & Security › Bluetooth."
        case .notFound: "Your Boya Notra Neo isn't nearby, or another device is connected to it."
        case .disconnected: "The recorder disconnected."
        case .noPending: "The recorder has no new recording to hand over."
        case let .incomplete(got, of): "The transfer stopped at \(got) of \(of) bytes."
        }
    }
}

struct NeoTake {
    var data: Data
    var md5: String
    var verified: Bool  // matches the checksum the device announced
}

/// A recorder seen while scanning. `id` is this Mac's identifier for it (CoreBluetooth), stable on this Mac.
struct NeoFound: Identifiable, Equatable {
    let id: UUID
    var rssi: Int
    /// 0–4 bars from the signal strength: the recorder in your hand is the one with the most.
    var bars: Int { rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : rssi >= -90 ? 1 : 0 }
}

@MainActor
final class NeoLink: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var writeChar: CBCharacteristic?
    private var assembler = NeoWire.Assembler()
    private var seq: [UInt16: UInt16] = [:]
    private var beats = 0
    private var beatTimer: Timer?

    private var stateWaiters: [(CBManagerState) -> Void] = []
    private var connectCont: CheckedContinuation<Void, Error>?
    private var connectTarget: UUID?                     // nil: the first Neo found
    private var seen: [UUID: (CBPeripheral, Int)] = [:]  // while scanning
    private var onSeen: (([NeoFound]) -> Void)?
    private var inbox: [NeoWire.Frame] = []
    private var waiter: (token: UUID, match: (NeoWire.Frame) -> Bool, cont: CheckedContinuation<NeoWire.Frame?, Never>)?

    var onDisconnect: (() -> Void)?
    private(set) var name = ""
    private(set) var serial = ""
    var isConnected: Bool { writeChar != nil }
    var deviceID: UUID? { peripheral?.identifier }

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main, options: [CBCentralManagerOptionShowPowerAlertKey: false])
    }

    // MARK: Bluetooth state

    /// Waits for CoreBluetooth to settle (this is when macOS asks for permission the first time).
    func ready() async throws {
        if central.state == .unknown || central.state == .resetting {
            _ = await withCheckedContinuation { (c: CheckedContinuation<CBManagerState, Never>) in stateWaiters.append { c.resume(returning: $0) } }
        }
        switch central.state {
        case .poweredOn: return
        case .unauthorized: throw NeoError.notAllowed
        default: throw NeoError.bluetoothOff
        }
    }

    // MARK: scanning

    /// Every Neo in range, strongest signal first. `update` gets the list as it grows.
    func scan(seconds: TimeInterval, update: (([NeoFound]) -> Void)? = nil) async throws -> [NeoFound] {
        try await ready()
        seen.removeAll()
        onSeen = update
        central.scanForPeripherals(withServices: nil, options: [CBCentralManagerScanOptionAllowDuplicatesKey: true])
        try? await Task.sleep(for: .seconds(seconds))
        central.stopScan()
        onSeen = nil
        return foundList
    }

    private var foundList: [NeoFound] { seen.map { NeoFound(id: $0.key, rssi: $0.value.1) }.sorted { $0.rssi > $1.rssi } }

    // MARK: connecting

    /// Connects to the recorder with this Mac's identifier `id`, or the first Neo found when nil, then starts the keep-alive.
    func connect(to id: UUID? = nil, timeout: TimeInterval = 20) async throws {
        try await ready()
        try await withCheckedThrowingContinuation { (c: CheckedContinuation<Void, Error>) in
            connectCont = c
            connectTarget = id
            if let id, let p = seen[id]?.0 ?? central.retrievePeripherals(withIdentifiers: [id]).first {
                attach(p)  // a known recorder: connect directly; it completes when the recorder is in range
            } else {
                central.scanForPeripherals(withServices: nil, options: nil)
            }
            DispatchQueue.main.asyncAfter(deadline: .now() + timeout) { [weak self] in
                guard let self, let c = self.connectCont else { return }
                self.connectCont = nil
                self.central.stopScan()
                if let p = self.peripheral { self.central.cancelPeripheralConnection(p) }
                self.peripheral = nil
                c.resume(throwing: NeoError.notFound)
            }
        }
        beats = 0
        try await heartbeat()
        try await Task.sleep(for: .milliseconds(400))
        try await heartbeat()
        beatTimer?.invalidate()
        beatTimer = Timer.scheduledTimer(withTimeInterval: 4, repeats: true) { [weak self] _ in
            Task { @MainActor in try? await self?.heartbeat() }
        }
        func text(_ b: [UInt8]?) -> String { b.flatMap { String(bytes: $0, encoding: .ascii) }?.trimmingCharacters(in: .controlCharacters.union(.whitespaces)) ?? "" }
        name = text(await readAttr(NeoWire.chName))
        serial = text(await readAttr(NeoWire.chSerial))
    }

    private func attach(_ p: CBPeripheral) {
        central.stopScan()
        peripheral = p
        p.delegate = self
        central.connect(p)
    }

    func disconnect() {
        beatTimer?.invalidate(); beatTimer = nil
        central.stopScan()
        if let p = peripheral { central.cancelPeripheralConnection(p) }
        teardown()
    }

    private func teardown() {
        writeChar = nil
        peripheral = nil
        inbox.removeAll()
        assembler = NeoWire.Assembler()
        if let w = waiter { waiter = nil; w.cont.resume(returning: nil) }
    }

    // MARK: talking

    private func send(_ bytes: [UInt8]) async throws {
        guard let p = peripheral, let ch = writeChar else { throw NeoError.disconnected }
        p.writeValue(Data(bytes), for: ch, type: .withoutResponse)
    }

    private func command(_ flags: UInt8, _ channel: UInt16, _ payload: [UInt8]) async throws {
        let id = (seq[channel] ?? 0) &+ 1
        seq[channel] = id
        try await send(NeoWire.encode(.init(flags: flags, msgID: id, src: NeoWire.appNode, dst: NeoWire.devNode, channel: channel, payload: payload)))
    }

    private func heartbeat() async throws {
        try await send(NeoWire.heartbeat(index: beats))
        beats += 1
    }

    /// The next frame that matches, from frames already received or arriving within the timeout.
    private func next(timeout: TimeInterval, _ match: @escaping (NeoWire.Frame) -> Bool) async -> NeoWire.Frame? {
        if let i = inbox.firstIndex(where: match) { return inbox.remove(at: i) }
        guard isConnected else { return nil }
        let token = UUID()
        return await withCheckedContinuation { c in
            waiter = (token, match, c)
            DispatchQueue.main.asyncAfter(deadline: .now() + timeout) { [weak self] in
                guard let self, let w = self.waiter, w.token == token else { return }
                self.waiter = nil
                w.cont.resume(returning: nil)
            }
        }
    }

    private func received(_ f: NeoWire.Frame) {
        if let w = waiter, w.match(f) { waiter = nil; w.cont.resume(returning: f); return }
        guard f.channel != NeoWire.chHeartbeat else { return }  // telemetry nobody asked for
        inbox.append(f)
        if inbox.count > 64 { inbox.removeFirst(inbox.count - 64) }
    }

    /// `00 00 00` on a channel; the reply is `00 <value> <crc16>`.
    func readAttr(_ channel: UInt16) async -> [UInt8]? {
        inbox.removeAll { $0.channel == channel && $0.flags == NeoWire.flagData }  // a late reply to an earlier read isn't this answer
        try? await command(NeoWire.flagStatus, channel, [0, 0, 0])
        guard let f = await next(timeout: 3, { $0.channel == channel && $0.flags == NeoWire.flagData }) else { return nil }
        var body = f.payload.count >= 2 ? Array(f.payload.dropLast(2)) : []
        if body.first == 0 { body.removeFirst() }
        return body
    }

    // MARK: settings

    /// The device's settings and status (battery, mic gain…): the status attribute, and the info reply as a fallback.
    func readStatus() async -> [UInt8: [UInt8]] {
        var out = NeoWire.parseTLV(await readAttr(NeoWire.chStatus) ?? [])
        if out[NeoWire.attrMicGain] == nil {
            inbox.removeAll { $0.channel == NeoWire.chInfo }
            try? await command(NeoWire.flagStatus, NeoWire.chInfo, [])
            if let f = await next(timeout: 3, { $0.channel == NeoWire.chInfo && !$0.payload.isEmpty }) {
                out.merge(NeoWire.parseTLV(Array(f.payload.dropLast(2)))) { a, _ in a }
            }
        }
        return out
    }

    /// Everything the recorder tells about itself, raw, for finding settings nobody has mapped yet: the reply on each
    /// readable channel, plus the info reply.
    func readEverything() async -> [UInt16: [UInt8]] {
        var out: [UInt16: [UInt8]] = [:]
        for ch: UInt16 in [0x0001, 0x0010, NeoWire.chStatus, 0x0022] {  // never the settings channel: a read there looks like a write
            if let v = await readAttr(ch) { out[ch] = v }
        }
        try? await command(NeoWire.flagStatus, NeoWire.chInfo, [])
        if let f = await next(timeout: 3, { $0.channel == NeoWire.chInfo && !$0.payload.isEmpty }) { out[NeoWire.chInfo] = Array(f.payload.dropLast(2)) }
        return out
    }

    /// Whether the recorder is recording right now (by its button, the Boya app or this Mac), from its status table;
    /// nil when it didn't answer. Asking for files while it records would end the recording, so nil counts as yes.
    func isRecording() async -> Bool? {
        guard let v = await readStatus()[NeoWire.attrRecord]?.first else { return nil }
        return v != 0
    }

    func setAttr(_ attr: UInt8, _ value: [UInt8]) async throws {
        try await command(NeoWire.flagStatus, NeoWire.chSettings, NeoWire.settingPayload(attr, value))
    }

    // MARK: files

    private func fileSend(_ body: [UInt8]) async throws { try await command(NeoWire.flagStatus, NeoWire.chFile, NeoWire.filePayload(body)) }

    private func fileReply(kind: UInt8, timeout: TimeInterval) async -> [UInt8]? {
        let f = await next(timeout: timeout) { f in
            f.channel == NeoWire.chFile && f.flags == NeoWire.flagData && NeoWire.parseFile(f.payload)?.kind == kind
        }
        return f.flatMap { NeoWire.parseFile($0.payload)?.body }
    }

    /// The pending recording's key, or nil when the device has nothing to hand over.
    func pendingKey() async throws -> UInt32? {
        try await fileSend([0x86, 0x02, 0x00, 0xE7, 0x03])
        guard let body = await fileReply(kind: 0x86, timeout: 3), body.count >= 4 else {
            if !isConnected { throw NeoError.disconnected }
            return nil
        }
        return NeoWire.u32(body, 0)
    }

    /// Announced metadata of the pending file: (md5 hex, size).
    func open(_ key: UInt32) async throws -> (md5: String, size: Int) {
        try await fileSend([0x81, 0x04, 0x00] + NeoWire.le32(key))
        guard let meta = await fileReply(kind: 0x81, timeout: 5), meta.count >= 24 else { return ("", 0) }
        return (meta[0..<16].map { String(format: "%02x", $0) }.joined(), Int(NeoWire.u32(meta, 16)))
    }

    /// One request; the device streams every chunk, then a 0x84 "done". Chunks are placed by offset.
    func pull(_ key: UInt32, size: Int, progress: ((Int) -> Void)? = nil) async throws -> Data {
        var data = [UInt8]()
        var ahead: [Int: [UInt8]] = [:]
        try await fileSend([0x82, 0x08, 0x00] + NeoWire.le32(key) + NeoWire.le32(0))
        var idle = 0
        loop: while true {
            guard let f = await next(timeout: 6, { $0.channel == NeoWire.chFile && $0.flags == NeoWire.flagData }) else {
                if !isConnected { throw NeoError.disconnected }
                idle += 1
                if (size > 0 && data.count >= size) || idle >= 3 { break }
                continue
            }
            guard let (kind, body) = NeoWire.parseFile(f.payload) else { continue }
            switch kind {
            case 0x82 where body.count >= 10:
                let off = Int(NeoWire.u32(body, 4)), len = Int(NeoWire.u16(body, 8))
                let chunk = Array(body[10..<min(body.count, 10 + len)])
                if off == data.count {
                    data += chunk
                    while let more = ahead.removeValue(forKey: data.count) { data += more }
                } else if off > data.count {
                    ahead[off] = ahead[off] ?? chunk
                }
                progress?(data.count)
            case 0x84: break loop
            default: continue
            }
        }
        try? await fileSend([0x85, 0x04, 0x00] + NeoWire.le32(key))
        if size > 0, data.count < size { throw NeoError.incomplete(data.count, size) }
        return Data(size > 0 ? Array(data.prefix(size)) : data)
    }

    // MARK: CBCentralManagerDelegate

    nonisolated func centralManagerDidUpdateState(_ c: CBCentralManager) {
        MainActor.assumeIsolated {
            let s = c.state
            let w = stateWaiters; stateWaiters.removeAll()
            w.forEach { $0(s) }
            if s != .poweredOn, isConnected { teardown(); onDisconnect?() }
        }
    }

    nonisolated func centralManager(_ c: CBCentralManager, didDiscover p: CBPeripheral, advertisementData ad: [String: Any], rssi: NSNumber) {
        MainActor.assumeIsolated {
            let n = (ad[CBAdvertisementDataLocalNameKey] as? String) ?? p.name ?? ""
            guard n.lowercased() == NeoWire.deviceName else { return }
            let r = rssi.intValue == 127 ? -100 : rssi.intValue  // 127: unknown
            seen[p.identifier] = (p, seen[p.identifier].map { ($0.1 * 2 + r) / 3 } ?? r)  // smoothed
            onSeen?(foundList)
            if connectCont != nil, peripheral == nil, connectTarget == nil || connectTarget == p.identifier { attach(p) }
        }
    }

    nonisolated func centralManager(_ c: CBCentralManager, didConnect p: CBPeripheral) {
        MainActor.assumeIsolated { p.discoverServices([NeoWire.service]) }
    }

    nonisolated func centralManager(_ c: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        MainActor.assumeIsolated {
            peripheral = nil
            if let cc = connectCont { connectCont = nil; cc.resume(throwing: error ?? NeoError.disconnected) }
        }
    }

    nonisolated func centralManager(_ c: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) {
        MainActor.assumeIsolated {
            beatTimer?.invalidate(); beatTimer = nil
            let was = isConnected
            teardown()
            if let cc = connectCont { connectCont = nil; cc.resume(throwing: NeoError.disconnected) }
            if was { onDisconnect?() }
        }
    }

    // MARK: CBPeripheralDelegate

    nonisolated func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        MainActor.assumeIsolated {
            guard let s = p.services?.first(where: { $0.uuid == NeoWire.service }) else {
                if let cc = connectCont { connectCont = nil; cc.resume(throwing: NeoError.notFound) }
                return
            }
            p.discoverCharacteristics([NeoWire.writeChar, NeoWire.notifyChar], for: s)
        }
    }

    nonisolated func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        MainActor.assumeIsolated {
            let chars = s.characteristics ?? []
            guard let w = chars.first(where: { $0.uuid == NeoWire.writeChar }), let n = chars.first(where: { $0.uuid == NeoWire.notifyChar }) else {
                if let cc = connectCont { connectCont = nil; cc.resume(throwing: NeoError.notFound) }
                return
            }
            writeChar = w
            p.setNotifyValue(true, for: n)
        }
    }

    nonisolated func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor ch: CBCharacteristic, error: Error?) {
        MainActor.assumeIsolated {
            guard ch.uuid == NeoWire.notifyChar, let cc = connectCont else { return }
            connectCont = nil
            if let error { writeChar = nil; cc.resume(throwing: error) } else { cc.resume() }
        }
    }

    nonisolated func peripheral(_ p: CBPeripheral, didUpdateValueFor ch: CBCharacteristic, error: Error?) {
        guard let v = ch.value else { return }
        let bytes = [UInt8](v)
        MainActor.assumeIsolated { assembler.feed(bytes).forEach(received) }
    }
}

// MARK: - Collecting into Meetings

/// This Mac's recorder: remembers the one Neo it was set up with (never a coworker's), stays connected while collecting
/// is on, and turns each new recording into a meeting, transcribed like any other.
@MainActor
final class NeoCollector: ObservableObject {
    static let shared = NeoCollector()
    static let seenKey = "RecorderSeenTakes"

    enum Phase: Equatable {
        case off, connecting, waiting, receiving(Int, Int), away(String), blocked(String)
    }

    @Published private(set) var phase: Phase = .off
    @Published private(set) var lastTake: Date?
    @Published private(set) var lastTakeID: UUID?
    @Published var showSetup = false

    private var link: NeoLink?
    private var task: Task<Void, Never>?
    private var checkNowFlag = false
    private var gainFlag = false
    private var gainCheckedAt = Date.distantPast
    /// The mic gain (dB) the recorder last reported, when it did.
    @Published private(set) var micGain: Int?
    @Published private(set) var battery: Int?
    @Published private(set) var noiseReduction: Bool?
    @Published private(set) var storage: (totalKB: Int, freeKB: Int)?
    /// When a recording started from this Mac began (nil: not recording from here).
    @Published private(set) var recordingSince: Date?
    /// Commands for the recorder, run when it's connected. Each expires: a recording asked for now must not start
    /// hours later when the recorder comes back in range.
    private var actions: [(deadline: Date, run: (NeoLink) async -> Void, expired: (() -> Void)?)] = []
    private var recordStartQueued = false
    /// The mic gain to keep the recorder at; 0 leaves it as set on the recorder (or in the Boya app).
    var wantedGain: Int { s.int("RecorderMicGain") }
    static let gainSteps: [(db: Int, label: String)] = [(24, "Standard (24 dB)"), (18, "Lower (18 dB): for talking close or loud rooms")]
    private let s = Settings.shared

    // The remembered recorder (this Mac's CoreBluetooth id, and what it told us about itself).
    var deviceID: UUID? { UUID(uuidString: s.string("RecorderDeviceID")) }
    var deviceSerial: String { s.string("RecorderDeviceSerial") }
    var hasDevice: Bool { deviceID != nil }
    var running: Bool { phase != .off && task != nil }

    var statusText: String {
        switch phase {
        case .off: return hasDevice ? "Paused · the Boya app can use it" : "Not set up"
        case .connecting: return "Looking for it…"
        case .waiting where recordingSince != nil:
            return "Recording on the recorder · started \(MeetingFormat.time.string(from: recordingSince!))"
        case .waiting: return lastTake.map { "Ready · last recording \(MeetingFormat.dateTime.string(from: $0))" } ?? "Ready · record on it, it lands here"
        case let .receiving(got, of): return of > 0 ? "Receiving a recording… \(min(100, got * 100 / max(of, 1)))%" : "Receiving a recording…"
        case let .away(why): return why
        case let .blocked(why): return why
        }
    }

    /// Called on launch: resume collecting if it was on.
    func restore() { if s.bool("RecorderAutoCollect"), hasDevice { start(quiet: true) } }

    /// The palette command: set up the first time, otherwise start / pause.
    func toggle() {
        if !hasDevice { RecorderSetupWindow.show(); return }
        running ? stop() : start()
    }

    func start(quiet: Bool = false, using adopted: NeoLink? = nil) {
        guard hasDevice else { RecorderSetupWindow.show(); return }
        task?.cancel()
        s.set("RecorderAutoCollect", true)
        if let adopted { link?.disconnect(); link = adopted }
        phase = .connecting
        task = Task { await run(quiet: quiet) }
    }

    /// Pauses collecting and lets go of the recorder, so the Boya app can connect to it again.
    func stop(toast: Bool = true) {
        s.set("RecorderAutoCollect", false)
        actions.removeAll()
        recordStartQueued = false
        recordingSince = nil  // a recording started from here goes on until it's stopped on the device (collecting checks first)
        task?.cancel(); task = nil
        link?.disconnect(); link = nil
        phase = .off
        if toast { Toast.shared.show("Recorder paused", "The Boya app can connect to it again.") }
    }

    /// Forget the recorder on this Mac (to set up another one).
    func forget() {
        stop(toast: false)
        for k in ["RecorderDeviceID", "RecorderDeviceSerial", "RecorderDeviceName"] { s.set(k, "") }
        objectWillChange.send()
    }

    /// Remember `link`'s recorder as this Mac's, and keep collecting through it.
    func adopt(_ l: NeoLink) {
        guard let id = l.deviceID else { return }
        s.set("RecorderDeviceID", id.uuidString)
        s.set("RecorderDeviceSerial", l.serial)
        s.set("RecorderDeviceName", l.name)
        start(quiet: true, using: l)
    }

    /// "Mic 18 dB · battery 71% · 7.6 GB free of 7.7 GB", as far as the recorder reported it.
    var deviceInfo: String {
        var parts: [String] = []
        if let g = micGain { parts.append("mic \(g) dB") }
        if let b = battery { parts.append("battery \(b)%") }
        if let st = storage {
            let gb = { (kb: Int) in String(format: "%.1f GB", Double(kb) * 1024 / 1e9) }
            parts.append("\(gb(st.freeKB)) free of \(gb(st.totalKB))")
        }
        guard !parts.isEmpty else { return "" }
        return parts.joined(separator: " · ").prefix(1).uppercased() + parts.joined(separator: " · ").dropFirst()
    }

    /// Keeps the recorder's microphone at `db` (0: leave it alone). Applied now when connected, else on connecting.
    func setMicGain(_ db: Int) {
        s.set("RecorderMicGain", db)
        objectWillChange.send()
        gainFlag = true
        if hasDevice, !running { start(quiet: true) }
    }

    /// Turns the recorder's own noise reduction on or off (it's off as shipped; Clean up the sound does better
    /// afterwards, and can't undo what the recorder already removed).
    func setNoiseReduction(_ on: Bool) {
        enqueue { [weak self] l in
            try? await l.setAttr(NeoWire.attrNoiseReduction, [on ? 1 : 0])
            try? await Task.sleep(for: .milliseconds(300))
            await self?.readStatus(l)
            if self?.noiseReduction != on { Toast.shared.show("The recorder didn't change its noise reduction", "Its firmware may not allow it over Bluetooth.") }
        }
    }

    /// Starts a recording on the recorder from this Mac. Collecting pauses meanwhile: asking for files while it
    /// records would end the recording.
    func startRecording() {
        guard recordingSince == nil, !recordStartQueued else { return }
        recordStartQueued = true
        enqueue(within: 20, expired: { [weak self] in
            self?.recordStartQueued = false
            Toast.shared.show("The recorder didn't start recording", "It isn't connected. Turn it on and bring it near the Mac, then try again.", ms: 7000)
        }) { [weak self] l in
            self?.recordStartQueued = false
            guard (try? await l.setAttr(NeoWire.attrRecord, [2])) != nil else { return }
            self?.recordingSince = Date()
        }
    }

    /// Stops the recording started from this Mac; the recorder then offers it and it's collected as usual.
    /// Returns the meeting it became, or nil when nothing arrived within `wait` seconds.
    @discardableResult
    func stopRecording(wait: TimeInterval = 20) async -> UUID? {
        guard let since = recordingSince else { return nil }
        enqueue(within: 60, expired: { [weak self] in self?.recordingSince = nil }) { [weak self] l in
            try? await l.setAttr(NeoWire.attrRecord, [0])
            try? await Task.sleep(for: .milliseconds(1500))  // let it finish the file before asking for it
            self?.recordingSince = nil
            self?.checkNowFlag = true
        }
        let id = await waitForTake(after: since, timeout: wait)
        if id == nil, wait > 0 {
            Toast.shared.show("No recording came from the recorder", "Its firmware may not keep recordings started over Bluetooth. Press Record on the device instead.", ms: 9000)
        }
        return id
    }

    /// The palette command: set up first if needed, else start or stop a recording on the recorder.
    func toggleRecording() {
        if !hasDevice { RecorderSetupWindow.show(); return }
        if recordingSince == nil {
            startRecording()
            if isConnected { Toast.shared.show("Recording on your Neo", "Run the command again to stop; it lands in Meetings.") }
            else { Toast.shared.show("Connecting to your Neo…", "It starts recording as soon as it's connected (within 20 s).") }
        } else {
            Task { await stopRecording() }
        }
    }

    private func enqueue(within seconds: TimeInterval = 120, expired: (() -> Void)? = nil, _ action: @escaping (NeoLink) async -> Void) {
        actions.append((Date().addingTimeInterval(seconds), action, expired))
        if hasDevice, !running { start(quiet: true) }
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds + 0.5) { [weak self] in self?.dropExpired() }
    }

    private func dropExpired() {
        let now = Date()
        let gone = actions.filter { $0.deadline < now }
        actions.removeAll { $0.deadline < now }
        gone.forEach { $0.expired?() }
    }

    private func runActions(_ l: NeoLink) async {
        dropExpired()
        while !actions.isEmpty, l.isConnected { await actions.removeFirst().run(l) }
    }

    /// Connected and talking to the recorder right now.
    var isConnected: Bool { link?.isConnected == true }

    private func readStatus(_ l: NeoLink) async {
        let st = await l.readStatus()
        if let g = st[NeoWire.attrMicGain]?.first { micGain = Int(g) }
        if let b = st[NeoWire.attrBattery]?.first, b <= 100 { battery = Int(b) }
        if let n = st[NeoWire.attrNoiseReduction]?.first { noiseReduction = n != 0 }
        if let v = NeoWire.storage(st[NeoWire.attrStorage]) { storage = v }
    }

    /// recorder-settings.jsonl in Application Support: one line each time the recorder connects (or on request), with
    /// every value it reported. Changing one setting in the Boya app between two lines shows which value it is.
    static var settingsLog: URL { Settings.supportFolder.appendingPathComponent("recorder-settings.jsonl") }

    /// Saves the recorder's settings now (connecting if needed), with `label` saying what was just changed.
    func logSettings(_ label: String = "") {
        enqueue { [weak self] l in await self?.writeSettingsLog(l, label: label) }
    }

    private func writeSettingsLog(_ l: NeoLink, label: String) async {
        let all = await l.readEverything()
        guard !all.isEmpty else { return }
        func hex(_ b: [UInt8]) -> String { b.map { String(format: "%02x", $0) }.joined(separator: " ") }
        var channels: [String: String] = [:], attrs: [String: String] = [:]
        for (ch, v) in all {
            channels[String(format: "0x%04x", ch)] = hex(v)
            if ch == NeoWire.chStatus || ch == NeoWire.chInfo {
                for (a, val) in NeoWire.parseTLV(v) { attrs[String(format: "0x%02x", a)] = hex(val) }
            }
        }
        let line: [String: Any] = ["time": ISO8601DateFormatter().string(from: Date()), "label": label, "serial": deviceSerial,
                                   "channels": channels, "attributes": attrs]
        guard var d = try? JSONSerialization.data(withJSONObject: line, options: [.sortedKeys]) else { return }
        d.append(0x0A)
        let u = Self.settingsLog
        if let h = try? FileHandle(forWritingTo: u) { h.seekToEndOfFile(); h.write(d); try? h.close() } else { try? d.write(to: u) }
    }

    /// Reads the recorder's status, and sets its mic gain when it isn't what's wanted.
    private func syncGain(_ l: NeoLink) async {
        gainFlag = false
        gainCheckedAt = Date()
        var st = await l.readStatus()
        let want = wantedGain
        // Only on a full answer that says it isn't recording: a jump mid-take would be heard, and no answer proves nothing.
        let idle = st[NeoWire.attrRecord]?.first == 0 && recordingSince == nil && !recordStartQueued
        if want > 0, idle, let have = st[NeoWire.attrMicGain]?.first, Int(have) != want {
            try? await l.setAttr(NeoWire.attrMicGain, [UInt8(want)])
            try? await Task.sleep(for: .milliseconds(300))
            st = await l.readStatus()
        }
        micGain = st[NeoWire.attrMicGain]?.first.map(Int.init)
        battery = st[NeoWire.attrBattery]?.first.flatMap { $0 <= 100 ? Int($0) : nil }
        noiseReduction = st[NeoWire.attrNoiseReduction]?.first.map { $0 != 0 }
        storage = NeoWire.storage(st[NeoWire.attrStorage])
    }

    /// Look for a new recording right away instead of on the next poll.
    func checkNow() { checkNowFlag = true; if !running { start() } }

    private func run(quiet: Bool) async {
        var announced = quiet
        var misses = 0
        while !Task.isCancelled {
            let l = link ?? NeoLink()
            link = l
            l.onDisconnect = { [weak self] in if self?.running == true { self?.phase = .away("Out of range · reconnects by itself") } }
            do {
                if !l.isConnected {
                    phase = .connecting
                    try await l.connect(to: deviceID, timeout: 25)
                    if !l.serial.isEmpty { s.set("RecorderDeviceSerial", l.serial) }
                    misses = 0
                }
                await syncGain(l)
                await writeSettingsLog(l, label: "connected")
                phase = .waiting
                if !announced {
                    Toast.shared.show("Connected to your Boya Notra Neo", "Record on it as usual: each recording lands in Meetings when you stop it.", ms: 4000)
                    announced = true
                }
                while !Task.isCancelled, l.isConnected {
                    // The Neo sometimes falls back to its own 24 dB while connected (seen twice on 2026-12-05 after
                    // other setting writes), so the wanted level is checked again every 30 s, not only on connecting.
                    if gainFlag || (wantedGain > 0 && Date().timeIntervalSince(gainCheckedAt) > 30) { await syncGain(l) }
                    await runActions(l)
                    // Never ask for files while it records (by its button, the Boya app or this Mac): that ends the recording.
                    if recordingSince == nil, !recordStartQueued, await l.isRecording() == false { try await collectOnce(l) }
                    for _ in 0..<6 where !checkNowFlag && !gainFlag && actions.isEmpty && !Task.isCancelled { try await Task.sleep(for: .milliseconds(500)) }
                    checkNowFlag = false
                }
            } catch is CancellationError {
                return
            } catch NeoError.notAllowed {
                phase = .blocked("Bluetooth isn't allowed for Ather Screenshot")
                Toast.shared.show("Allow Bluetooth for Ather Screenshot", NeoError.notAllowed.errorDescription!, ms: 9000) { NeoCollector.openBluetoothPrivacy() }
                task = nil
                return
            } catch NeoError.bluetoothOff {
                phase = .blocked("Bluetooth is off on this Mac")
            } catch {
                misses += 1
                phase = .away(misses > 1 ? "Not nearby · the Boya app may have it" : "Not nearby · keeps trying")
            }
            if Task.isCancelled { return }
            l.disconnect()
            // Not found or dropped: the recorder sleeps, walks away, or the phone has it. Back off up to a minute.
            try? await Task.sleep(for: .seconds(min(60, 10 * max(1, misses))))
        }
    }

    /// Pulls the pending recording if it's one this Mac hasn't collected yet.
    private func collectOnce(_ l: NeoLink) async throws {
        guard let key = try await l.pendingKey() else { return }
        let meta = try await l.open(key)
        if !meta.md5.isEmpty, seen.contains(meta.md5) { return }  // offered again: already in Meetings
        phase = .receiving(0, meta.size)
        let data = try await l.pull(key, size: meta.size) { [weak self] got in self?.phase = .receiving(got, meta.size) }
        let md5 = Insecure.MD5.hash(data: data).map { String(format: "%02x", $0) }.joined()
        phase = .waiting
        if !meta.md5.isEmpty, md5 != meta.md5 {
            Toast.shared.show("A recording didn't come through whole", "It will be tried again.", ms: 5000)
            return
        }
        guard !seen.contains(md5) else { return }
        try await save(NeoTake(data: data, md5: md5, verified: !meta.md5.isEmpty))
        remember(md5)
    }

    private var seen: Set<String> { Set(UserDefaults.standard.stringArray(forKey: Self.seenKey) ?? []) }

    private func remember(_ md5: String) {
        var list = UserDefaults.standard.stringArray(forKey: Self.seenKey) ?? []
        list.append(md5)
        UserDefaults.standard.set(Array(list.suffix(1000)), forKey: Self.seenKey)
    }

    /// Waits for the next new recording (used by setup's test step and by agents). Returns its meeting id.
    func waitForTake(after: Date = Date(), timeout: TimeInterval) async -> UUID? {
        let end = Date().addingTimeInterval(timeout)
        while Date() < end, !Task.isCancelled {
            if let t = lastTake, t >= after, let id = lastTakeID { return id }
            try? await Task.sleep(for: .milliseconds(500))
        }
        return nil
    }

    /// The recording becomes a meeting; the original Ogg Opus file is kept next to it as recorder.ogg.
    @discardableResult
    func save(_ take: NeoTake) async throws -> UUID {
        let stamp = DateFormatter()
        stamp.dateFormat = "yyyy-MM-dd HH.mm"
        let tmp = FileManager.default.temporaryDirectory.appendingPathComponent("Boya Neo \(stamp.string(from: Date())).ogg")
        try take.data.write(to: tmp)
        defer { try? FileManager.default.removeItem(at: tmp) }
        let id = try await MeetingImport.importFile(tmp)
        if let m = MeetingStore.shared.meeting(id) {
            try? take.data.write(to: m.folder.appendingPathComponent(NeoCollector.originalName))
            MeetingStore.shared.update(id) { $0.fromRecorder = true }
            Toast.shared.show("New recording from your Neo (\(MeetingFormat.clock(m.duration)))", "Click to open it in Meetings.", ms: 6000) { MeetingsWindow.show(select: id) }
        }
        // Clean up the sound first, so the transcript is made from (and the meeting opens with) the clearer version.
        if s.bool("RecorderCleanSound") { _ = try? await SoundCleanup.run(id) }
        lastTake = Date()
        lastTakeID = id
        if s.bool("MeetingTranscribe") { MeetingPipeline.shared.process(id) }
        if let audio = MeetingStore.shared.meeting(id)?.audioURL {  // after the "New recording" notification has been seen
            Task { try? await Task.sleep(for: .seconds(7)); await hintIfClipping(audio) }
        }
        return id
    }

    nonisolated static let originalName = "recorder.ogg"

    /// A recording that hit the ceiling (the mic level is too high for how close you talk) offers to lower it, at most
    /// once a day and only while the recorder is at its standard level.
    private func hintIfClipping(_ url: URL) async {
        guard wantedGain != 18, (micGain ?? 24) > 18 else { return }
        let last = UserDefaults.standard.double(forKey: "RecorderClipHint")
        guard Date().timeIntervalSince1970 - last > 86_400 else { return }
        let clipped = await Task.detached(priority: .utility) { Declip.clippedSamples(url) }.value
        guard clipped >= 20 else { return }
        UserDefaults.standard.set(Date().timeIntervalSince1970, forKey: "RecorderClipHint")
        Toast.shared.show("Your voice is clipping on the recorder", "Click to lower its mic level to 18 dB, for clearer recordings from now on.", ms: 9000) { [weak self] in
            self?.setMicGain(18)
            Toast.shared.show("Mic level lowered to 18 dB", "Change it in Settings › Meetings › Voice recorder.")
        }
    }

    static func openBluetoothPrivacy() {
        NSWorkspace.shared.open(URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Bluetooth")!)
    }
}
