#include "audio_dsp.h"

#include <algorithm>
#include <cmath>

#include "selftest.h"

namespace ather {

PcmBuffer Convert(const PcmBuffer& in, int rate, int channels) {
    PcmBuffer out;
    out.rate = rate;
    out.channels = channels;
    const size_t n = in.Frames();
    if (!n || in.channels <= 0 || in.rate <= 0) return out;
    // Channels first (at the source rate), then the rate.
    std::vector<float> ch;
    if (in.channels == channels) {
        ch = in.samples;
    } else {
        ch.resize(n * channels);
        for (size_t i = 0; i < n; ++i) {
            const float* f = &in.samples[i * in.channels];
            if (channels == 1) {
                float v = 0;
                for (int k = 0; k < in.channels; ++k) v += f[k];
                ch[i] = v / in.channels;
            } else {
                for (int c = 0; c < channels; ++c) ch[i * channels + c] = f[std::min(c, in.channels - 1)];
            }
        }
    }
    if (in.rate == rate) {
        out.samples = std::move(ch);
        return out;
    }
    const double step = (double)in.rate / rate;
    const size_t m = (size_t)std::floor((double)(n - 1) / step) + 1;
    out.samples.resize(m * channels);
    for (size_t j = 0; j < m; ++j) {
        const double pos = j * step;
        const size_t i = std::min((size_t)pos, n - 1);
        const size_t i2 = std::min(i + 1, n - 1);
        const float f = (float)(pos - (double)i);
        for (int c = 0; c < channels; ++c) out.samples[j * channels + c] = ch[i * channels + c] * (1 - f) + ch[i2 * channels + c] * f;
    }
    return out;
}

StreamConverter::StreamConverter(int inRate, int inChannels, int outRate, int outChannels)
    : step_((double)std::max(1, inRate) / std::max(1, outRate)), inCh_(std::max(1, inChannels)), outCh_(std::max(1, outChannels)) {}

void StreamConverter::Push(const float* in, size_t frames, std::vector<float>& out, bool last) {
    for (size_t i = 0; i < frames; ++i) {
        const float* f = in + i * inCh_;
        if (outCh_ == 1) {
            float v = 0;
            for (int k = 0; k < inCh_; ++k) v += f[k];
            buf_.push_back(v / (float)inCh_);
        } else {
            for (int c = 0; c < outCh_; ++c) buf_.push_back(f[std::min(c, inCh_ - 1)]);
        }
    }
    const size_t n = buf_.size() / outCh_;
    if (step_ == 1.0) {
        out.insert(out.end(), buf_.begin(), buf_.end());
        buf_.clear();
        return;
    }
    // Output frame j is at input position j * step; keep the frame under the position for the next piece.
    while (n && (pos_ + 1 < (double)n || (last && pos_ <= (double)(n - 1)))) {
        const size_t i = (size_t)pos_;
        const size_t i2 = std::min(i + 1, n - 1);
        const float k = (float)(pos_ - (double)i);
        for (int c = 0; c < outCh_; ++c) out.push_back(buf_[i * outCh_ + c] * (1 - k) + buf_[i2 * outCh_ + c] * k);
        pos_ += step_;
    }
    const size_t drop = std::min((size_t)pos_, n);
    buf_.erase(buf_.begin(), buf_.begin() + (ptrdiff_t)(drop * outCh_));
    pos_ -= (double)drop;
}

PcmBuffer MixBuffers(const std::vector<const PcmBuffer*>& in) {
    PcmBuffer out;
    if (in.empty()) return out;
    out.rate = in[0]->rate;
    out.channels = in[0]->channels;
    size_t len = 0;
    for (const auto* b : in) len = std::max(len, b->samples.size());
    out.samples.assign(len, 0.f);
    for (const auto* b : in)
        for (size_t i = 0; i < b->samples.size(); ++i) out.samples[i] += b->samples[i];
    for (float& v : out.samples) v = SoftLimit(v);  // two loud voices at once don't clip
    return out;
}

float SoftLimit(float v) {
    const float a = std::fabs(v);
    return a > 0.707f ? (v > 0 ? 1.f : -1.f) * (0.707f + (1 - 0.707f) * std::tanh((a - 0.707f) / (1 - 0.707f))) : v;
}

std::vector<float> PeaksOf(const PcmBuffer& b, int buckets) {
    std::vector<float> peaks((size_t)std::max(0, buckets), 0.f);
    const size_t n = b.Frames();
    if (!n || buckets <= 0) return peaks;
    for (size_t i = 0; i < n; ++i) {
        const size_t k = std::min((size_t)buckets - 1, (size_t)((double)i / n * buckets));
        for (int c = 0; c < b.channels; ++c) peaks[k] = std::max(peaks[k], std::fabs(b.samples[i * b.channels + c]));
    }
    const float top = std::max(0.05f, *std::max_element(peaks.begin(), peaks.end()));
    for (float& p : peaks) p = std::min(1.f, std::sqrt(p / top));
    return peaks;
}

std::vector<float> RmsLevels(const PcmBuffer& b, double window) {
    std::vector<float> out;
    const size_t per = std::max<size_t>(1, (size_t)std::llround(b.rate * window));
    double acc = 0;
    size_t k = 0;
    for (size_t i = 0, n = b.Frames(); i < n; ++i) {
        float v = 0;
        for (int c = 0; c < b.channels; ++c) v += b.samples[i * b.channels + c];
        v /= (float)b.channels;
        acc += (double)v * v;
        if (++k == per) {
            out.push_back((float)std::sqrt(acc / (double)k));
            acc = 0;
            k = 0;
        }
    }
    if (k > per / 2) out.push_back((float)std::sqrt(acc / (double)k));
    return out;
}

PcmBuffer JoinSpans(const PcmBuffer& b, const std::vector<std::pair<double, double>>& spans, double fadeMs) {
    PcmBuffer out;
    out.rate = b.rate;
    out.channels = b.channels;
    const size_t n = b.Frames(), fade = (size_t)std::llround(b.rate * fadeMs / 1000);
    for (size_t s = 0; s < spans.size(); ++s) {
        const size_t a = std::min(n, (size_t)std::llround(std::max(0.0, spans[s].first) * b.rate));
        const size_t e = std::min(n, (size_t)std::llround(std::max(0.0, spans[s].second) * b.rate));
        if (e <= a) continue;
        const size_t len = e - a, base = out.samples.size();
        out.samples.insert(out.samples.end(), b.samples.begin() + (ptrdiff_t)(a * b.channels), b.samples.begin() + (ptrdiff_t)(e * b.channels));
        const size_t f = std::min(fade, len / 2);
        for (size_t i = 0; i < f; ++i) {
            const float g = (float)i / (float)f;
            for (int c = 0; c < b.channels; ++c) {
                if (s > 0) out.samples[base + i * b.channels + c] *= g;                        // fade in after a join
                if (s + 1 < spans.size()) out.samples[base + (len - 1 - i) * b.channels + c] *= g;  // fade out before one
            }
        }
    }
    return out;
}

float MeterLevel(const float* samples, size_t count) {
    if (!count) return 0;
    double sum = 0;
    for (size_t i = 0; i < count; ++i) sum += (double)samples[i] * samples[i];
    const double db = 20 * std::log10(std::max(1e-6, std::sqrt(sum / (double)count)));
    return (float)std::clamp((db + 60) / 60, 0.0, 1.0);
}

// ---- tests ----

namespace {
PcmBuffer Tone(double secs, float amp, int rate = 48000, int channels = 1, double freq = 300) {
    PcmBuffer b;
    b.rate = rate;
    b.channels = channels;
    const size_t n = (size_t)(secs * rate);
    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < channels; ++c) b.samples.push_back(amp * (float)std::sin(2 * 3.14159265358979 * freq * (double)i / rate));
    return b;
}
}  // namespace

