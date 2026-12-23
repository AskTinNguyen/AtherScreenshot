// Boya Notra Neo wire format tests (BoyaNeoTests.swift): frames, checksums, the keep-alive and file-channel payloads,
// checked against bytes observed from a real device and its vendor app. Pure: these also run without Windows.
#include "neo_wire.h"
#include "selftest.h"

namespace ather {

using namespace neo;

ATHER_TEST(neo_crc16_matches_device_and_app_bytes) {
    Bytes name{0x00};
    for (char c : std::string("Boya Notra Neo")) name.push_back((uint8_t)c);
    CHECK((Le16(Crc16(name)) == Bytes{0xC9, 0x64}));  // the device's reply to a name read
    CHECK((Le16(Crc16(Bytes{0x04, 0x01, 0x12})) == Bytes{0xC0, 0x5C}));  // the vendor app writing mic gain 18 dB
    CHECK_EQ(Crc32((const uint8_t*)"123456789", 9), 0xCBF43926u);  // zlib's check value
}

ATHER_TEST(neo_frame_round_trip_and_checksum) {
    const Frame f{kFlagStatus, 7, kAppNode, kDevNode, kChFile, {1, 2, 3}};
    const Bytes bytes = Encode(f);
    CHECK_EQ(bytes.size(), (size_t)(3 + 17));
    CHECK_EQ(bytes[0], (uint8_t)0x55);
    CHECK_EQ(bytes.back(), Sum8(bytes.data(), bytes.size() - 1));
    const auto back = Decode(bytes);
    CHECK(back && *back == f);
    Bytes bad = bytes;
    bad[17] ^= 0xFF;
    CHECK(!Decode(bad));  // a corrupted payload fails the 8-bit sum
}

ATHER_TEST(neo_heartbeat_sequences) {
    const auto first = Decode(Heartbeat(0)), second = Decode(Heartbeat(1));
    CHECK(first && second);
    if (!first || !second) return;
    CHECK_EQ(first->msgID, (uint16_t)0x0015);
    CHECK_EQ(second->msgID, (uint16_t)0x0016);
    CHECK((Bytes(first->payload.begin() + 6, first->payload.begin() + 8) == Bytes{0x15, 0xFC}));
    CHECK((Bytes(second->payload.begin() + 6, second->payload.begin() + 8) == Bytes{0x2D, 0xFC}));  // steps by 0x18
    CHECK(first->dst == kBroadcast && first->channel == kChHeartbeat);
}

ATHER_TEST(neo_assembler_splits_joins_and_resyncs) {
    const Bytes a = Encode({0x11, 1, kDevNode, kAppNode, 0x18, {9, 9}});
    const Bytes b = Encode({0x11, 2, kDevNode, kAppNode, 0x17, {}});
    Bytes stream{0x00, 0x13};  // junk before, two frames back to back
    stream.insert(stream.end(), a.begin(), a.end());
    stream.insert(stream.end(), b.begin(), b.end());
    Assembler asm_;
    CHECK(asm_.Feed(Bytes(stream.begin(), stream.begin() + 10)).empty());  // half a frame waits
    const auto got = asm_.Feed(Bytes(stream.begin() + 10, stream.end()));
    CHECK(got.size() == 2 && got[0].msgID == 1 && got[1].msgID == 2);
}

ATHER_TEST(neo_file_payload_round_trip) {
    const Bytes body{0x86, 0x02, 0x00, 0xE7, 0x03};
    const Bytes p = FilePayload(body);
    CHECK_EQ(p.front(), (uint8_t)0xAA);
    CHECK((Bytes(p.end() - 2, p.end()) == Le16(Crc16(p.data(), p.size() - 2))));
    const auto parsed = ParseFile(p);
    CHECK(parsed && parsed->kind == 0x86 && (parsed->body == Bytes{0xE7, 0x03}));
    CHECK(!ParseFile({0xAA, 1, 2}));
}

ATHER_TEST(neo_signal_bars_put_the_closest_first) {
    CHECK_EQ(SignalBars(-45), 4);
    CHECK_EQ(SignalBars(-70), 2);
    CHECK_EQ(SignalBars(-100), 0);
    CHECK_EQ(std::wstring(DistanceLabel(-45)), std::wstring(L"Right next to this PC"));
}

ATHER_TEST(neo_settings_writes_and_status_parsing) {
    const Bytes start = SettingPayload(kAttrRecord, {2});
    CHECK((Bytes(start.begin(), start.begin() + 3) == Bytes{0x16, 0x01, 0x02}));
    CHECK((Bytes(start.end() - 2, start.end()) == Le16(Crc16(Bytes{0x16, 0x01, 0x02}))));
    const Bytes nr = SettingPayload(kAttrNoiseReduction, {0});
    CHECK((Bytes(nr.begin(), nr.begin() + 3) == Bytes{0x05, 0x01, 0x00}));
    // The mic gain write as the Boya app sends it.
    CHECK((SettingPayload(kAttrMicGain, {18}) == Bytes{0x04, 0x01, 0x12, 0xC0, 0x5C}));
    Bytes st = Le32(7675904);
    const Bytes freeKb = Le32(7673856);
    st.insert(st.end(), freeKb.begin(), freeKb.end());
    st.push_back(0);
    st.push_back(0);
    Bytes tlv{0x15, (uint8_t)st.size()};
    tlv.insert(tlv.end(), st.begin(), st.end());
    const auto table = ParseTlv(tlv);
    const auto it = table.find(kAttrStorage);
    const auto parsed = ParseStorage(it == table.end() ? nullptr : &it->second);
    CHECK(parsed && parsed->totalKB == 7675904 && parsed->freeKB == 7673856);
    Bytes nonsense = Le32(10);
    const Bytes twenty = Le32(20);
    nonsense.insert(nonsense.end(), twenty.begin(), twenty.end());
    CHECK(!ParseStorage(&nonsense));  // free above total is nonsense
    const auto t = ParseTlv({0x01, 0x01, 0x47, 0x04, 0x01, 0x18, 0x15, 0x02, 0xAA});
    CHECK(t.count(kAttrMicGain) && t.at(kAttrMicGain) == Bytes{0x18});
    CHECK(t.count(kAttrBattery) && t.at(kAttrBattery) == Bytes{0x47});
    CHECK(!t.count(0x15));  // a cut-off entry is dropped
    CHECK_EQ(AttrText({' ', 'N', 'e', 'o', 0x00, ' '}), std::wstring(L"Neo"));
}

}  // namespace ather
