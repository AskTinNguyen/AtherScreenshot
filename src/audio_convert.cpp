#include "audio_convert.h"

#include "common.h"  // first: Windows without min/max macros

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include "json.h"
#include "media.h"
#include "meeting_audio.h"
#include "meeting_store.h"
#include "selftest.h"
#include "videoio.h"

using Microsoft::WRL::ComPtr;

namespace ather {

const wchar_t* AudioFormatKey(AudioFormat f) {
    switch (f) {
        case AudioFormat::M4a: return L"m4a";
        case AudioFormat::Wav: return L"wav";
        case AudioFormat::Flac: return L"flac";
        case AudioFormat::Original: return L"original";
    }
    return L"m4a";
}

const wchar_t* AudioFormatLabel(AudioFormat f) {
    switch (f) {
        case AudioFormat::M4a: return L"M4A (AAC): small, plays everywhere";
        case AudioFormat::Wav: return L"WAV: uncompressed, for audio editors";
        case AudioFormat::Flac: return L"FLAC: lossless, half the size of WAV";
        case AudioFormat::Original: return L"Original from the recorder (.ogg, Opus)";
    }
    return L"";
}

std::optional<AudioFormat> AudioFormatFromKey(const std::wstring& key) {
    for (AudioFormat f : {AudioFormat::M4a, AudioFormat::Wav, AudioFormat::Flac, AudioFormat::Original})
        if (key == AudioFormatKey(f)) return f;
    return std::nullopt;
}

namespace {

constexpr wchar_t kOriginalName[] = L"recorder.ogg";

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetFullPathNameW(p.c_str(), (DWORD)std::size(buf), buf, nullptr);
    return n && n < std::size(buf) ? std::wstring(buf, n) : p;
}

std::wstring ExtensionOf(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.'), slash = path.find_last_of(L"\\/");
    return dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash) ? L"" : path.substr(dot + 1);
}

std::wstring Ext(AudioFormat f, const std::wstring& original) {
    if (f != AudioFormat::Original) return AudioFormatKey(f);
    const std::wstring e = ExtensionOf(original);
    return e.empty() ? L"ogg" : e;
}

// Windows' FLAC media types (mfapi.h/mfidl.h in newer SDKs; spelled out so older ones build).
const GUID kFlacSubtype = {0x0000F1AC, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
const GUID kFlacContainer = {0x31344AA3, 0x05A9, 0x42B5, {0x90, 0x1B, 0x8E, 0x9D, 0x42, 0x57, 0xF7, 0x5E}};

// Interleaved float to 16-bit.
void ToInt16(const float* s, size_t n, std::vector<int16_t>& out) {
    out.resize(n);
    for (size_t i = 0; i < n; ++i) out[i] = (int16_t)std::clamp((int)std::lround(s[i] * 32767.f), -32768, 32767);
}

// A 16-bit PCM WAV file, written as it streams; the sizes are filled in at the end.
class WavWriter {
public:
    ~WavWriter() {
        if (f_) fclose(f_);
    }
    bool Begin(const std::wstring& path, int rate, int channels) {
        rate_ = rate;
        channels_ = channels;
        if (_wfopen_s(&f_, path.c_str(), L"wb") || !f_) return false;
        return Header(0);
    }
    bool Write(const float* s, size_t frames) {
        ToInt16(s, frames * (size_t)channels_, pcm_);
        const size_t bytes = pcm_.size() * 2;
        if (fwrite(pcm_.data(), 1, bytes, f_) != bytes) return false;
        data_ += bytes;
        return true;
    }
    bool Finish() {
        if (!f_ || data_ > 0xFFFFFFF0ull) return false;
        const bool ok = fseek(f_, 0, SEEK_SET) == 0 && Header((uint32_t)data_) && fclose(f_) == 0;
        f_ = nullptr;
        return ok;
    }

private:
    bool Header(uint32_t data) {
        auto u32 = [](uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); };
        auto u16 = [](uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); };
        uint8_t h[44];
        std::memcpy(h, "RIFF", 4);
        u32(h + 4, 36 + data);
        std::memcpy(h + 8, "WAVEfmt ", 8);
        u32(h + 16, 16);
        u16(h + 20, 1);
        u16(h + 22, (uint16_t)channels_);
        u32(h + 24, (uint32_t)rate_);
        u32(h + 28, (uint32_t)(rate_ * channels_ * 2));
        u16(h + 32, (uint16_t)(channels_ * 2));
        u16(h + 34, 16);
        std::memcpy(h + 36, "data", 4);
        u32(h + 40, data);
        return fwrite(h, 1, 44, f_) == 44;
    }
    FILE* f_ = nullptr;
    int rate_ = 48000, channels_ = 2;
    uint64_t data_ = 0;
    std::vector<int16_t> pcm_;
};

