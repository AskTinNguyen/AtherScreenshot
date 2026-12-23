// Ogg Opus pages (a Boya Notra Neo's recorder.ogg). Pure: these also run without Windows.
#include "ogg_opus.h"
#include "selftest.h"

namespace ather {

ATHER_TEST(ogg_opus_pages_round_trip) {
    CHECK_EQ(OggCrc((const uint8_t*)"OggS", 4), 0x5FB0A94Fu);  // a known value of the Ogg CRC (poly 0x04C11DB7, no reflection)
    // 50 CELT 20 ms packets (one second), one of them longer than a lacing segment.
    std::vector<std::vector<uint8_t>> packets(50, std::vector<uint8_t>{0xF8});
    packets[7].assign(300, 0x11);
    packets[7][0] = 0xF8;
    const std::string ogg = WriteOggOpus(packets, 1, 3840);
    CHECK(LooksLikeOgg(ogg));
    OggOpus o;
    CHECK(ParseOggOpus(ogg, &o));
    CHECK_EQ(o.channels, 1);
    CHECK_EQ(o.preSkip, 3840);
    CHECK_EQ(o.inputRate, 48000u);
    CHECK_EQ(o.packets.size(), (size_t)50);
    CHECK(o.packets.size() == 50 && o.packets[7].size() == 300);
    CHECK_EQ(o.lastGranule, (int64_t)(50 * 960));
    CHECK_NEAR(o.Seconds(), 1.0 - 3840.0 / 48000, 1e-9);
    CHECK_EQ(o.head.size(), (size_t)19);

    // A damaged page is skipped, the rest still read.
    std::string damaged = ogg;
    damaged[damaged.size() / 2] ^= 0x5A;
    OggOpus d;
    CHECK(ParseOggOpus(damaged, &d) && d.packets.size() < 50 && d.packets.size() >= 45);
    CHECK(!ParseOggOpus(std::string("RIFF....WAVEfmt "), &d));
    CHECK(!ParseOggOpus(std::string(), &d));
    CHECK_EQ(OpusPacketSamples({0xF8}), 960);   // CELT 20 ms, one frame
    CHECK_EQ(OpusPacketSamples({0x18}), 2880);      // SILK 60 ms, one frame
    CHECK_EQ(OpusPacketSamples({0x0B}), 0);         // code 3 without its frame count
    CHECK_EQ(OpusPacketSamples({0x08 | 1}), 1920);  // SILK 20 ms, two frames
    CHECK_EQ(OpusPacketSamples({0xFB, 0x03}), 2880);  // code 3: three CELT 20 ms frames
}

}  // namespace ather
