// "Clean up the sound" tests (SoundCleanupTests.swift): clipped peaks, the start click, "s" sounds and pops, and the
// chain's levels. Pure: these also run without Windows.
#include <algorithm>
#include <cmath>
#include <numeric>

#include "selftest.h"
#include "sound_cleanup.h"

namespace ather {
namespace {

using namespace sound_cleanup;

std::pair<std::vector<float>, std::vector<float>> Sine(float amp, float clip, size_t count = 4800) {
    std::vector<float> truth(count), clipped(count);
    for (size_t i = 0; i < count; ++i) {
        truth[i] = amp * (float)std::sin(2 * 3.141592653589793 * 220 * (double)i / 48000);
        clipped[i] = std::clamp(truth[i], -clip, clip);
    }
    return {clipped, truth};
}

float Rms(const std::vector<float>& x, size_t from) {
    double s = 0;
    for (size_t i = from; i < x.size(); ++i) s += (double)x[i] * x[i];
    return (float)std::sqrt(s / (double)(x.size() - from));
}

float MaxAbs(const std::vector<float>& x) {
    float m = 0;
    for (float v : x) m = std::max(m, std::fabs(v));
    return m;
}

}  // namespace

ATHER_TEST(sound_cleanup_declip_rebuilds_flattened_peaks) {
    auto [x, truth] = Sine(1.3f, 1.0f);
    const auto clipped = x;
    Repair(x, 0, 0.99f, true);
    CHECK(MaxAbs(x) > 1.2f);  // peaks come back above the ceiling
    float before = 0, after = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        before = std::max(before, std::fabs(clipped[i] - truth[i]));
        after = std::max(after, std::fabs(x[i] - truth[i]));
    }
    CHECK(after < before / 3);  // close to the wave that was cut off
}

// Streamed in pieces (runs across pieces), the same length comes out, the peaks rebuilt and halved.
ATHER_TEST(sound_cleanup_declip_streams_across_pieces) {
    const auto clipped = Sine(1.3f, 1.0f, 200000).first;
    CHECK(!Declipper::Needed(0.6f, 0));  // never reaches the ceiling: untouched
    CHECK(Declipper::Needed(MaxAbs(clipped), 0));
    Declipper d(1, 48000, MaxAbs(clipped), 0);
    std::vector<float> out, all;
    for (size_t at = 0; at < clipped.size(); at += 4093) {
        const size_t n = std::min<size_t>(4093, clipped.size() - at);
        d.Push(clipped.data() + at, n, out, false);
        all.insert(all.end(), out.begin(), out.end());
    }
    d.Push(nullptr, 0, out, true);
    all.insert(all.end(), out.begin(), out.end());
    CHECK_EQ(all.size(), clipped.size());
    CHECK(MaxAbs(all) / kDeclipHeadroom > 1.2f);
    // Two channels stay in step.
    std::vector<float> stereo;
    for (size_t i = 0; i < 20000; ++i) {
        stereo.push_back(clipped[i]);
        stereo.push_back(-clipped[i]);
    }
    Declipper d2(2, 48000, 1.0f, 0);
    std::vector<float> two;
    d2.Push(stereo.data(), 7001, out, false);
    two = out;
    d2.Push(stereo.data() + 7001 * 2, 20000 - 7001, out, true);
    two.insert(two.end(), out.begin(), out.end());
    CHECK_EQ(two.size(), stereo.size());
    bool mirrored = true;
    for (size_t i = 0; i + 1 < two.size(); i += 2) mirrored = mirrored && std::fabs(two[i] + two[i + 1]) < 1e-5f;
    CHECK(mirrored);
}