// FLAC through Media Foundation's Sink Writer (Windows' FLAC encoder and container), fed 16-bit PCM.
class FlacWriter {
public:
    HRESULT Begin(const std::wstring& path, int rate, int channels) {
        EnsureMediaFoundation();
        rate_ = rate;
        channels_ = channels;
        ComPtr<IMFAttributes> attr;
        ComPtr<IMFMediaType> out, in;
        HRESULT hr = MFCreateAttributes(&attr, 1);
        if (SUCCEEDED(hr)) hr = attr->SetGUID(MF_TRANSCODE_CONTAINERTYPE, kFlacContainer);
        if (SUCCEEDED(hr)) hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attr.Get(), &w_);
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&out);
        if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_SUBTYPE, kFlacSubtype);
        if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels);
        if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (SUCCEEDED(hr)) hr = w_->AddStream(out.Get(), &stream_);
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&in);
        if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels);
        if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 2);
        if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * channels * 2);
        if (SUCCEEDED(hr)) hr = w_->SetInputMediaType(stream_, in.Get(), nullptr);
        if (SUCCEEDED(hr)) hr = w_->BeginWriting();
        if (FAILED(hr)) w_.Reset();
        return hr;
    }
    HRESULT Write(const float* s, size_t frames) {
        if (!w_) return E_UNEXPECTED;
        ToInt16(s, frames * (size_t)channels_, pcm_);
        const DWORD bytes = (DWORD)(pcm_.size() * 2);
        ComPtr<IMFMediaBuffer> buf;
        ComPtr<IMFSample> sample;
        HRESULT hr = MFCreateMemoryBuffer(bytes, &buf);
        BYTE* p = nullptr;
        if (SUCCEEDED(hr)) hr = buf->Lock(&p, nullptr, nullptr);
        if (SUCCEEDED(hr)) {
            std::memcpy(p, pcm_.data(), bytes);
            buf->Unlock();
            hr = buf->SetCurrentLength(bytes);
        }
        if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
        if (SUCCEEDED(hr)) hr = sample->AddBuffer(buf.Get());
        if (SUCCEEDED(hr)) hr = sample->SetSampleTime(frames_ * 10'000'000 / rate_);
        if (SUCCEEDED(hr)) hr = sample->SetSampleDuration((LONGLONG)frames * 10'000'000 / rate_);
        if (SUCCEEDED(hr)) hr = w_->WriteSample(stream_, sample.Get());
        frames_ += (LONGLONG)frames;
        return hr;
    }
    HRESULT Finish() {
        if (!w_) return E_UNEXPECTED;
        const HRESULT hr = w_->Finalize();
        w_.Reset();
        return hr;
    }

private:
    ComPtr<IMFSinkWriter> w_;
    DWORD stream_ = 0;
    int rate_ = 48000, channels_ = 2;
    LONGLONG frames_ = 0;
    std::vector<int16_t> pcm_;
};

