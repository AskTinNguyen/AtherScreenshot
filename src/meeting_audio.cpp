#include "meeting_audio.h"

#include <algorithm>
#include <cmath>

#include "media.h"
#include "meeting_store.h"
#include "selftest.h"
#include "videoio.h"

namespace ather {

bool ReadPcm(const std::wstring& path, PcmBuffer* out) {
    out->samples.clear();
    return DecodeAudio(path, &out->rate, &out->channels, &out->samples) && out->rate > 0 && out->channels > 0;
}

// ---------- writing ----------

struct AacStreamWriter::Impl {
    Mp4Writer w;
    std::wstring path;
    int rate = 48000, channels = 2;
    int64_t frames = 0;
    bool ok = false;
    std::vector<int16_t> pcm;
};

AacStreamWriter::AacStreamWriter() : p_(std::make_unique<Impl>()) {}
AacStreamWriter::~AacStreamWriter() = default;
double AacStreamWriter::Seconds() const { return (double)p_->frames / p_->rate; }

static std::wstring HrMessage(HRESULT hr) {
    wchar_t msg[96];
    swprintf_s(msg, L"Can't write the audio (0x%08lX).", (unsigned long)hr);
    return msg;
}

bool AacStreamWriter::Begin(const std::wstring& path, int rate, int channels, std::wstring* error) {
    p_->path = path;
    p_->rate = rate;
    p_->channels = channels;
    DeleteFileW(path.c_str());
    const HRESULT hr = p_->w.Begin(path, 0, 0, 0, rate, channels, 0, false, 0, channels > 1 ? 128000 : 96000);
    p_->ok = SUCCEEDED(hr);
    if (!p_->ok && error) *error = HrMessage(hr);
    return p_->ok;
}

bool AacStreamWriter::Write(const float* samples, size_t frames) {
    if (!p_->ok) return false;
    const size_t step = (size_t)p_->rate;  // the encoder gets at most a second at a time
    for (size_t f = 0; f < frames && p_->ok; f += step) {
        const size_t k = std::min(step, frames - f), n = k * (size_t)p_->channels;
        p_->pcm.resize(n);
        const float* s = samples + f * (size_t)p_->channels;
        for (size_t i = 0; i < n; ++i) p_->pcm[i] = (int16_t)std::clamp((int)std::lround(s[i] * 32767.f), -32768, 32767);
        p_->ok = SUCCEEDED(p_->w.WriteAudio(p_->pcm.data(), (uint32_t)k, p_->frames * 10'000'000 / p_->rate));
        p_->frames += (int64_t)k;
    }
    return p_->ok;
}

bool AacStreamWriter::Finish(std::wstring* error) {
    HRESULT hr = p_->ok ? S_OK : E_FAIL;
    if (p_->ok && !p_->frames) hr = E_UNEXPECTED;
    const HRESULT fin = p_->w.Finalize();
    if (SUCCEEDED(hr)) hr = fin;
    if (FAILED(hr)) {
        DeleteFileW(p_->path.c_str());
        if (error) *error = !p_->frames ? L"The recording is empty." : HrMessage(hr);
        return false;
    }
    return true;
}

bool WriteAac(const std::wstring& path, const PcmBuffer& in, std::wstring* error) {
    // The AAC encoder takes 44.1 or 48 kHz, one or two channels.
    const int ch = std::clamp(in.channels, 1, 2);
    const PcmBuffer pcm = (in.rate == 48000 || in.rate == 44100) && in.channels == ch ? in : Convert(in, 48000, ch);
    AacStreamWriter w;
    if (!w.Begin(path, pcm.rate, ch, error)) return false;
    const bool wrote = w.Write(pcm.samples.data(), pcm.Frames());
    return w.Finish(error) && wrote;
}

bool WriteAacSafely(const std::wstring& path, const PcmBuffer& pcm, std::wstring* error) {
    const std::wstring part = path + L".part.m4a";
    if (!WriteAac(part, pcm, error)) return false;
    if (!MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part.c_str());
        if (error) *error = L"Can't replace " + FileNameOf(path) + L" (is it open somewhere?).";
        return false;
    }
    return true;
}

// ---------- reading in pieces ----------

namespace {

// One file converted to rate/channels, its frames queued until taken.
struct Source {
    AudioFileReader reader;
    std::unique_ptr<StreamConverter> conv;
    std::vector<float> fifo, buf;
    int channels = 2;
    bool eof = false;

