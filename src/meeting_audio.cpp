#include "meeting_audio.h"

#include <algorithm>
#include <cmath>

#include "media.h"
#include "meeting_store.h"
#include "videoio.h"

namespace ather {

bool ReadPcm(const std::wstring& path, PcmBuffer* out) {
    out->samples.clear();
    return DecodeAudio(path, &out->rate, &out->channels, &out->samples) && out->rate > 0 && out->channels > 0;
}

bool WriteAac(const std::wstring& path, const PcmBuffer& in, std::wstring* error) {
    // The AAC encoder takes 44.1 or 48 kHz, one or two channels.
    const int ch = std::clamp(in.channels, 1, 2);
    const PcmBuffer pcm = (in.rate == 48000 || in.rate == 44100) && in.channels == ch ? in : Convert(in, 48000, ch);
    if (!pcm.Frames()) {
        if (error) *error = L"The recording is empty.";
        return false;
    }
    DeleteFileW(path.c_str());
    Mp4Writer w;
    HRESULT hr = w.Begin(path, 0, 0, 0, pcm.rate, ch, 0, false, 0, ch > 1 ? 128000 : 96000);
    std::vector<int16_t> chunk;
    const size_t step = (size_t)pcm.rate;  // a second at a time
    for (size_t f = 0, n = pcm.Frames(); SUCCEEDED(hr) && f < n; f += step) {
        const size_t k = std::min(step, n - f);
        chunk.resize(k * ch);
        for (size_t i = 0; i < k * ch; ++i)
            chunk[i] = (int16_t)std::clamp((int)std::lround(pcm.samples[f * ch + i] * 32767.f), -32768, 32767);
        hr = w.WriteAudio(chunk.data(), (uint32_t)k, (int64_t)f * 10'000'000 / pcm.rate);
    }
    if (SUCCEEDED(hr)) hr = w.Finalize();
    if (FAILED(hr)) {
        DeleteFileW(path.c_str());
        if (error) {
            wchar_t msg[96];
            swprintf_s(msg, L"Can't write the audio (0x%08lX).", (unsigned long)hr);
            *error = msg;
        }
        return false;
    }
    return true;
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

bool NeedsMix(const Meeting& m) {
    if (m.folder.empty() || FileExists(m.AudioPath())) return false;
    for (Speaker s : {Speaker::Others, Speaker::Me})
        if (FileExists(m.TrackPath(s))) return true;
    return false;
}

bool MixMeetingTracks(const Meeting& m, std::wstring* error) {
    MeetingStore::UseFolder(m.id, true);  // a rename meanwhile keeps the folder where it is
    std::vector<PcmBuffer> tracks;
    for (Speaker s : {Speaker::Others, Speaker::Me}) {
        PcmBuffer b;
        if (FileExists(m.TrackPath(s)) && ReadPcm(m.TrackPath(s), &b) && b.Frames()) tracks.push_back(Convert(b, 48000, 2));
    }
    bool ok = false;
    if (tracks.empty()) {
        if (error) *error = L"The recording is empty.";
    } else {
        if (tracks.size() > 1)
            for (auto& t : tracks)
                for (float& v : t.samples) v *= 0.9f;
        std::vector<const PcmBuffer*> in;
        for (const auto& t : tracks) in.push_back(&t);
        const PcmBuffer mix = MixBuffers(in);
        const std::wstring tmp = m.Path(L".mixing.m4a");
        ok = WriteAac(tmp, mix, error);
        if (ok && !MoveFileExW(tmp.c_str(), m.AudioPath().c_str(), MOVEFILE_REPLACE_EXISTING)) {
            ok = false;
            if (error) *error = L"Can't save meeting.m4a.";
        }
        DeleteFileW(tmp.c_str());
    }
    MeetingStore::UseFolder(m.id, false);
    return ok;
}

}  // namespace ather