// Writes `src` as `f` to `dst` (no temporary file here).
bool WriteAs(const std::wstring& src, AudioFormat f, const std::wstring& dst, std::wstring* error) {
    if (f == AudioFormat::Original) {
        if (CopyFileW(src.c_str(), dst.c_str(), FALSE)) return true;
        if (error) *error = L"Can't copy " + FileNameOf(src) + L".";
        return false;
    }
    int rate = 0, channels = 0;
    {
        AudioFileReader probe;
        if (!probe.Open(src)) {
            if (error) *error = L"Can't read " + FileNameOf(src) + L".";
            return false;
        }
        rate = probe.Rate();
        channels = probe.Channels();
    }
    if (f == AudioFormat::M4a) {
        // The AAC encoder takes 44.1 or 48 kHz, one or two channels.
        const int r = rate == 44100 || rate == 48000 ? rate : 48000, ch = std::clamp(channels, 1, 2);
        AacStreamWriter w;
        if (!w.Begin(dst, r, ch, error)) return false;
        bool ok = true;
        const bool read = StreamPcm(src, r, ch, [&](const float* s, size_t n) { ok = ok && w.Write(s, n); });
        if (!w.Finish(error) || !ok || !read) {
            if (error && error->empty()) *error = L"Can't write " + FileNameOf(dst) + L".";
            return false;
        }
        return true;
    }
    if (f == AudioFormat::Wav) {
        WavWriter w;
        bool ok = w.Begin(dst, rate, channels);
        const bool read = ok && StreamPcm(src, rate, channels, [&](const float* s, size_t n) { ok = ok && w.Write(s, n); });
        ok = w.Finish() && ok && read;
        if (!ok && error) *error = L"Can't write " + FileNameOf(dst) + L".";
        return ok;
    }
    // FLAC: Windows' encoder takes one or two channels.
    const int ch = std::clamp(channels, 1, 2);
    FlacWriter w;
    HRESULT hr = w.Begin(dst, rate, ch);
    const bool read = SUCCEEDED(hr) && StreamPcm(src, rate, ch, [&](const float* s, size_t n) {
                          if (SUCCEEDED(hr)) hr = w.Write(s, n);
                      });
    const HRESULT fin = w.Finish();
    if (SUCCEEDED(hr)) hr = fin;
    if (FAILED(hr) || !read) {
        if (error) {
            wchar_t msg[96];
            swprintf_s(msg, L"Can't write FLAC here (0x%08lX).", (unsigned long)hr);
            *error = msg;
        }
        return false;
    }
    return true;
}

}  // namespace

bool FlacAvailable() {
    static std::once_flag once;
    static bool available = false;
    std::call_once(once, [] {
        // Wherever it's asked from: on a thread of its own, with COM, so the caller's apartment doesn't matter.
        std::thread([] {
            const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            wchar_t dir[MAX_PATH];
            GetTempPathW(MAX_PATH, dir);
            const std::wstring path = std::wstring(dir) + L"ather-flac-check-" + NewUuid() + L".flac";
            FlacWriter w;
            std::vector<float> silence(4800 * 2, 0.f);
            available = SUCCEEDED(w.Begin(path, 48000, 2)) && SUCCEEDED(w.Write(silence.data(), 4800)) && SUCCEEDED(w.Finish());
            DeleteFileW(path.c_str());
            if (SUCCEEDED(co)) CoUninitialize();
        }).join();
    });
    return available;
}

std::vector<AudioFormat> AudioFormatsFor(const Meeting& m) {
    std::vector<AudioFormat> out{AudioFormat::M4a, AudioFormat::Wav};
    if (FlacAvailable()) out.push_back(AudioFormat::Flac);
    if (!audio_convert::Original(m).empty()) out.push_back(AudioFormat::Original);
    return out;
}

