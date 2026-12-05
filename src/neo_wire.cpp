#include "neo_wire.h"

#include <algorithm>

namespace ather {
namespace neo {

const Bytes kAppNode{0x01, 0x01, 0x1D, 0x00};
const Bytes kDevNode{0x01, 0x02, 0x25, 0x00};
const Bytes kBroadcast{0, 0, 0, 0};

uint16_t Crc16(const uint8_t* data, size_t n) {
    uint16_t c = 0;
    for (size_t i = 0; i < n; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
    }
    return c;
}

uint32_t Crc32(const uint8_t* data, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

uint8_t Sum8(const uint8_t* data, size_t n) {
    uint8_t s = 0;
    for (size_t i = 0; i < n; ++i) s = (uint8_t)(s + data[i]);
    return s;
}

Bytes Le16(uint16_t v) { return {(uint8_t)(v & 0xFF), (uint8_t)(v >> 8)}; }
Bytes Le32(uint32_t v) { return {(uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)((v >> 16) & 0xFF), (uint8_t)(v >> 24)}; }
uint16_t U16(const Bytes& b, size_t i) { return (uint16_t)(b[i] | (b[i + 1] << 8)); }
uint32_t U32(const Bytes& b, size_t i) { return (uint32_t)b[i] | (uint32_t)b[i + 1] << 8 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24; }

static void Append(Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); }

Bytes Encode(const Frame& f) {
    Bytes b{0x55, f.flags};
    Append(b, Le16((uint16_t)f.payload.size()));
    Append(b, Le16(f.msgID));
    Append(b, f.src);
    Append(b, f.dst);
    Append(b, Le16(f.channel));
    Append(b, f.payload);
    b.push_back(Sum8(b.data(), b.size()));
    return b;
}

std::optional<Frame> Decode(const Bytes& b) {
    if (b.size() < 17 || b[0] != 0x55) return std::nullopt;
    const size_t len = U16(b, 2);
    if (b.size() < 17 + len || Sum8(b.data(), 16 + len) != b[16 + len]) return std::nullopt;
    Frame f;
    f.flags = b[1];
    f.msgID = U16(b, 4);
    f.src.assign(b.begin() + 6, b.begin() + 10);
    f.dst.assign(b.begin() + 10, b.begin() + 14);
    f.channel = U16(b, 14);
    f.payload.assign(b.begin() + 16, b.begin() + 16 + (ptrdiff_t)len);
    return f;
}

std::vector<Frame> Assembler::Feed(const Bytes& chunk) {
    Append(buf_, chunk);
    std::vector<Frame> out;
    while (true) {
        const auto i = std::find(buf_.begin(), buf_.end(), (uint8_t)0x55);
        if (i == buf_.end()) {
            buf_.clear();
            return out;
        }
        buf_.erase(buf_.begin(), i);
        if (buf_.size() < 17) return out;
        const size_t total = 17 + (size_t)U16(buf_, 2);
        if (buf_.size() < total) return out;
        if (auto f = Decode(Bytes(buf_.begin(), buf_.begin() + (ptrdiff_t)total))) {
            out.push_back(std::move(*f));
            buf_.erase(buf_.begin(), buf_.begin() + (ptrdiff_t)total);
        } else {
            buf_.erase(buf_.begin());
        }
    }
}

Bytes SettingPayload(uint8_t attr, const Bytes& value) {
    Bytes tlv{attr, (uint8_t)value.size()};
    Append(tlv, value);
    Append(tlv, Le16(Crc16(tlv)));
    return tlv;
}

std::map<uint8_t, Bytes> ParseTlv(const Bytes& b) {
    std::map<uint8_t, Bytes> out;
    size_t i = 0;
    while (i + 2 <= b.size()) {
        const size_t n = b[i + 1];
        if (i + 2 + n > b.size()) break;
        out[b[i]] = Bytes(b.begin() + (ptrdiff_t)(i + 2), b.begin() + (ptrdiff_t)(i + 2 + n));
        i += 2 + n;
    }
    return out;
}

std::optional<Storage> ParseStorage(const Bytes* v) {
    if (!v || v->size() < 8) return std::nullopt;
    const int64_t total = U32(*v, 0), free = U32(*v, 4);
    if (total <= 0 || free > total) return std::nullopt;
    return Storage{total, free};
}

Bytes Heartbeat(int index) {
    const uint16_t id = (uint16_t)(0x0015 + index);
    const uint16_t counter = (uint16_t)(0xFC15 + 0x18 * index);
    Bytes payload{0x00, 0x60, 0x09, 0x00, 0x02, 0x0A};
    Append(payload, Le16(counter));
    Append(payload, {0, 0, 0, 0, 0x2C});
    return Encode({kFlagRequest, id, kAppNode, kBroadcast, kChHeartbeat, payload});
}

Bytes FilePayload(const Bytes& body) {
    Bytes framed{0xAA};
    Append(framed, Le32(Crc32(body.data(), body.size())));
    Append(framed, body);
    Append(framed, Le16(Crc16(framed)));
    return framed;
}

std::optional<FileReply> ParseFile(const Bytes& p) {
    if (p.size() < 10 || p[0] != 0xAA) return std::nullopt;
    const size_t len = U16(p, 6);
    if (len == 0 || p.size() < 8 + len) return std::nullopt;
    return FileReply{p[5], Bytes(p.begin() + 8, p.begin() + 8 + (ptrdiff_t)len)};
}

int SignalBars(int rssi) { return rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : rssi >= -90 ? 1 : 0; }

const wchar_t* DistanceLabel(int rssi) {
    switch (SignalBars(rssi)) {
        case 4: return L"Right next to this PC";
        case 3: return L"Close by";
        case 2: return L"In the room";
        default: return L"Far away";
    }
}

std::wstring AttrText(const Bytes& b) {
    std::wstring s;
    for (uint8_t c : b)
        if (c >= 0x20 && c < 0x7F) s += (wchar_t)c;
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(0, 1);
    return s;
}

}  // namespace neo
}  // namespace ather
