#pragma once
// Sound processing for meetings, the audio gallery and clean-up, on interleaved float samples. Pure C++ (no Windows
// headers): tested on its own.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ather {

struct PcmBuffer {
    int rate = 48000, channels = 1;
    std::vector<float> samples;  // interleaved
    size_t Frames() const { return channels > 0 ? samples.size() / (size_t)channels : 0; }
    double Seconds() const { return rate > 0 ? (double)Frames() / rate : 0; }
};

// Any rate and channel count to another (linear interpolation; mono is the mean, more channels repeat the last).
PcmBuffer Convert(const PcmBuffer& in, int rate, int channels);
// Convert in pieces, for files too long to hold at once: the same result as Convert over the whole.
class StreamConverter {
public:
    StreamConverter(int inRate, int inChannels, int outRate, int outChannels);
    // Appends the converted frames of `frames` more input frames to `out`. `last`: no more input follows.
    void Push(const float* in, size_t frames, std::vector<float>& out, bool last = false);

private:
    double step_, pos_ = 0;
    int inCh_, outCh_;
    std::vector<float> buf_;  // output channels, at the input rate, not yet used
};

// Sums buffers of the same rate and channels (the shorter ones padded with silence), softly limited to ±1.
PcmBuffer MixBuffers(const std::vector<const PcmBuffer*>& in);
// Above -3 dB, eases toward ±1 instead of clipping (what MixBuffers does to every sample).
float SoftLimit(float v);

// The loudest sample in each of `buckets` slices, square-root scaled to 0…1 (quiet speech still shows).
std::vector<float> PeaksOf(const PcmBuffer& b, int buckets);
// Loudness (RMS of the channels' mean) per `window` seconds.
std::vector<float> RmsLevels(const PcmBuffer& b, double window = 0.02);
// The kept spans [start, end) of `b`, joined, with `fadeMs` fades at each join so cuts don't click.
PcmBuffer JoinSpans(const PcmBuffer& b, const std::vector<std::pair<double, double>>& spans, double fadeMs = 10);
// 0…1 on a dB scale from -60 dBFS, for level meters.
float MeterLevel(const float* samples, size_t count);

}  // namespace ather