namespace audio_convert {

bool IsReservedName(const std::wstring& fileName) {
    static const wchar_t* kReserved[] = {L"meeting.m4a", L"clean.m4a", L"edited.m4a", kOriginalName,
                                         L"meeting.json", L"transcript.md", L"transcript.json", L"edited.md"};
    const std::wstring n = Lower(fileName);
    for (const wchar_t* r : kReserved)
        if (n == r) return true;
    return false;
}

std::wstring Original(const Meeting& m) {
    const std::wstring p = m.Path(kOriginalName);
    return FileExists(p) ? p : L"";
}

std::wstring Source(const Meeting& m) {
    if (m.cleanSound && FileExists(m.CleanPath())) return m.CleanPath();
    const std::wstring o = Original(m);
    return o.empty() ? PlayablePath(m) : o;
}

std::wstring Destination(const Meeting& m, const std::wstring& ext) {
    std::wstring base = SanitizeFileName(m.title);
    while (!base.empty() && (base.back() == L' ' || base.back() == L'.')) base.pop_back();  // Windows drops these
    while (!base.empty() && base.front() == L' ') base.erase(0, 1);
    if (base.empty() || base[0] == L'.') base = L"Recording";
    std::wstring name = base + L"." + ext;
    if (IsReservedName(name)) name = base + L" (saved)." + ext;
    return m.Path(name.c_str());
}

bool Convert(const std::wstring& src, AudioFormat f, const std::wstring& dst, std::wstring* error) {
    if (Lower(FullPath(src)) == Lower(FullPath(dst))) {
        if (error) *error = L"Can't save the recording over itself.";
        return false;
    }
    const size_t slash = dst.find_last_of(L"\\/");
    const std::wstring dir = slash == std::wstring::npos ? L"." : dst.substr(0, slash);
    const std::wstring ext = ExtensionOf(dst);
    const std::wstring tmp = dir + L"\\.saving-" + NewUuid() + (ext.empty() ? L"" : L"." + ext);
    std::wstring err;
    bool ok = WriteAs(src, f, tmp, &err);
    if (ok && !MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        ok = false;
        err = L"Can't replace " + FileNameOf(dst) + L" (is it open somewhere?).";
    }
    DeleteFileW(tmp.c_str());
    if (!ok && error) *error = err.empty() ? L"Can't write " + FileNameOf(dst) + L"." : err;
    return ok;
}

bool Save(const Meeting& m, AudioFormat f, std::wstring* out, std::wstring* error) {
    const std::wstring orig = Original(m);
    if (f == AudioFormat::Original && orig.empty()) {
        if (error) *error = L"This recording has no original recorder file.";
        return false;
    }
    const std::wstring dst = Destination(m, Ext(f, orig));
    const std::wstring src = f == AudioFormat::Original ? orig : Source(m);
    std::wstring err;
    bool ok = Convert(src, f, dst, &err);
    // Windows may have no Opus decoder for a recorder's original: the meeting's own audio is the same recording.
    if (!ok && f != AudioFormat::Original && src == orig && FileExists(PlayablePath(m))) ok = Convert(PlayablePath(m), f, dst, &err);
    if (ok && out) *out = dst;
    if (!ok && error) *error = err;
    return ok;
}

}  // namespace audio_convert

// ---------- tests ----------

