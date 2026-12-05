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
// Sums buffers of the same rate and channels (the shorter ones padded with silence), softly limited to ±1.
PcmBuffer MixBuffers(const std::vector<const PcmBuffer*>& in);
// The loudest sample in each of `buckets` slices, square-root scaled to 0…1 (quiet speech still shows).
std::vector<float> PeaksOf(const PcmBuffer& b, int buckets);
// Loudness (RMS of the channels' mean) per `window` seconds.
std::vector<float> RmsLevels(const PcmBuffer& b, double window = 0.02);
// The kept spans [start, end) of `b`, joined, with `fadeMs` fades at each join so cuts don't click.
PcmBuffer JoinSpans(const PcmBuffer& b, const std::vector<std::pair<double, double>>& spans, double fadeMs = 10);
// 0…1 on a dB scale from -60 dBFS, for level meters.
float MeterLevel(const float* samples, size_t count);

}  // namespace ather