    bool Open(const std::wstring& path, int rate, int ch) {
        channels = ch;
        if (!reader.Open(path)) return false;
        conv = std::make_unique<StreamConverter>(reader.Rate(), reader.Channels(), rate, ch);
        return true;
    }
    // Reads until at least `frames` are queued or the file ends.
    void Fill(size_t frames) {
        while (!eof && fifo.size() < frames * (size_t)channels) {
            if (reader.Read(buf)) {
                conv->Push(buf.data(), buf.size() / (size_t)reader.Channels(), fifo);
            } else {
                conv->Push(nullptr, 0, fifo, true);
                eof = true;
            }
        }
    }
    size_t Frames() const { return fifo.size() / (size_t)channels; }
    void Drop(size_t frames) { fifo.erase(fifo.begin(), fifo.begin() + (ptrdiff_t)(std::min(frames, Frames()) * (size_t)channels)); }
};

}  // namespace

bool StreamPcm(const std::wstring& path, int rate, int channels, const std::function<void(const float*, size_t)>& fn,
               const std::function<bool()>& cancelled) {
    Source s;
    if (!s.Open(path, rate, channels)) return false;
    while (!s.eof || s.Frames()) {
        if (cancelled && cancelled()) return false;
        s.Fill((size_t)rate);
        const size_t n = s.Frames();
        if (n) fn(s.fifo.data(), n);
        s.Drop(n);
    }
    return true;
}

bool FilePeaks(const std::wstring& path, int buckets, std::vector<float>* peaks, double* seconds) {
    constexpr int kRate = 8000;  // plenty for a picture of the sound
    AudioFileReader probe;
    if (!probe.Open(path)) return false;
    const double duration = probe.Duration();
    std::vector<float> raw((size_t)std::max(1, buckets), 0.f);
    size_t frame = 0;
    const double total = std::max(1.0, duration * kRate);
    const bool ok = StreamPcm(path, kRate, 1, [&](const float* s, size_t n) {
        for (size_t i = 0; i < n; ++i, ++frame) {
            const size_t k = std::min(raw.size() - 1, (size_t)((double)frame / total * (double)raw.size()));
            raw[k] = std::max(raw[k], std::fabs(s[i]));
        }
    });
    if (!ok) return false;
    const float top = std::max(0.05f, *std::max_element(raw.begin(), raw.end()));
    for (float& p : raw) p = std::min(1.f, std::sqrt(p / top));
    *peaks = std::move(raw);
    if (seconds) *seconds = duration > 0 ? duration : (double)frame / kRate;
    return true;
}

// ---------- meetings ----------

bool NeedsMix(const Meeting& m) {
    if (m.folder.empty() || FileExists(m.AudioPath())) return false;
    for (Speaker s : {Speaker::Others, Speaker::Me})
        if (FileExists(m.TrackPath(s))) return true;
    return false;
}

bool MixMeetingTracks(const Meeting& m, std::wstring* error) {
    constexpr int kRate = 48000;
    MeetingStore::UseFolder(m.id, true);  // a rename meanwhile keeps the folder where it is
    std::vector<std::unique_ptr<Source>> in;
    for (Speaker s : {Speaker::Others, Speaker::Me}) {
        auto src = std::make_unique<Source>();
        if (FileExists(m.TrackPath(s)) && src->Open(m.TrackPath(s), kRate, 2)) in.push_back(std::move(src));
    }
    bool ok = false;
    const std::wstring tmp = m.Path(L".mixing.m4a");
    AacStreamWriter w;
    if (in.empty()) {
        if (error) *error = L"The recording is empty.";
    } else if (w.Begin(tmp, kRate, 2, error)) {
        const float gain = in.size() > 1 ? 0.9f : 1.f;
        std::vector<float> mix;
        for (;;) {
            size_t n = 0;
            bool more = false;
            for (auto& s : in) {
                s->Fill(kRate);
                n = std::max(n, std::min<size_t>(kRate, s->Frames()));
                more = more || !s->eof || s->Frames();
            }
            if (!more || !n) break;
            mix.assign(n * 2, 0.f);
            for (auto& s : in) {
                const size_t k = std::min(n, s->Frames());  // a shorter track is padded with silence
                for (size_t i = 0; i < k * 2; ++i) mix[i] += s->fifo[i] * gain;
                s->Drop(k);
            }
            for (float& v : mix) v = SoftLimit(v);
            if (!w.Write(mix.data(), n)) break;
        }
        ok = w.Finish(error);
        if (ok && !MoveFileExW(tmp.c_str(), m.AudioPath().c_str(), MOVEFILE_REPLACE_EXISTING)) {
            ok = false;
            if (error) *error = L"Can't save meeting.m4a.";
        }
        DeleteFileW(tmp.c_str());
    }
    MeetingStore::UseFolder(m.id, false);
    return ok;
}