// "Save the recording as" never writes over the meeting's own files, whatever its title
// (AudioLibraryTests testSaveAsNeverReplacesTheMeetingsOwnFiles).
ATHER_TEST(audio_convert_save_as_never_replaces_the_meetings_own_files) {
    Meeting m;
    m.title = L"Meeting";
    m.folder = test::TempDir() + L"\\save-" + NewUuid();
    CHECK_EQ(FileNameOf(audio_convert::Destination(m, L"m4a")), std::wstring(L"Meeting (saved).m4a"));
    m.title = L"RECORDER";
    CHECK_EQ(FileNameOf(audio_convert::Destination(m, L"ogg")), std::wstring(L"RECORDER (saved).ogg"));
    m.title = L"clean";
    CHECK_EQ(FileNameOf(audio_convert::Destination(m, L"wav")), std::wstring(L"clean.wav"));  // only a clash gets a new name
    m.title = L".hidden";
    CHECK(FileNameOf(audio_convert::Destination(m, L"m4a"))[0] != L'.');

    CreateDirectoryW(m.folder.c_str(), nullptr);
    const std::wstring src = m.Path(L"meeting.m4a");
    CHECK(WriteFileAtomically(src, "audio"));
    std::wstring err;
    CHECK(!audio_convert::Convert(src, AudioFormat::Original, m.Path(L"MEETING.m4a"), &err));  // writing over the source fails
    CHECK(!err.empty());
    std::string bytes;
    CHECK(ReadFileBytes(src, &bytes) && bytes == "audio");  // the source is untouched
    const std::wstring copy = m.Path(L"copy.ogg");
    CHECK(audio_convert::Convert(src, AudioFormat::Original, copy, nullptr));
    CHECK(audio_convert::Convert(src, AudioFormat::Original, copy, nullptr));  // again: replaces the earlier copy
    bytes.clear();
    CHECK(ReadFileBytes(copy, &bytes) && bytes == "audio");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((m.folder + L"\\.saving-*").c_str(), &fd);
    CHECK(h == INVALID_HANDLE_VALUE);  // no temporary files left behind
    if (h != INVALID_HANDLE_VALUE) FindClose(h);

    // The original is offered only when the recorder's file is there.
    auto has = [](const std::vector<AudioFormat>& v, AudioFormat f) { return std::find(v.begin(), v.end(), f) != v.end(); };
    CHECK(!has(AudioFormatsFor(m), AudioFormat::Original) && has(AudioFormatsFor(m), AudioFormat::Wav));
    CHECK(!audio_convert::Save(m, AudioFormat::Original, nullptr, &err));
    CHECK(WriteFileAtomically(m.Path(L"recorder.ogg"), "OggS"));
    CHECK(has(AudioFormatsFor(m), AudioFormat::Original));
    m.title = L"Recorder";
    std::wstring saved;
    CHECK(audio_convert::Save(m, AudioFormat::Original, &saved, nullptr));
    CHECK_EQ(FileNameOf(saved), std::wstring(L"Recorder (saved).ogg"));
    CHECK(AudioFormatFromKey(L"flac") == AudioFormat::Flac && !AudioFormatFromKey(L"mp3"));
}

// (BoyaNeoTests testConvertsToWavFlacAndM4a.) FLAC only where Windows can write it.
ATHER_TEST(audio_convert_converts_to_wav_flac_and_m4a) {
    const std::wstring dir = test::TempDir();
    PcmBuffer b;  // 1 s of tone, 0.5 s of silence
    b.rate = 44100;
    b.channels = 1;
    b.samples.assign((size_t)(1.5 * 44100), 0.f);
    for (size_t i = 0; i < 44100; ++i) b.samples[i] = 0.5f * (float)std::sin(2 * 3.14159265 * 440 * (double)i / 44100);
    const std::wstring src = dir + L"\\source.m4a";
    CHECK(WriteAac(src, b, nullptr));
    const bool flac = FlacAvailable();
    test::Note(flac ? "FLAC can be written here" : "no FLAC encoder here: FLAC is not offered");
    std::printf("        flac encoder: %s\n", flac ? "available" : "missing");
    for (AudioFormat f : {AudioFormat::Wav, AudioFormat::Flac, AudioFormat::M4a}) {
        if (f == AudioFormat::Flac && !flac) continue;
        const std::wstring dst = dir + L"\\converted." + AudioFormatKey(f);
        std::wstring err;
        CHECK(audio_convert::Convert(src, f, dst, &err));
        if (!err.empty()) test::Note(ToUtf8(err));
        PcmBuffer back;
        CHECK(ReadPcm(dst, &back));
        CHECK_NEAR(back.Seconds(), 1.5, 0.1);
        CHECK(back.rate == 44100 || f == AudioFormat::M4a);
    }
}

}  // namespace ather
