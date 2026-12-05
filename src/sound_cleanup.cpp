#include "sound_cleanup.h"

#include <algorithm>
#include <cmath>

namespace ather {
namespace sound_cleanup {

namespace {
constexpr float kPi = 3.14159265358979f;
float Db(float v) { return 20.f * std::log10(std::max(v, 1e-9f)); }
}  // namespace

// ---------- Declip ----------

size_t StartClickEnd(const std::vector<float>& x, double rate) {
    const size_t block = std::max<size_t>(1, (size_t)(rate / 100));  // 10 ms
    std::vector<float> levels;
    for (size_t s = 0; s + block <= x.size(); s += block) {
        float e = 0;
        for (size_t i = s; i < s + block; ++i) e += x[i] * x[i];
        levels.push_back(10.f * std::log10(e / (float)block + 1e-12f));
    }
    if (levels.size() < 6) return 0;
    const float first = std::max(levels[0], levels[1]);
    size_t end = 1;
    while (end + 1 < std::min<size_t>(levels.size(), 40) && levels[end + 1] <= levels[end] + 2) ++end;  // dying away (≤ 400 ms)
    if (first - levels[end] < 9 || first <= -50) return 0;
    return (end + 1) * block;
}

size_t Repair(std::vector<float>& x, size_t from, float threshold, bool final) {
    const size_t n = x.size();
    size_t i = std::max<size_t>(2, from);
    while (i < n) {
        if (std::fabs(x[i]) < threshold) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < n && std::fabs(x[j]) >= threshold) ++j;
        if (j + 2 > n) return final ? n : i;  // its far side isn't here yet
        if (j - i <= 240) {  // up to 5 ms: longer runs aren't a clipped peak
            const float a = (float)i - 2, b = (float)i - 1, c = (float)j, d = (float)j + 1;
            const float ya = x[i - 2], yb = x[i - 1], yc = x[j], yd = x[j + 1];
            for (size_t k = i; k < j; ++k) {
                const float t = (float)k;
                const float f = ya * (t - b) * (t - c) * (t - d) / ((a - b) * (a - c) * (a - d)) +
                                yb * (t - a) * (t - c) * (t - d) / ((b - a) * (b - c) * (b - d)) +
                                yc * (t - a) * (t - b) * (t - d) / ((c - a) * (c - b) * (c - d)) +
                                yd * (t - a) * (t - b) * (t - c) / ((d - a) * (d - b) * (d - c));
                if ((f > 0) == (x[k] > 0) && std::fabs(f) > std::fabs(x[k])) x[k] = std::clamp(f, -1 / kDeclipHeadroom, 1 / kDeclipHeadroom);
            }
        }
        i = j;
    }
    return n;
}

Declipper::Declipper(int channels, double rate, float peak, size_t muteEnd)
    : channels_(std::max(1, channels)),
      threshold_(peak >= 0.97f ? peak * 0.99f : INFINITY),
      muteEnd_(muteEnd),
      fade_(std::max<size_t>(1, (size_t)(rate / 50))),  // 20 ms back in
      pending_((size_t)std::max(1, channels)) {}

void Declipper::Flush(size_t count, std::vector<float>& out) {
    const size_t base = out.size() / (size_t)channels_;
    out.resize((base + count) * (size_t)channels_);
    for (size_t i = 0; i < count; ++i) {
        const size_t at = written_ + i;
        const float g = at < muteEnd_ ? 0.f
                        : at < muteEnd_ + fade_ ? 0.5f - 0.5f * std::cos(kPi * (float)(at - muteEnd_) / (float)fade_)
                                                : 1.f;
        for (int c = 0; c < channels_; ++c) out[(base + i) * (size_t)channels_ + (size_t)c] = pending_[(size_t)c][i] * kDeclipHeadroom * g;
    }
    for (auto& p : pending_) p.erase(p.begin(), p.begin() + (ptrdiff_t)count);
    written_ += count;
}

void Declipper::Push(const float* interleaved, size_t frames, std::vector<float>& out, bool final) {
    out.clear();
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels_; ++c) pending_[(size_t)c].push_back(interleaved[i * (size_t)channels_ + (size_t)c]);
    size_t stop = pending_[0].size();
    for (auto& p : pending_) stop = std::min(stop, Repair(p, scanFrom_, threshold_, final));
    if (final) {
        Flush(pending_[0].size(), out);
    } else {
        Flush(stop > 2 ? stop - 2 : 0, out);
        scanFrom_ = std::min<size_t>(2, stop);
    }
}

// ---------- filters ----------

Biquad Biquad::HighPass(float f, float q, float rate) {
    const float w = 2 * kPi * f / rate, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha, c = std::cos(w);
    return {(1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - alpha) / a0};
}

Biquad Biquad::LowPass(float f, float q, float rate) {
    const float w = 2 * kPi * f / rate, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha, c = std::cos(w);
    return {(1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - alpha) / a0};
}

Biquad Biquad::BandPass(float f, float q, float rate) {
    const float w = 2 * kPi * f / rate, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    return {alpha / a0, 0, -alpha / a0, -2 * std::cos(w) / a0, (1 - alpha) / a0};
}

