#pragma once
// Reading, writing and mixing meeting sound (Windows: Media Foundation). Long files are processed in pieces: an hour of
// stereo float is over a gigabyte. Blocking: call from worker threads with COM initialized.
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "audio_dsp.h"
#include "meeting.h"

namespace ather {

// Any sound file Media Foundation can read, whole (short files: tests, recorder pieces).
bool ReadPcm(const std::wstring& path, PcmBuffer* out);
// AAC in an MPEG-4 file (.m4a): 128 kbps stereo, 96 kbps mono.
bool WriteAac(const std::wstring& path, const PcmBuffer& pcm, std::wstring* error);
// Writes to a temporary name beside `path`, then replaces it, so a cut-off write never leaves a broken file.
bool WriteAacSafely(const std::wstring& path, const PcmBuffer& pcm, std::wstring* error);

// An .m4a written a piece at a time (float in, 16-bit AAC out).
class AacStreamWriter {
public:
    AacStreamWriter();
    ~AacStreamWriter();
    bool Begin(const std::wstring& path, int rate, int channels, std::wstring* error);
    bool Write(const float* samples, size_t frames);
    bool Finish(std::wstring* error);  // false (and the file removed) when nothing was written or the encoder failed
    double Seconds() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// A file's sound, `rate`/`channels` converted, a piece at a time to `fn` (frames, interleaved). False if unreadable.
bool StreamPcm(const std::wstring& path, int rate, int channels, const std::function<void(const float*, size_t)>& fn,
               const std::function<bool()>& cancelled = {});
// The loudest sample in each of `buckets` slices of the file (square-root scaled to 0…1), and its length.
bool FilePeaks(const std::wstring& path, int buckets, std::vector<float>* peaks, double* seconds);

// Sound files played together (each at 0.9 when there are several) into one stereo .m4a, written beside `out` first.
// One file is re-encoded the same way (opening any audio, or a video's sound, as a meeting). `seconds`: its length.
bool MixFiles(const std::vector<std::wstring>& files, const std::wstring& out, std::wstring* error, double* seconds = nullptr);
// Loudness (RMS) of each `window` seconds of the file, for finding long pauses.
bool FileRms(const std::wstring& path, double window, std::vector<float>* rms);
// meeting.m4a from the meeting's tracks (both at 0.9 so two voices at once keep headroom), written to .mixing.m4a first.
// The tracks always stay.
bool MixMeetingTracks(const Meeting& m, std::wstring* error);
// What's played, edited, transcribed and exported: clean.m4a when the clean sound is on, else the original.
std::wstring PlayablePath(const Meeting& m);
// meeting.m4a, or before it is mixed the first track there is.
std::wstring OriginalAudioPath(const Meeting& m);
// True when the meeting has tracks but no meeting.m4a (a mix that failed or was cut off).
bool NeedsMix(const Meeting& m);
// The kept spans of `source` joined (10 ms fades at each cut) into `out` (.m4a), written beside it first.
bool ExportSpans(const std::wstring& source, const std::vector<std::pair<double, double>>& spans, const std::wstring& out, std::wstring* error);

}  // namespace ather
