#include "ogg_opus.h"

#include <cstring>

namespace ather {

uint32_t OggCrc(const uint8_t* data, size_t n) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t r = i << 24;
            for (int k = 0; k < 8; ++k) r = (r & 0x80000000u) ? (r << 1) ^ 0x04C11DB7u : r << 1;
            table[i] = r;
        }
        ready = true;
    }
    uint32_t crc = 0;
    for (size_t i = 0; i < n; ++i) crc = (crc << 8) ^ table[((crc >> 24) ^ data[i]) & 0xFF];
    return crc;
}

bool LooksLikeOgg(const std::string& b) { return b.size() >= 4 && std::memcmp(b.data(), "OggS", 4) == 0; }

namespace {
uint32_t Le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
}  // namespace

bool ParseOggOpus(const uint8_t* d, size_t size, OggOpus* out) {
    *out = {};
    bool haveSerial = false, gotHead = false, gotTags = false;
    uint32_t serial = 0;
    std::vector<uint8_t> packet;
    size_t at = 0;
    while (at + 27 <= size) {
        if (std::memcmp(d + at, "OggS", 4) != 0 || d[at + 4] != 0) {
            ++at;  // resync on the next capture pattern
            continue;
        }
        const size_t segs = d[at + 26];
        if (at + 27 + segs > size) break;
        size_t body = 0;
        for (size_t i = 0; i < segs; ++i) body += d[at + 27 + i];
        const size_t len = 27 + segs + body;
        if (at + len > size) break;
        // CRC over the page with its CRC field zeroed.
        std::vector<uint8_t> page(d + at, d + at + len);
        const uint32_t crc = Le32(&page[22]);
        std::memset(&page[22], 0, 4);
        if (OggCrc(page.data(), page.size()) != crc) {
            ++at;
            continue;
        }
        const uint32_t pageSerial = Le32(d + at + 14);
        if (!haveSerial) {
            serial = pageSerial;
            haveSerial = true;
        }
        if (pageSerial == serial) {
            const bool continued = (d[at + 5] & 1) != 0;
            if (!continued) packet.clear();  // a packet left open by a lost page is dropped
            int64_t granule = 0;
            std::memcpy(&granule, d + at + 6, 8);
            const uint8_t* lacing = d + at + 27;
            const uint8_t* data = lacing + segs;
            size_t off = 0;
            for (size_t i = 0; i < segs; ++i) {
                packet.insert(packet.end(), data + off, data + off + lacing[i]);
                off += lacing[i];
                if (lacing[i] < 255) {  // the packet ends here
                    if (!gotHead) {
                        if (packet.size() < 19 || std::memcmp(packet.data(), "OpusHead", 8) != 0) return false;
                        out->channels = packet[9];
                        out->preSkip = packet[10] | packet[11] << 8;
                        out->inputRate = Le32(&packet[12]);
                        out->head = packet;
                        gotHead = true;
                    } else if (!gotTags) {
                        gotTags = true;  // OpusTags
                    } else if (!packet.empty()) {
                        out->packets.push_back(packet);
                    }
                    packet.clear();
                }
            }
            if (granule >= 0 && gotTags) out->lastGranule = granule;
        }
        at += len;
    }
    return gotHead && out->channels > 0;
}

int OpusPacketSamples(const std::vector<uint8_t>& p) {
    if (p.empty()) return 0;
    const int config = p[0] >> 3;
    // Frame length in 48 kHz samples by configuration (SILK 10/20/40/60 ms, hybrid 10/20, CELT 2.5/5/10/20).
    int frame;
    if (config < 12) {
        static const int silk[] = {480, 960, 1920, 2880};
        frame = silk[config & 3];
    } else if (config < 16) {
        frame = (config & 1) ? 960 : 480;
    } else {
        static const int celt[] = {120, 240, 480, 960};
        frame = celt[config & 3];
    }
    int frames;
    switch (p[0] & 3) {
        case 0: frames = 1; break;
        case 1:
        case 2: frames = 2; break;
        default:
            if (p.size() < 2) return 0;
            frames = p[1] & 0x3F;
    }
    return frame * frames;
}

std::string WriteOggOpus(const std::vector<std::vector<uint8_t>>& packets, int channels, int preSkip) {
    std::string out;
    uint32_t seq = 0;
    const uint32_t serial = 0x41544852;  // "ATHR"
    auto page = [&](const std::vector<uint8_t>& packet, uint8_t type, int64_t granule) {
        std::vector<uint8_t> p{'O', 'g', 'g', 'S', 0, type};
        for (int i = 0; i < 8; ++i) p.push_back((uint8_t)((uint64_t)granule >> (8 * i)));
        for (uint32_t v : {serial, seq++, 0u})
            for (int i = 0; i < 4; ++i) p.push_back((uint8_t)(v >> (8 * i)));
        std::vector<uint8_t> lacing;
        size_t left = packet.size();
        while (left >= 255) {
            lacing.push_back(255);
            left -= 255;
        }
        lacing.push_back((uint8_t)left);
        p.push_back((uint8_t)lacing.size());
        p.insert(p.end(), lacing.begin(), lacing.end());
        p.insert(p.end(), packet.begin(), packet.end());
        const uint32_t crc = OggCrc(p.data(), p.size());
        for (int i = 0; i < 4; ++i) p[22 + (size_t)i] = (uint8_t)(crc >> (8 * i));
        out.append((const char*)p.data(), p.size());
    };
    std::vector<uint8_t> head{'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, (uint8_t)channels, (uint8_t)(preSkip & 0xFF), (uint8_t)(preSkip >> 8),
                              0x80, 0xBB, 0, 0, 0, 0, 0};  // 48000 Hz, gain 0, mapping 0
    page(head, 0x02, 0);
    const std::string vendor = "Ather Screenshot";
    std::vector<uint8_t> tags{'O', 'p', 'u', 's', 'T', 'a', 'g', 's', (uint8_t)vendor.size(), 0, 0, 0};
    tags.insert(tags.end(), vendor.begin(), vendor.end());
    for (int i = 0; i < 4; ++i) tags.push_back(0);
    page(tags, 0, 0);
    int64_t granule = 0;
    for (size_t i = 0; i < packets.size(); ++i) {
        granule += OpusPacketSamples(packets[i]);
        page(packets[i], i + 1 == packets.size() ? 0x04 : 0, granule);
    }
    return out;
}

}  // namespace ather
