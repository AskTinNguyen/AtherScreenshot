#pragma once
#include <atomic>
#include <map>
#include <memory>

#include "common.h"
#include "videoedit.h"

struct ISpRecognizer;  // <sapi.h>

namespace ather {

// Video in and out for the video editor: Media Foundation decoding (Source Reader, on the GPU where it can), export
// through the frame renderer to H.264/AAC MP4 or GIF (frames made on worker threads; long MP4s in two pieces on two
// encoders at once), a pitch-keeping speed change for the audio, preview playback (IMFMediaEngine in frame-server
// mode) and on-device speech-to-text (SAPI dictation).

// A decoded frame that turns into opaque top-down BGRA only when asked: an export skips the frames it doesn't
// use and converts the others on its worker threads. Copies share one conversion; Bgra is thread-safe.
class VideoFrame {
public:
    VideoFrame() = default;
    explicit VideoFrame(BitmapPtr bgra);
    BitmapPtr Bgra() const;  // null when out of memory
    bool HasPicture() const;  // false for a frame read without its picture (see VideoReader::ReadFrame's `skipTo`)
    explicit operator bool() const { return s_ != nullptr; }
    bool operator==(const VideoFrame& o) const { return s_ == o.s_; }

    struct State;
    explicit VideoFrame(std::shared_ptr<State> s) : s_(std::move(s)) {}
    State* state() const { return s_.get(); }

private:
    std::shared_ptr<State> s_;
};

// Decodes video frames in order, as opaque top-down BGRA.
class VideoReader {
public:
    VideoReader();
    ~VideoReader();
    // `convert`: false keeps Media Foundation's own color conversion (slow; for tests comparing against it).
    bool Open(const std::wstring& path, bool convert = true);
    SIZE Size() const;
    double Duration() const;
    double Fps() const;
    bool HasAudio() const;
    bool Seek(double t);  // lands on the key frame before `t`; Read on to reach it
    bool Read(BitmapPtr* frame, double* t);  // false at the end
    // Like Read, without converting yet. With `fit`, Bgra() comes fitted into that size (black bars). With `skipTo`:
    // a frame followed by one at or before that time (so not the newest up to it) comes without its picture (Bgra()
    // is null), which saves copying it off the GPU — for callers after the newest frame up to a time.
    bool ReadFrame(VideoFrame* frame, double* t, SIZE fit = {}, double skipTo = -1e300);

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// The clips to play as one video, each fitted into `size`.
struct Sequence {
    std::vector<Clip> clips;
    SIZE size{};
    double Duration() const { return ClipsDuration(clips); }
    double Fps() const;     // the highest of the clips (≤ 60), 30 when unknown
    bool HasAudio() const;  // any clip with sound
};
// The whole file as a clip; nothing when it can't be decoded here (a frame is read to make sure: a container can
// open fine while its codec isn't installed). Its sound counts only if it can be decoded too.
std::optional<Clip> ClipOf(const std::wstring& path);
// The edit's clips in its frame, or the whole `source` file when the edit has no clips.
Sequence SequenceOf(const std::wstring& source, const VideoEdit& e);
// The time of every frame of a file's video in order (source seconds; decoding gives the frames these same times),
// read from the file without decoding it. Empty when they can't be read.
std::vector<double> FrameTimes(const std::wstring& path);
// Why a video that won't open can't be read here, when it's a known format whose decoder Windows lacks or keeps in a
// Store extension (ProRes, HEVC, AV1, VP9); empty otherwise. For the message shown instead of "Can't open this video".
std::wstring VideoFormatHint(const std::wstring& path);
// A file name for a "can't open" message, followed by why on the next line when VideoFormatHint knows.
std::wstring VideoFailureText(const std::wstring& path);
// The same for a codec tag as VideoCodecTag gives it, and an H.264 profile.
std::wstring VideoFormatHintFor(const std::string& tag, int profile);
// Review notes the app adds to a video's sidecar ("<video>.notes.json", see videoedit.h) by itself: AI agents' markers
// and bug reports. Each time (and range end) moves to the frame on screen at that moment. Notes already there stay; a
// sidecar that can't be read is left as it is (false).
bool AddVideoNotes(const std::wstring& video, std::vector<Note> notes, double fps);

// Reads a sequence like one video: frames in order with timeline times (Fit puts one into the sequence frame).
class SequenceReader {
public:
    SequenceReader();
    ~SequenceReader();
    bool Open(const Sequence& s);
    SIZE Size() const;
    double Duration() const;
    double Fps() const;  // the highest of the clips (≤ 60)
    bool HasAudio() const;
    bool Seek(double t);
    // Sequence-sized frames. ReadFrame doesn't convert them yet (Bgra() does), so frames a caller skips cost
    // little; Read converts each.
    bool ReadFrame(VideoFrame* frame, double* t, double skipTo = -1e300);  // `skipTo` in timeline time, as for VideoReader
    bool Read(BitmapPtr* frame, double* t);
    BitmapPtr Fit(const BitmapPtr& frame) const;  // any frame into the sequence frame

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// The pictures of an edit's overlay videos (VideoEdit::overlays), decoded as it goes: for a timeline time, the frame
// each overlay showing then has on screen. Times asked in order read on; going back, or far ahead, seeks. A file is
// open only while its overlay shows. One thread at a time.
class OverlayFrames {
public:
    OverlayFrames();
    ~OverlayFrames();
    std::vector<std::pair<uint64_t, VideoFrame>> At(double t, const std::vector<Overlay>& overlays);  // by overlay id

private:
    struct Feed;
    std::map<uint64_t, std::unique_ptr<Feed>> feeds_;
};

// Changes the speed of audio without changing its pitch (WSOLA: overlapping windows, each placed where it
// lines up best with the previous one). Interleaved float samples; feed and drain as you go.
class TimeStretch {
public:
    TimeStretch(int channels, int rate, double speed);
    void Push(const float* data, size_t frames);
    void Pull(std::vector<float>& out);    // appends what is ready
    void Finish(std::vector<float>& out);  // appends the rest

private:
    void Run(bool final, std::vector<float>& out);
    int ch_, n_, hop_, delta_;
    double speed_;
    std::vector<float> in_, win_, tail_, mono_;
    int64_t base_ = 0;  // absolute frame index of in_[0]
    int64_t k_ = 0, prev_ = 0;
    bool started_ = false;
};

// Progress 0…1; return false to cancel.
using ExportProgress = std::function<bool(double)>;
// Writes the edit as a new MP4 (H.264 + AAC, speed with the pitch kept) or GIF (`fps`, at most 960 px).
bool ExportMp4(const std::wstring& source, const VideoEdit& e, const std::wstring& out, std::wstring* error, ExportProgress progress = {});
bool ExportGif(const std::wstring& source, const VideoEdit& e, const std::wstring& out, std::wstring* error, double fps = 12,
               ExportProgress progress = {});
// An MP4 at a set frame size and bit rates (Compress, see compress.h): the frames are scaled to `size` (even, the
// edit's shape) and encoded at a constant `videoBps`, the sound as AAC at `audioBps`. One encoder, so the rate holds
// over the whole video.
struct Mp4Target {
    SIZE size{};
    uint32_t videoBps = 0, audioBps = 0;
};
bool ExportMp4Sized(const std::wstring& source, const VideoEdit& e, const Mp4Target& target, const std::wstring& out, std::wstring* error,
                    ExportProgress progress = {});
// "Save review video": the edit as an MP4 with `plan`'s summary card, burn-in and held note frames (silent while
// held). One encoder; the frames go through the same frame renderer as Save's. A plain Save never comes here.
bool ExportReviewMp4(const std::wstring& source, const VideoEdit& e, const ReviewPlan& plan, const std::wstring& out, std::wstring* error,
                     ExportProgress progress = {});
// Reverse: clip `c`'s footage ([in, out) of its file, upright, with its sound) played end to start, as a new MP4 of the
// same length and frame times. Time r of it shows the file's time c.out − r.
bool WriteReversed(const Clip& c, const std::wstring& out, std::wstring* error, ExportProgress progress = {});
// Each note's frame as the review video shows it (the edit's frame, without the burn-in and card), with its pin.
std::vector<BitmapPtr> NoteFrames(const std::wstring& source, const VideoEdit& e, const ReviewPlan& plan);
// The review's contact sheet ("<video> review sheet.png"): a header (title, date, reviewers, count), then one tile per
// note in timeline order: its frame (NoteFrames, scaled), the kind in its color, timecode and frame number, the text and
// the author. Two tiles a row, made to read well when posted in a chat. `pictures`: where each tile's frame went.
BitmapPtr ContactSheet(const std::wstring& source, const VideoEdit& e, const ReviewPlan& plan, std::vector<RECT>* pictures = nullptr);
bool WriteContactSheet(const std::wstring& source, const VideoEdit& e, const ReviewPlan& plan, const std::wstring& path);



// Developer tool (--bench-export): when set, sees every frame an export encodes, in order, before encoding.
extern std::function<void(int index, const Bitmap& frame)> g_exportTap;
// Developer switches (--bench-export, tests): encoders an MP4 export uses at once (0: as many as suits its length), and
// Media Foundation's software decoder instead of the GPU (set before any video is read).
extern std::atomic<int> g_exportEncoders;
extern bool g_noGpuDecode;
// `--bench-export <outDir> [tap] <clip>...` and `--bench-compare <dirA> <dirB>`: see videobench.cpp.
int VideoBench(const std::vector<std::wstring>& args);

// `count` frames spread over the sequence, each at most `maxSide` pixels. `cancelled` is asked between frames.
std::vector<BitmapPtr> VideoThumbnails(const Sequence& s, int count, int maxSide, const std::function<bool()>& cancelled = {});

// Speech in [from, to) of the video as caption-sized chunks with word times, on this PC. Blocking: call from
// a worker thread with COM initialized.
bool Transcribe(const Sequence& s, double from, double to, std::vector<Caption>* out, std::wstring* error);
// Windows speech recognition (SAPI): an in-process recognizer with the default engine, for Transcribe and the bug
// reports' voice commands (bugreport.cpp). Null when none is installed, with `error` saying how to add one. AddRef'd.
ISpRecognizer* NewSpeechRecognizer(std::wstring* error);
// A file's first sound stream in pieces, as interleaved float at its own rate and channel count (files too long to
// decode at once: an hour of meeting is over a gigabyte as float). Blocking; one thread at a time.
class AudioFileReader {
public:
    AudioFileReader();
    ~AudioFileReader();
    bool Open(const std::wstring& path);
    int Rate() const;
    int Channels() const;
    double Duration() const;  // seconds; 0 when unknown
    bool Seek(double t);
    bool Read(std::vector<float>& out, double* t = nullptr);  // the next piece and its start time; false at the end

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
// The first sound stream of a file, decoded whole to interleaved float at its own rate and channel count. Blocking.
bool DecodeAudio(const std::wstring& path, int* rate, int* channels, std::vector<float>* samples);
// A recognizer for `language` (a tag like "vi-VN"; empty: the default one). `locale` gets the tag it recognizes. Null when
// Windows has none for it, with `error` saying so.
ISpRecognizer* NewSpeechRecognizer(const std::wstring& language, std::wstring* locale, std::wstring* error);
// SAPI dictation over a 16 kHz mono WAV file. Word times are relative to the file, plus `offset`. Blocking (COM initialized).
bool TranscribeWav(const std::wstring& wav, double offset, std::vector<CaptionWord>* words, std::wstring* error, const std::wstring& language = {},
                   std::wstring* locale = nullptr, const std::function<bool()>& cancelled = {});
// 16-bit mono PCM as a WAV file.
bool WriteWav16(const std::wstring& path, const std::vector<int16_t>& pcm, int rate, bool temporary = true);

// Playback for the editor preview. Frames come out through NewFrame, so the window can run them through the
// frame renderer before showing them. Events are posted to `notify` as `msg` (wParam = MF_MEDIA_ENGINE_EVENT).
class VideoPlayer {
public:
    static std::unique_ptr<VideoPlayer> Open(const std::wstring& path, HWND notify, UINT msg, std::wstring* error);
    ~VideoPlayer();
    void Play();
    void Pause();
    bool Playing() const;
    void Seek(double t);
    double Now() const;
    void SetRate(double r);
    void SetMuted(bool m);
    // The newest decoded frame, or null when there is no new one. With `frame`, it comes `frame`-sized, with the
    // picture (`content`: its stored size, or the engine's own) fitted in on black — scaled by the engine.
    BitmapPtr NewFrame(double* t, SIZE frame = {}, SIZE content = {});
    bool Failed() const;  // the engine hit an error: it won't play

private:
    VideoPlayer();
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// Preview playback of a sequence: one player per file, handing over at each clip's end. Times are timeline
// times; frames come out fitted into the sequence frame.
class SequencePlayer {
public:
    static std::unique_ptr<SequencePlayer> Open(const Sequence& s, HWND notify, UINT msg, std::wstring* error);
    void SetSequence(const Sequence& s);  // pauses; keeps the players of files still in it
    void Play();
    void Pause();
    bool Playing() const;
    void Seek(double t);
    double Now() const;
    void SetRate(double r);  // each clip plays at this × its speed
    void SetSpeeds(const std::vector<Clip>& clips);  // the same clips with other speeds
    void SetMuted(bool m);
    BitmapPtr NewFrame(double* t);

private:
    SequencePlayer() = default;
    VideoPlayer* Cur() const;
    double ClipRate() const;  // the current clip's
    void Start(VideoPlayer* p);
    void Advance();  // on to the next clip that can play (past ones whose engine failed), or the end
    Sequence seq_;
    std::vector<double> starts_;
    std::vector<std::pair<std::wstring, std::unique_ptr<VideoPlayer>>> players_;  // by file
    size_t cur_ = 0;
    bool playing_ = false, ended_ = false, muted_ = false;
    double rate_ = 1;
    HWND notify_ = nullptr;
    UINT msg_ = 0;
};

// Test helper: a clip whose color changes every second (red, green, blue…), optionally with a 440 Hz tone, and
// optionally marked as rotated (as phones do).
bool WriteTestClip(const std::wstring& path, int w, int h, int fps, double seconds, bool tone, int rotation = 0);

}  // namespace ather