Biquad Biquad::Peaking(float f, float octaves, float gainDb, float rate) {
    const float A = std::pow(10.f, gainDb / 40), w = 2 * kPi * f / rate, s = std::sin(w), c = std::cos(w);
    const float alpha = s * std::sinh(std::log(2.f) / 2 * octaves * w / s);
    const float a0 = 1 + alpha / A;
    return {(1 + alpha * A) / a0, -2 * c / a0, (1 - alpha * A) / a0, -2 * c / a0, (1 - alpha / A) / a0};
}

VoiceTamer::VoiceTamer(float rate)
    : ess_(Biquad::BandPass(std::min(6000.f, rate * 0.4f), 1.2f, rate)),
      pop_(Biquad::LowPass(150, 0.7f, rate)),
      attack_(1 - std::exp(-1 / (0.001f * rate))),
      release_(1 - std::exp(-1 / (0.06f * rate))) {}

void VoiceTamer::Process(float* d, size_t n, size_t stride) {
    for (size_t i = 0; i < n; ++i) {
        float& v = d[i * stride];
        const float x = v, s = ess_.Run(x), p = pop_.Run(x);
        envAll_ = Follow(envAll_, std::fabs(x));
        envEss_ = Follow(envEss_, std::fabs(s));
        envPop_ = Follow(envPop_, std::fabs(p));
        float y = x;
        if (envAll_ > 1e-4f) {
            if (envEss_ > 0.45f * envAll_) {  // a sibilant: the band down to about 45 % of the whole, never below 35 %
                y -= s * (1 - std::max(0.35f, 0.45f * envAll_ / envEss_));
                ++tamedEss;
            }
            if (envPop_ > 0.8f * envAll_ && envPop_ > 0.02f) {  // a breath pop: mostly below 150 Hz, and loud
                y -= p * (1 - std::max(0.25f, 0.5f * envAll_ / envPop_));
                ++tamedPops;
            }
        }
        v = y;
    }
}

// ---------- the chain ----------

EnhanceChain::EnhanceChain(float rate, int channels, bool cleanup)
    : rate_(rate),
      channels_(std::max(1, channels)),
      cleanup_(cleanup),
      compAttack_(1 - std::exp(-1 / (0.005f * rate))),
      compRelease_(1 - std::exp(-1 / (0.12f * rate))),
      limAttack_(1 - std::exp(-1 / (0.008f * rate))),
      limRelease_(1 - std::exp(-1 / (0.06f * rate))) {
    for (int c = 0; c < channels_; ++c) {
        Channel ch;
        ch.rumble = Biquad::HighPass(80, 0.7071f, rate);                // rumble, desk knocks, hum below speech
        ch.presence = Biquad::Peaking(3000, 1.5f, 2, rate);             // a little presence, so voices read clearly
        ch.box = Biquad::Peaking(300, 1, cleanup ? -2.f : 0.f, rate);   // less boxiness from small rooms and mics
        ch_.push_back(ch);
        if (cleanup) tamers_.emplace_back(rate);
    }
}

void EnhanceChain::Process(float* s, size_t frames) {
    // Compressor: above -26 dBFS, 3:1. Limiter: rounds peaks off above 0.95 with a slow attack, rather than crunching them.
    constexpr float kThresholdDb = -26, kRatio = 3, kCeiling = 0.95f;
    for (int c = 0; c < channels_; ++c) {
        Channel& ch = ch_[(size_t)c];
        for (size_t i = 0; i < frames; ++i) {
            float& v = s[i * (size_t)channels_ + (size_t)c];
            float x = ch.presence.Run(ch.rumble.Run(v));
            if (cleanup_) x = ch.box.Run(x);
            const float a = std::fabs(x);
            ch.compEnv += (a > ch.compEnv ? compAttack_ : compRelease_) * (a - ch.compEnv);
            const float over = Db(ch.compEnv) - kThresholdDb;
            if (over > 0) x *= std::pow(10.f, -over * (1 - 1 / kRatio) / 20);
            const float b = std::fabs(x);
            ch.limEnv += (b > ch.limEnv ? limAttack_ : limRelease_) * (b - ch.limEnv);
            if (ch.limEnv > kCeiling) x *= kCeiling / ch.limEnv;
            v = x;
        }
        if (cleanup_) tamers_[(size_t)c].Process(s + c, frames, (size_t)channels_);
    }
}

void LoudnessMeter::Add(const float* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const float a = std::fabs(s[i]);
        peak = std::max(peak, a);
        if (a > 0.003f) {  // speech, not the silence between
            sumSq += (double)a * a;
            ++count;
        }
    }
}

float LoudnessMeter::Gain() const {
    const float rms = count ? (float)std::sqrt(sumSq / (double)count) : 0.f;
    return rms > 0 ? std::min({0.126f / rms, 0.89f / std::max(peak, 0.0001f), 16.f}) : 1.f;
}

}  // namespace sound_cleanup
}  // namespace ather