ATHER_TEST(sound_cleanup_start_click_is_found_only_when_there_is_one) {
    const double rate = 48000;
    std::vector<float> click(24000);
    for (size_t i = 0; i < click.size(); ++i) {
        const float t = (float)i / (float)rate;
        click[i] = t < 0.2f ? 0.3f * std::exp(-t * 25) * (float)std::sin((double)i * 0.9)
                   : t < 0.3f ? 0.0005f
                              : 0.1f * (float)std::sin(2 * 3.141592653589793 * 200 * (double)i / rate);
    }
    const size_t end = StartClickEnd(click, rate);
    CHECK(end > (size_t)(0.12 * rate));
    CHECK(end < (size_t)(0.32 * rate));  // stops before the voice
    for (size_t i = 0; i < click.size(); ++i) click[i] = (float)i / 24000 * 0.2f * (float)std::sin(2 * 3.141592653589793 * 200 * (double)i / rate);
    CHECK_EQ(StartClickEnd(click, rate), (size_t)0);  // speech getting louder: nothing to mute
    CHECK_EQ(StartClickEnd(std::vector<float>(24000, 0.f), rate), (size_t)0);  // silence
    // Muted, then faded back in.
    Declipper d(1, rate, 0.3f, 4800);
    std::vector<float> ones(9600, 0.5f), out;
    d.Push(ones.data(), ones.size(), out, true);
    CHECK(out.size() == 9600 && out[100] == 0.f && out[4799] == 0.f && std::fabs(out[9000] - 0.25f) < 1e-6f);
}

ATHER_TEST(sound_cleanup_tamer_softens_ess_and_pops_but_not_speech) {
    auto run = [](std::vector<float> x) {
        VoiceTamer t(48000);
        t.Process(x.data(), x.size());
        return x;
    };
    auto tone = [](float amp, double hz) {
        std::vector<float> v(9600);
        for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float)std::sin(2 * 3.141592653589793 * hz * (double)i / 48000);
        return v;
    };
    const auto voice = tone(0.2f, 220);
    CHECK_NEAR(Rms(run(voice), 4800), Rms(voice, 4800), 0.002);  // a plain voice is untouched
    const auto ess = tone(0.2f, 6000);
    CHECK(Rms(run(ess), 4800) < Rms(ess, 4800) * 0.7f);  // a harsh s is turned down
    const auto pop = tone(0.4f, 60);
    CHECK(Rms(run(pop), 4800) < Rms(pop, 4800) * 0.8f);  // a pop is turned down
}

// The chain keeps the length, evens out levels and leaves headroom (testChainKeepsLengthAndBringsLevelsUpWithHeadroom).
ATHER_TEST(sound_cleanup_chain_levels_and_headroom) {
    for (int channels : {1, 2}) {
        for (bool cleanup : {true, false}) {
            const size_t rate = 48000;
            std::vector<float> src;  // 1 s at 0.05, 0.5 s of silence, 1 s at 0.08
            for (size_t i = 0; i < rate * 5 / 2; ++i) {
                const float amp = i < rate ? 0.05f : i < rate * 3 / 2 ? 0.f : 0.08f;
                const float v = amp * (float)std::sin(2 * 3.141592653589793 * 220 * (double)i / rate);
                for (int c = 0; c < channels; ++c) src.push_back(v);
            }
            auto pass = [&](LoudnessMeter* meter, float gain) {
                EnhanceChain chain((float)rate, channels, cleanup);
                std::vector<float> x = src;
                for (size_t at = 0; at < x.size() / (size_t)channels; at += 4096) {
                    const size_t n = std::min<size_t>(4096, x.size() / (size_t)channels - at);
                    chain.Process(x.data() + at * (size_t)channels, n);
                }
                if (meter) meter->Add(x.data(), x.size());
                for (float& v : x) v *= gain;
                return x;
            };
            LoudnessMeter m;
            pass(&m, 1);
            const auto out = pass(nullptr, m.Gain());
            CHECK_EQ(out.size(), src.size());
            CHECK(MaxAbs(out) <= 0.891f);   // peaks never above -1 dBFS
            LoudnessMeter after;
            after.Add(out.data(), out.size());
            const double speech = std::sqrt(after.sumSq / (double)after.count);
            CHECK_NEAR(speech, 0.126, 0.02);  // speech at about -18 dBFS (it was about -26)
        }
    }
    LoudnessMeter silent;
    std::vector<float> zeros(1000, 0.f);
    silent.Add(zeros.data(), zeros.size());
    CHECK_EQ(silent.Gain(), 1.f);
}

}  // namespace ather
