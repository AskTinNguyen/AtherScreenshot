#pragma once
// The sound chain behind "Clean up the sound" and "Edited audio, enhanced" (MeetingEdit.swift's Enhance, Declip and
// VoiceTamer): clipped peaks rebuilt and a recorder's start click muted, a rumble filter and tone, a compressor, a
// limiter, softened "s" sounds and breath pops, then one gain for the whole file (speech near -18 dBFS, peaks never
// above -1 dBFS). The Mac also runs Apple's voice isolation; Windows has no offline voice-isolation API, so that stage
// is left out (DECISIONS D22). Pure C++ (tested without Windows); the file passes are in meeting_cleanup.cpp.
#include <cstddef>
#include <vector>

namespace ather {
namespace sound_cleanup {

// ---------- clipped peaks and the start click (Declip) ----------

constexpr float kDeclipHeadroom = 0.5f;  // rebuilt peaks rise above full scale, so the whole file is halved
// Where a recorder's start click (loud at the very start, dying away) ends, in frames, or 0 when there is none. `x`
// is the first half second of one channel.
size_t StartClickEnd(const std::vector<float>& x, double rate);
// Redraws each run at or above `threshold` in x[from…] as the curve through two samples on either side. Returns where
// it stopped: a run whose far side isn't in `x` yet waits (unless `final`).
size_t Repair(std::vector<float>& x, size_t from, float threshold, bool final);

// Declip over a stream: interleaved pieces in, the repaired (and halved, start-click-muted) frames out, a little later.
class Declipper {
public:
    // `clipped`: the file reaches full scale (its peak, at least 0.97); `muteEnd` from StartClickEnd.
    Declipper(int channels, double rate, float peak, size_t muteEnd);
    // Appends `frames` and moves what's ready into `out` (replacing it). `final` flushes the rest.
    void Push(const float* interleaved, size_t frames, std::vector<float>& out, bool final);
    static bool Needed(float peak, size_t muteEnd) { return peak >= 0.97f || muteEnd > 0; }

private:
    void Flush(size_t count, std::vector<float>& out);
    int channels_;
    float threshold_;
    size_t muteEnd_, fade_, written_ = 0, scanFrom_ = 2;
    std::vector<std::vector<float>> pending_;
};

// ---------- filters ----------

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    float Run(float x) {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
    // RBJ cookbook filters.
    static Biquad HighPass(float f, float q, float rate);
    static Biquad LowPass(float f, float q, float rate);
    static Biquad BandPass(float f, float q, float rate);
    static Biquad Peaking(float f, float octaves, float gainDb, float rate);
};

// Softens harsh "s" sounds and breath pops: when the band around 6 kHz, or the band below 150 Hz, suddenly carries
// most of the sound, that band is turned down for the moment. Ordinary speech is left alone. One channel.
class VoiceTamer {
public:
    explicit VoiceTamer(float rate);
    void Process(float* d, size_t n, size_t stride = 1);
    size_t tamedEss = 0, tamedPops = 0;  // samples turned down (tests)

private:
    float Follow(float env, float v) const { return env + (v > env ? attack_ : release_) * (v - env); }
    Biquad ess_, pop_;
    float envAll_ = 0, envEss_ = 0, envPop_ = 0, attack_, release_;
};

// ---------- the chain ----------

// Rumble filter and tone → compressor → limiter (→ "s" and pop tamer), one state per channel. `cleanup`: the
// "Clean up the sound" variant (less boxiness, the tamer); without it, the export's "enhanced" variant.
class EnhanceChain {
public:
    EnhanceChain(float rate, int channels, bool cleanup);
    void Process(float* interleaved, size_t frames);

private:
    struct Channel {
        Biquad rumble, presence, box;
        float compEnv = 0, limEnv = 0;
    };
    float rate_;
    int channels_;
    bool cleanup_;
    float compAttack_, compRelease_, limAttack_, limRelease_;
    std::vector<Channel> ch_;
    std::vector<VoiceTamer> tamers_;
};

// Loudness of what the chain wrote: the peak and the speech (samples above the silence between words).
struct LoudnessMeter {
    float peak = 0;
    double sumSq = 0;
    size_t count = 0;
    void Add(const float* s, size_t n);
    // One gain for the whole file: speech at about -18 dBFS RMS, peaks never above -1 dBFS, at most 16×.
    float Gain() const;
};

}  // namespace sound_cleanup
}  // namespace ather