ATHER_TEST(audio_dsp_convert_mix_and_levels) {
    const PcmBuffer mono = Tone(1.0, 0.5f, 44100);
    const PcmBuffer st = Convert(mono, 48000, 2);
    CHECK_EQ(st.channels, 2);
    CHECK_NEAR(st.Seconds(), 1.0, 0.001);
    CHECK_NEAR(st.samples[200], st.samples[201], 1e-6);  // both channels the same
    const PcmBuffer back = Convert(st, 16000, 1);
    CHECK_NEAR(back.Seconds(), 1.0, 0.001);
    // Mixing pads the shorter and never clips.
    const PcmBuffer a = Tone(1.0, 0.9f), b = Tone(0.5, 0.9f);
    const PcmBuffer mix = MixBuffers({&a, &b});
    CHECK_EQ(mix.Frames(), a.Frames());
    CHECK(*std::max_element(mix.samples.begin(), mix.samples.end()) <= 1.0f);
    // Peaks and levels.
    PcmBuffer quietLoud = Tone(1.0, 0.001f);
    const PcmBuffer loud = Tone(1.0, 0.5f);
    quietLoud.samples.insert(quietLoud.samples.end(), loud.samples.begin(), loud.samples.end());
    const auto peaks = PeaksOf(quietLoud, 100);
    CHECK(peaks.size() == 100 && peaks[10] < 0.2f && peaks[90] > 0.9f);
    const auto rms = RmsLevels(quietLoud, 0.02);
    CHECK_EQ(rms.size(), 100u);
    CHECK(rms[10] < 0.01f && rms[90] > 0.3f);
    CHECK(MeterLevel(loud.samples.data(), loud.samples.size()) > 0.8f);
    CHECK_EQ(MeterLevel(nullptr, 0), 0.f);
}

ATHER_TEST(audio_dsp_stream_converter_matches_convert) {
    const PcmBuffer in = Tone(1.3, 0.5f, 44100, 2);
    for (const auto& to : std::vector<std::pair<int, int>>{{48000, 2}, {16000, 1}, {44100, 1}, {48000, 1}}) {
        const PcmBuffer whole = Convert(in, to.first, to.second);
        StreamConverter sc(in.rate, in.channels, to.first, to.second);
        std::vector<float> out;
        const size_t piece = 1000;
        for (size_t f = 0; f < in.Frames(); f += piece) {
            const size_t k = std::min(piece, in.Frames() - f);
            sc.Push(&in.samples[f * in.channels], k, out, f + k >= in.Frames());
        }
        CHECK_EQ(out.size(), whole.samples.size());
        float worst = 0;
        for (size_t i = 0; i < std::min(out.size(), whole.samples.size()); ++i) worst = std::max(worst, std::fabs(out[i] - whole.samples[i]));
        CHECK(worst < 1e-4f);
    }
}

ATHER_TEST(audio_dsp_join_spans_fades_at_joins) {
    const PcmBuffer b = Tone(7.0, 0.4f);
    const PcmBuffer j = JoinSpans(b, {{0, 2}, {4, 5.5}});
    CHECK_NEAR(j.Seconds(), 3.5, 0.001);
    const size_t join = 2 * 48000;
    CHECK(std::fabs(j.samples[join - 1]) < 0.01f && std::fabs(j.samples[join]) < 0.01f);  // faded to silence at the join
    CHECK_EQ(JoinSpans(b, {}).Frames(), 0u);
}

}  // namespace ather
