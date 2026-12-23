#pragma once
// Ogg Opus files (what a Boya Notra Neo records: 48 kHz mono, about 16 kbps). Windows decodes Opus (its Opus decoder
// MFT) but has no Ogg demuxer, so the pages are read here: the packets of the first stream, the OpusHead fields, and
// the length from the last granule position. Pure C++ (tested without Windows); the decoding is in opus_decode.cpp.
#include <cstdint>
#include <string>
#include <vector>

namespace ather {

struct OggOpus {
    int channels = 0;
    int preSkip = 0;         // samples at 48 kHz to drop from the start
    uint32_t inputRate = 0;  // what the encoder was given (informational)
    int64_t lastGranule = -1;
    std::vector<uint8_t> head;                  // the OpusHead packet as it is (some decoders take it as setup data)
    std::vector<std::vector<uint8_t>> packets;  // audio packets, in order (OpusHead and OpusTags left out)
    double Seconds() const { return lastGranule > preSkip ? (double)(lastGranule - preSkip) / 48000.0 : 0.0; }
};

// False when `data` isn't an Ogg stream whose first logical stream is Opus. Pages with a bad CRC are skipped.
bool ParseOggOpus(const uint8_t* data, size_t size, OggOpus* out);
inline bool ParseOggOpus(const std::string& data, OggOpus* out) { return ParseOggOpus((const uint8_t*)data.data(), data.size(), out); }
// Starts with "OggS".
bool LooksLikeOgg(const std::string& firstBytes);

// An Ogg Opus stream of `packets` (for tests, and for writing silence): one packet per page, granules counted from the
// packets' TOC bytes.
std::string WriteOggOpus(const std::vector<std::vector<uint8_t>>& packets, int channels, int preSkip);
// Samples (48 kHz) in one Opus packet, from its TOC byte and frame count (RFC 6716 §3.1); 0 if malformed.
int OpusPacketSamples(const std::vector<uint8_t>& packet);
uint32_t OggCrc(const uint8_t* data, size_t n);

}  // namespace ather