bool ExportSpans(const std::wstring& source, const std::vector<std::pair<double, double>>& spans, const std::wstring& out, std::wstring* error) {
    constexpr int kRate = 48000;
    AudioFileReader probe;
    if (!probe.Open(source)) {
        if (error) *error = L"Can't read " + FileNameOf(source) + L".";
        return false;
    }
    const int ch = std::clamp(probe.Channels(), 1, 2);
    const size_t fade = kRate / 100;  // 10 ms
    // Kept frame ranges, then walk the file once and copy what falls inside them.
    std::vector<std::pair<size_t, size_t>> keep;
    for (const auto& sp : spans) {
        const size_t a = (size_t)std::llround(std::max(0.0, sp.first) * kRate), b = (size_t)std::llround(std::max(0.0, sp.second) * kRate);
        if (b > a) keep.push_back({a, b});
    }
    const std::wstring part = out + L".part.m4a";
    AacStreamWriter w;
    if (!w.Begin(part, kRate, ch, error)) return false;
    size_t frame = 0, span = 0;
    std::vector<float> piece;
    const bool read = StreamPcm(source, kRate, ch, [&](const float* s, size_t n) {
        const size_t end = frame + n;
        while (span < keep.size() && keep[span].first < end) {
            const size_t a = std::max(keep[span].first, frame), b = std::min(keep[span].second, end);
            if (b > a) {
                piece.assign(s + (a - frame) * ch, s + (b - frame) * ch);
                const size_t len = keep[span].second - keep[span].first;
                const size_t f = std::min(fade, len / 2);
                for (size_t i = a; i < b; ++i) {  // fades at the joins, so cuts don't click
                    const size_t fromStart = i - keep[span].first, toEnd = keep[span].second - 1 - i;
                    float g = 1;
                    if (span > 0 && fromStart < f) g = std::min(g, (float)fromStart / (float)f);
                    if (span + 1 < keep.size() && toEnd < f) g = std::min(g, (float)toEnd / (float)f);
                    if (g < 1)
                        for (int c = 0; c < ch; ++c) piece[(i - a) * ch + c] *= g;
                }
                w.Write(piece.data(), b - a);
            }
            if (keep[span].second <= end) ++span;
            else break;
        }
        frame = end;
    });
    if (!read) {
        w.Finish(nullptr);
        if (error) *error = L"Can't read " + FileNameOf(source) + L".";
        return false;
    }
    if (!w.Finish(error)) return false;
    if (!MoveFileExW(part.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part.c_str());
        if (error) *error = L"Can't save " + FileNameOf(out) + L" (is it open somewhere?).";
        return false;
    }
    return true;
}

// ---------- tests ----------

ATHER_TEST(meeting_audio_streams_long_files_in_pieces) {
    const std::wstring dir = test::TempDir();
    // 5 s: a tone in the first half, quiet in the second.
    PcmBuffer b;
    b.rate = 44100;
    b.channels = 2;
    for (size_t i = 0; i < 5 * 44100; ++i) {
        const float v = i < 2 * 44100 ? 0.5f * (float)std::sin(2 * 3.14159265358979 * 440 * (double)i / 44100) : 0.f;
        b.samples.push_back(v);
        b.samples.push_back(v);
    }
    const std::wstring src = dir + L"\\tone.m4a";
    CHECK(WriteAac(src, b, nullptr));
    size_t frames = 0;
    CHECK(StreamPcm(src, 16000, 1, [&](const float*, size_t n) { frames += n; }));
    CHECK_NEAR((double)frames / 16000, 5.0, 0.1);
    std::vector<float> peaks;
    double secs = 0;
    CHECK(FilePeaks(src, 50, &peaks, &secs));
    CHECK_NEAR(secs, 5.0, 0.1);
    CHECK(peaks.size() == 50 && peaks[5] > 0.8f && peaks[45] < 0.1f);
    // Kept spans 0–1 s and 3–4.5 s: 2.5 s.
    const std::wstring out = dir + L"\\edited.m4a";
    CHECK(ExportSpans(src, {{0, 1}, {3, 4.5}}, out, nullptr));
    PcmBuffer e;
    CHECK(ReadPcm(out, &e));
    CHECK_NEAR(e.Seconds(), 2.5, 0.08);
    CHECK(!ExportSpans(dir + L"\\missing.m4a", {{0, 1}}, out, nullptr));
}

}  // namespace ather
