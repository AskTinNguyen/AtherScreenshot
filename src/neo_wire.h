#pragma once
// Boya Notra Neo wire format (BoyaNeo.swift's NeoWire): frames, checksums, the keep-alive, settings writes and the
// file channel's payloads. Reimplemented from public interoperability notes; no vendor or third-party code. Pure C++
// (tested without Windows).
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ather {
namespace neo {

using Bytes = std::vector<uint8_t>;

// GATT: the service, the characteristic we write to (without response) and the one that notifies.
constexpr wchar_t kService[] = L"{D8528400-66F0-40FF-8F3D-BC7A9853E04A}";
constexpr wchar_t kWriteChar[] = L"{D8528401-66F0-40FF-8F3D-BC7A9853E04A}";
constexpr wchar_t kNotifyChar[] = L"{D8528402-66F0-40FF-8F3D-BC7A9853E04A}";
constexpr wchar_t kDeviceName[] = L"boya notra neo";  // the advertised local name, any case

extern const Bytes kAppNode, kDevNode, kBroadcast;

constexpr uint8_t kFlagStatus = 0x10;   // command / ack
constexpr uint8_t kFlagData = 0x11;     // the device's data response
constexpr uint8_t kFlagRequest = 0x12;  // heartbeat

constexpr uint16_t kChHeartbeat = 0x0000;
constexpr uint16_t kChInfo = 0x0015;
constexpr uint16_t kChSerial = 0x0017;
constexpr uint16_t kChName = 0x0018;
constexpr uint16_t kChSettings = 0x001E;  // writes only: attr | len | value | crc16 (never read it: a read looks like a write)
constexpr uint16_t kChStatus = 0x0021;    // reads: the device's settings and status, attr | len | value…
constexpr uint16_t kChFile = 0x8007;

constexpr uint8_t kAttrBattery = 0x01;
constexpr uint8_t kAttrMicGain = 0x04;         // dB: 24 as shipped, 18 the vendor app's lower step
constexpr uint8_t kAttrNoiseReduction = 0x05;  // 1 on, 0 off
constexpr uint8_t kAttrStorage = 0x15;         // total KB u32, free KB u32, 2 reserved
constexpr uint8_t kAttrRecord = 0x16;          // 2 recording, 0 idle (write 2 to start, 0 to stop)

struct Frame {
    uint8_t flags = 0;
    uint16_t msgID = 0;
    Bytes src, dst;
    uint16_t channel = 0;
    Bytes payload;
    bool operator==(const Frame&) const = default;
};

// 0x55 | flags | len u16 | msgID u16 | src 4 | dst 4 | channel u16 | payload | 8-bit sum of everything before.
Bytes Encode(const Frame& f);
std::optional<Frame> Decode(const Bytes& b);

// Notifications may split or join frames: resync on 0x55 and accept only frames whose length and sum check out.
class Assembler {
public:
    std::vector<Frame> Feed(const Bytes& chunk);

private:
    Bytes buf_;
};

// A settings write: attr | len | value, then its CRC-16.
Bytes SettingPayload(uint8_t attr, const Bytes& value);
// attr | len | value, repeated; stops at the first entry that runs past the end.
std::map<uint8_t, Bytes> ParseTlv(const Bytes& b);
struct Storage {
    int64_t totalKB = 0, freeKB = 0;
};
std::optional<Storage> ParseStorage(const Bytes* v);

// The keep-alive (every 4 s). Its msg id and in-payload counter are separate sequences.
Bytes Heartbeat(int index);

// A file-channel payload: aa | crc32(body) | body | crc16(aa…body).
Bytes FilePayload(const Bytes& body);
struct FileReply {
    uint8_t kind = 0;
    Bytes body;
};
std::optional<FileReply> ParseFile(const Bytes& p);

// CRC-16/ARC (reflected 0x8005, init 0), little-endian on the wire.
uint16_t Crc16(const uint8_t* data, size_t n);
inline uint16_t Crc16(const Bytes& b) { return Crc16(b.data(), b.size()); }
uint32_t Crc32(const uint8_t* data, size_t n);  // zlib's
uint8_t Sum8(const uint8_t* data, size_t n);
Bytes Le16(uint16_t v);
Bytes Le32(uint32_t v);
uint16_t U16(const Bytes& b, size_t i);
uint32_t U32(const Bytes& b, size_t i);

// 0–4 bars from the signal strength: the recorder in your hand has the most.
int SignalBars(int rssi);
// "Right next to this PC", "Close by", "In the room", "Far away".
const wchar_t* DistanceLabel(int rssi);

// Ascii text from an attribute reply, without control characters and surrounding spaces.
std::wstring AttrText(const Bytes& b);

}  // namespace neo
}  // namespace ather
