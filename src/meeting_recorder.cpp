#include "meeting_recorder.h"

#include <audioclient.h>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <windowsx.h>
#include <wrl/client.h>
#if __has_include(<audioclientactivationparams.h>)
#include <audioclientactivationparams.h>
#define ATHER_PROCESS_LOOPBACK 1
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

#include "audio.h"
#include "media.h"
#include "meeting_audio.h"
#include "meeting_store.h"
#include "output.h"
#include "selftest.h"
#include "settings.h"
#include "toast.h"

#pragma comment(lib, "mmdevapi")
#pragma comment(lib, "comctl32")

using Microsoft::WRL::ComPtr;

namespace ather {

std::function<std::unique_ptr<MeetingTestSource>(bool others)> g_meetingTestSources;

namespace {

constexpr int kRate = 48000;
constexpr wchar_t kSection[] = L"Meetings";
MeetingHooks g_hooks;

// ---------- sources ----------

// A source of 48 kHz float frames.
class Source {
public:
    virtual ~Source() = default;
    virtual bool Read(std::vector<float>& out) = 0;  // appends; false once the device is gone
};

class TestSource : public Source {
public:
    explicit TestSource(std::unique_ptr<MeetingTestSource> s) : s_(std::move(s)) {}
    bool Read(std::vector<float>& out) override { return s_->Read(out); }

private:
    std::unique_ptr<MeetingTestSource> s_;
};

// One WASAPI capture client (a microphone, a render endpoint's loopback or a process loopback), converted to 48 kHz at
// `channels`.
class WasapiSource : public Source {
public:
    WasapiSource(int channels) : outCh_(channels) {}
    ~WasapiSource() override {
        if (client_) client_->Stop();
        if (wf_) CoTaskMemFree(wf_);
        if (event_) CloseHandle(event_);
    }

    // `fixed`: the format to ask for (process loopback has no mix format); otherwise the device's.
    HRESULT Start(ComPtr<IAudioClient> client, bool loopback, const WAVEFORMATEX* fixed) {
        client_ = std::move(client);
        HRESULT hr = S_OK;
        if (fixed) {
            wf_ = (WAVEFORMATEX*)CoTaskMemAlloc(sizeof(WAVEFORMATEX));
            if (!wf_) return E_OUTOFMEMORY;
            *wf_ = *fixed;
        } else {
            hr = client_->GetMixFormat(&wf_);
            if (FAILED(hr)) return hr;
        }
        inCh_ = wf_->nChannels;
        bits_ = wf_->wBitsPerSample;
        rate_ = (int)wf_->nSamplesPerSec;
        isFloat_ = wf_->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (wf_->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf_);
            isFloat_ = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
        }
        // Event-driven, as process loopback needs; the capture thread still polls every 10 ms.
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);
        if (fixed) flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2'000'000, 0, wf_, nullptr);
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (SUCCEEDED(hr)) hr = client_->SetEventHandle(event_);
        if (SUCCEEDED(hr)) hr = client_->GetService(IID_PPV_ARGS(&capture_));
        if (SUCCEEDED(hr)) hr = client_->Start();
        return hr;
    }

    bool Read(std::vector<float>& out) override {
        UINT32 packet = 0;
        HRESULT hr;
        while (SUCCEEDED(hr = capture_->GetNextPacketSize(&packet)) && packet) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) break;
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            const int stride = wf_->nBlockAlign, bytesPer = bits_ / 8;
            for (UINT32 i = 0; i < frames; ++i) {
                const BYTE* f = data + (size_t)i * stride;
                if (outCh_ == 1) {
                    float v = 0;
                    if (!silent)
                        for (int c = 0; c < inCh_; ++c) v += Sample(f + c * bytesPer);
                    pending_.push_back(silent ? 0.f : v / (float)inCh_);
                } else {
                    const float l = silent ? 0.f : Sample(f);
                    pending_.push_back(l);
                    pending_.push_back(silent ? 0.f : inCh_ > 1 ? Sample(f + bytesPer) : l);
                }
            }
            capture_->ReleaseBuffer(frames);
        }
        Resample(out);
        return hr != AUDCLNT_E_DEVICE_INVALIDATED && hr != AUDCLNT_E_SERVICE_NOT_RUNNING;
    }

private:
    float Sample(const BYTE* p) const {
        if (isFloat_) return *reinterpret_cast<const float*>(p);
        switch (bits_) {
            case 16: return *reinterpret_cast<const int16_t*>(p) / 32768.f;
            case 24: return (float)(((int32_t)((p[0] << 8) | (p[1] << 16) | (p[2] << 24)) >> 8) / 8388608.0);
            case 32: return (float)(*reinterpret_cast<const int32_t*>(p) / 2147483648.0);
        }
        return 0;
    }

    void Resample(std::vector<float>& out) {
        if (rate_ == kRate) {
            out.insert(out.end(), pending_.begin(), pending_.end());
            pending_.clear();
            return;
        }
        const double step = (double)rate_ / kRate;
        const size_t n = pending_.size() / outCh_;
        while (pos_ + 1 < (double)n) {
            const size_t i = (size_t)pos_;
            const float f = (float)(pos_ - (double)i);
            for (int c = 0; c < outCh_; ++c) out.push_back(pending_[i * outCh_ + c] * (1 - f) + pending_[(i + 1) * outCh_ + c] * f);
            pos_ += step;
        }
        const size_t used = std::min((size_t)pos_, n ? n - 1 : 0);
        pending_.erase(pending_.begin(), pending_.begin() + (ptrdiff_t)(used * outCh_));
        pos_ -= (double)used;
    }

    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;
    WAVEFORMATEX* wf_ = nullptr;
    HANDLE event_ = nullptr;
    bool isFloat_ = false;
    int inCh_ = 2, bits_ = 32, rate_ = kRate, outCh_;
    std::vector<float> pending_;
    double pos_ = 0;
};

std::wstring HrText(HRESULT hr) {
    if (hr == E_ACCESSDENIED) return L"access denied";
    if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == E_NOTFOUND || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return L"the device isn't there";
    if (hr == AUDCLNT_E_DEVICE_IN_USE) return L"another app has it to itself";
    wchar_t s[24];
    swprintf_s(s, L"error 0x%08lX", (unsigned long)hr);
    return s;
}

ComPtr<IMMDeviceEnumerator> Enumerator() {
    ComPtr<IMMDeviceEnumerator> en;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
    return en;
}

// PKEY_Device_FriendlyName (functiondiscoverykeys_devpkey.h needs a particular include order).
const PROPERTYKEY kDeviceFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

std::wstring DeviceName(IMMDevice* d) {
    ComPtr<IPropertyStore> props;
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring name;
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &props)) && SUCCEEDED(props->GetValue(kDeviceFriendlyName, &v)) && v.vt == VT_LPWSTR)
        name = v.pwszVal;
    PropVariantClear(&v);
    return name;
}

// The microphone `id` (empty or gone: the default one). `name` gets its name.
std::unique_ptr<Source> OpenMicrophone(const std::wstring& id, std::wstring* name, std::wstring* error) {
    auto en = Enumerator();
    ComPtr<IMMDevice> dev;
    HRESULT hr = en ? S_OK : E_FAIL;
    if (SUCCEEDED(hr) && !id.empty() && FAILED(en->GetDevice(id.c_str(), &dev))) dev.Reset();
    if (SUCCEEDED(hr) && !dev) hr = en->GetDefaultAudioEndpoint(eCapture, eConsole, &dev);
    if (FAILED(hr) || !dev) {
        if (error) *error = L"No microphone found.";
        return nullptr;
    }
    ComPtr<IAudioClient> client;
    hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
    auto s = std::make_unique<WasapiSource>(1);
    if (SUCCEEDED(hr)) hr = s->Start(client, false, nullptr);
    if (FAILED(hr)) {
        if (error)
            *error = hr == E_ACCESSDENIED ? L"No microphone access: turn on \"Let desktop apps access your microphone\" in Windows Settings › Privacy & security › Microphone."
                                          : L"The microphone didn't start (" + HrText(hr) + L").";
        return nullptr;
    }
    if (name) *name = DeviceName(dev.Get());
    return s;
}

#ifdef ATHER_PROCESS_LOOPBACK
// Agile (free-threaded), so the completion can come on any thread while the caller waits.
class ActivateHandler : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
public:
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HRESULT result = E_PENDING;
    ComPtr<IAudioClient> client;
    virtual ~ActivateHandler() { CloseHandle(done); }
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IActivateAudioInterfaceCompletionHandler)) {
            *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        } else if (iid == __uuidof(IAgileObject)) {
            *out = static_cast<IAgileObject*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override {
        const LONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return (ULONG)n;
    }
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        HRESULT hr = E_FAIL;
        ComPtr<IUnknown> unk;
        if (SUCCEEDED(op->GetActivateResult(&hr, &unk)) && SUCCEEDED(hr)) hr = unk.As(&client);
        result = hr;
        SetEvent(done);
        return S_OK;
    }

private:
    LONG refs_ = 1;
};

// Windows 10 2004 and later: every process's sound but ours (`pid` 0), or one process tree's.
HRESULT ProcessLoopback(DWORD pid, ComPtr<IAudioClient>* out) {
    AUDIOCLIENT_ACTIVATION_PARAMS p{};
    p.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    p.ProcessLoopbackParams.TargetProcessId = pid ? pid : GetCurrentProcessId();
    p.ProcessLoopbackParams.ProcessLoopbackMode = pid ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT pv{};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(p);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&p);
    ComPtr<ActivateHandler> handler;
    handler.Attach(new ActivateHandler());
    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, handler.Get(), &op);
    if (FAILED(hr)) return hr;
    if (WaitForSingleObject(handler->done, 5000) != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if (FAILED(handler->result)) return handler->result;
    *out = handler->client;
    return S_OK;
}
#endif

// The process to record for `exe`: the root of its tree (the first one whose parent isn't the same app).
DWORD FindApp(const std::wstring& exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    std::vector<std::pair<DWORD, DWORD>> found;  // pid, parent
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, exe.c_str()) == 0) found.push_back({pe.th32ProcessID, pe.th32ParentProcessID});
    CloseHandle(snap);
    for (const auto& f : found)
        if (std::none_of(found.begin(), found.end(), [&](const auto& g) { return g.first == f.second; })) return f.first;
    return found.empty() ? 0 : found[0].first;
}

// Everyone else: `app` (an exe name) or every app but this one.
std::unique_ptr<Source> OpenSystemAudio(const std::wstring& app, std::wstring* error) {
    DWORD pid = 0;
    if (!app.empty() && !(pid = FindApp(app))) {
        if (error) *error = MeetingAppName(app) + L" isn't running.";
        return nullptr;
    }
#ifdef ATHER_PROCESS_LOOPBACK
    {
        ComPtr<IAudioClient> client;
        HRESULT hr = ProcessLoopback(pid, &client);
        if (SUCCEEDED(hr)) {
            const WAVEFORMATEX wf{WAVE_FORMAT_PCM, 2, (DWORD)kRate, (DWORD)kRate * 4, 4, 16, 0};
            auto s = std::make_unique<WasapiSource>(2);
            hr = s->Start(client, true, &wf);
            if (SUCCEEDED(hr)) return s;
        }
        if (pid) {  // one app's sound needs process loopback
            if (error) *error = L"Recording one app's sound needs Windows 10 (2004) or later (" + HrText(hr) + L").";
            return nullptr;
        }
    }
#else
    if (pid) {
        if (error) *error = L"Recording one app's sound isn't supported in this build.";
        return nullptr;
    }
#endif
    // Older Windows: the default speakers' loopback (our own sounds included).
    auto en = Enumerator();
    ComPtr<IMMDevice> dev;
    ComPtr<IAudioClient> client;
    HRESULT hr = en ? en->GetDefaultAudioEndpoint(eRender, eConsole, &dev) : E_FAIL;
    if (SUCCEEDED(hr)) hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
    auto s = std::make_unique<WasapiSource>(2);
    if (SUCCEEDED(hr)) hr = s->Start(client, true, nullptr);
    if (FAILED(hr)) {
        if (error) *error = L"System audio didn't start (" + HrText(hr) + L").";
        return nullptr;
    }
    return s;
}

// ---------- the recording ----------

enum class Phase { Starting, Recording, Finishing };

struct Track {
    bool others = false;
    int channels = 1;
    std::wstring path;
    std::unique_ptr<Source> source;  // swapped under `mu` when a device is replaced
    Mp4Writer writer;
    std::vector<float> fifo;
    int64_t produced = 0;  // frames written
    bool lost = false;     // the device went away (reported once)
    std::atomic<float> level{0};
};

struct Session {
    MeetingRecordOptions options;
    Meeting meeting;
    std::wstring tmp;  // .recording-<id>
    Phase phase = Phase::Starting;
    std::vector<std::wstring> notices;
    std::unique_ptr<Track> others, you;
    RecClock clock;
    std::mutex mu;  // sources
    std::thread thread;
    HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HWND hud = nullptr;
    double finalDuration = 0;
    bool discarding = false;
    ULONGLONG markFlash = 0;
    std::vector<std::function<void(const Meeting*)>> whenFinished;
    ~Session() { CloseHandle(stopEvent); }

    double Elapsed() const { return phase == Phase::Starting ? 0 : phase == Phase::Finishing ? finalDuration : (double)clock.Active(RecClock::Now()) / (double)clock.freq; }
    std::vector<Track*> Tracks() {
        std::vector<Track*> t;
        if (others) t.push_back(others.get());
        if (you) t.push_back(you.get());
        return t;
    }
};

std::shared_ptr<Session> g_session;
std::vector<std::function<void(const Meeting*)>> g_nextFinish;

void Changed() {
    if (g_hooks.changed) g_hooks.changed();
}

void Toast(const std::wstring& title, const std::wstring& body = {}, int ms = 6000, std::function<void()> click = {}) {
    ShowToast(title, body, nullptr, std::move(click), ms);
}

std::wstring Setting(const wchar_t* key, const wchar_t* def = L"") {
    return g_hooks.settings ? g_hooks.settings->Raw(kSection, key, def) : def;
}

void DeviceLost(const std::shared_ptr<Session>& s, bool others);

// The capture thread: every 10 ms, everything that arrived goes to its track, padded with silence up to the clock (a quiet
// loopback delivers nothing), so both tracks stay on one timeline.
void Run(std::shared_ptr<Session> s) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    constexpr int64_t kLag = kRate * 60 / 1000;  // stay 60 ms behind so slow devices catch up
    std::vector<float> got;
    std::vector<int16_t> pcm;
    bool stopping = false;
    while (!stopping) {
        stopping = WaitForSingleObject(s->stopEvent, 10) == WAIT_OBJECT_0;
        const bool paused = s->clock.Paused();
        for (Track* t : s->Tracks()) {
            got.clear();
            bool alive = true;
            {
                std::lock_guard<std::mutex> lock(s->mu);
                if (t->source) alive = t->source->Read(got);
            }
            const float lv = MeterLevel(got.data(), got.size());
            t->level = std::max(lv, t->level.load() * 0.8f);
            if (!alive && !t->lost) {
                t->lost = true;
                const bool isOthers = t->others;
                RunOnUi([s, isOthers] { DeviceLost(s, isOthers); });
            }
            if (!paused) t->fifo.insert(t->fifo.end(), got.begin(), got.end());
        }
        if (paused) continue;
        const int64_t target = s->clock.Active(RecClock::Now()) * kRate / s->clock.freq - (stopping ? 0 : kLag);
        for (Track* t : s->Tracks()) {
            if (target <= t->produced) continue;
            const size_t n = (size_t)std::min<int64_t>(target - t->produced, kRate), ch = (size_t)t->channels;
            const size_t take = std::min(n, t->fifo.size() / ch);
            pcm.assign(n * ch, 0);
            for (size_t i = 0; i < take * ch; ++i) pcm[i] = (int16_t)std::clamp((int)std::lround(t->fifo[i] * 32767.f), -32768, 32767);
            t->fifo.erase(t->fifo.begin(), t->fifo.begin() + (ptrdiff_t)(take * ch));
            const size_t maxBacklog = (size_t)kRate / 5 * ch;  // over 200 ms queued: clock drift, drop it
            if (t->fifo.size() > maxBacklog) t->fifo.erase(t->fifo.begin(), t->fifo.end() - (ptrdiff_t)maxBacklog);
            t->writer.WriteAudio(pcm.data(), (uint32_t)n, t->produced * 10'000'000 / kRate);
            t->produced += (int64_t)n;
        }
    }
    {
        std::lock_guard<std::mutex> lock(s->mu);
        for (Track* t : s->Tracks()) t->source.reset();
    }
    if (SUCCEEDED(co)) CoUninitialize();
}

// A headset unplugged or the default speakers changed: carry on with the default device on the same track, and say so.
void DeviceLost(const std::shared_ptr<Session>& s, bool others) {
    if (s != g_session || s->phase != Phase::Recording) return;
    Track* t = others ? s->others.get() : s->you.get();
    if (!t) return;
    std::wstring err, name;
    std::unique_ptr<Source> next = g_meetingTestSources ? nullptr : others ? OpenSystemAudio(s->options.app, &err) : OpenMicrophone(L"", &name, &err);
    if (next) {
        {
            std::lock_guard<std::mutex> lock(s->mu);
            t->source = std::move(next);
        }
        t->lost = false;
        if (others) {
            s->notices.push_back(L"Others' sound moved to the new speakers.");
        } else {
            s->notices.push_back(L"Switched to " + name + L": the microphone was disconnected.");
            Toast(L"Now recording you on " + name, L"The microphone was disconnected.");
        }
        return;
    }
    if (others && !s->you) return StopMeetingRecording(false, L"system audio stopped");
    s->notices.push_back(others ? L"Others' sound stopped." : L"Your microphone stopped.");
    Toast(others ? L"Others' sound stopped" : L"Your microphone stopped",
          others ? L"The microphone is still recorded." : L"Others are still recorded.", 7000);
}

void Finished(const std::shared_ptr<Session>& s, const Meeting* saved) {
    if (s->hud) DestroyWindow(s->hud);
    s->hud = nullptr;
    if (g_session == s) g_session.reset();
    Changed();
    for (auto& fn : s->whenFinished) fn(saved);
}

void RemoveTemp(const std::wstring& tmp) {
    for (const wchar_t* f : {L"\\tracks\\others.m4a", L"\\tracks\\you.m4a"}) DeleteFileW((tmp + f).c_str());
    RemoveDirectoryW((tmp + L"\\tracks").c_str());
    RemoveDirectoryW(tmp.c_str());
}

void Abort(const std::shared_ptr<Session>& s, const std::wstring& error, const std::wstring& notice = {}) {
    if (s->thread.joinable()) {
        SetEvent(s->stopEvent);
        s->thread.join();
    }
    for (Track* t : s->Tracks()) t->writer.Finalize();
    RemoveTemp(s->tmp);
    Finished(s, nullptr);
    if (!error.empty()) Toast(L"Meeting recording failed", error, 7000);
    else if (!notice.empty()) Toast(notice);
}

// ---------- the bar ----------

constexpr int kHudW = 404, kHudH = 46;
enum HudPart { HudNone = -1, HudMark, HudPause, HudStop, HudDiscard };

struct HudLayout {
    float s = 1;
    RECT dot{}, time{}, meterOthers{}, meterYou{}, iconOthers{}, iconYou{}, buttons[4]{}, markCount{};
};

HudLayout LayoutHud(float s) {
    HudLayout l;
    l.s = s;
    auto S = [s](int v) { return Px(s, v); };
    const int cy = S(kHudH) / 2;
    int x = S(14);
    l.dot = {x, cy - S(5), x + S(10), cy + S(5)};
    x += S(20);
    l.time = {x, 0, x + S(62), S(kHudH)};
    x += S(70);
    l.iconOthers = {x, 0, x + S(14), S(kHudH)};
    l.meterOthers = {x + S(18), cy - S(3), x + S(64), cy + S(3)};
    x += S(76);
    l.iconYou = {x, 0, x + S(14), S(kHudH)};
    l.meterYou = {x + S(18), cy - S(3), x + S(64), cy + S(3)};
    int r = S(kHudW) - S(10);
    for (int i = HudDiscard; i >= HudMark; --i) {
        l.buttons[i] = {r - S(30), cy - S(15), r, cy + S(15)};
        r -= S(32);
        if (i == HudPause) r -= S(12);  // room for the marks' count
    }
    l.markCount = {l.buttons[HudMark].right, 0, l.buttons[HudMark].right + S(14), S(kHudH)};
    return l;
}

struct HudState {
    double elapsed = 0;
    float others = 0, you = 0;
    int markers = 0;
    bool paused = false, hasOthers = true, hasYou = true, blinkOff = false, flash = false;
    Phase phase = Phase::Recording;
    bool discarding = false;
    int hover = HudNone;
};

void DrawMeter(HDC dc, const RECT& r, float level, bool on) {
    const int rad = RectH(r);
    FillRounded(dc, r, rad, theme::kBgRaised);
    if (!on || level <= 0.02f) return;
    RECT f = r;
    f.right = f.left + std::max(RectH(r), (int)std::lround(RectW(r) * std::min(1.f, level)));
    FillRounded(dc, f, rad, level > 0.92f ? RGB(255, 149, 0) : theme::kAccent);
}

void PaintHud(HDC dc, const HudLayout& l, const HudState& st) {
    auto S = [&](int v) { return Px(l.s, v); };
    const RECT all{0, 0, S(kHudW), S(kHudH)};
    FillSolid(dc, all, theme::kBg);
    FillRounded(dc, all, S(12), theme::kSurface, theme::kBorder);
    SetBkMode(dc, TRANSPARENT);
    const COLORREF red = RGB(255, 69, 58);
    FillRounded(dc, l.dot, S(10), st.paused ? theme::kMuted : st.blinkOff && st.phase == Phase::Recording ? RGB(110, 40, 36) : red);
    HFONT ft = MakeFont(S(14), FW_SEMIBOLD), fi = MakeFont(S(12), FW_NORMAL, L"Segoe Fluent Icons"),
          fb = MakeFont(S(15), FW_NORMAL, L"Segoe Fluent Icons"), fc = MakeFont(S(10), FW_BOLD);
    HGDIOBJ old = SelectObject(dc, ft);
    SetTextColor(dc, theme::kText);
    std::wstring t = st.phase == Phase::Starting ? L"Starting…" : st.phase == Phase::Finishing ? (st.discarding ? L"Discarding…" : L"Saving…")
                                                                                                 : meeting_format::Clock(st.elapsed);
    RECT tr = l.time;
    DrawTextW(dc, t.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, fi);
    const bool live = st.phase == Phase::Recording && !st.paused;
    SetTextColor(dc, st.hasOthers ? theme::kTextDim : RGB(70, 70, 66));
    RECT io = l.iconOthers;
    DrawTextW(dc, L"\xE995", 1, &io, DT_CENTER | DT_VCENTER | DT_SINGLELINE);  // Volume
    SetTextColor(dc, st.hasYou ? theme::kTextDim : RGB(70, 70, 66));
    RECT iy = l.iconYou;
    DrawTextW(dc, L"\xE720", 1, &iy, DT_CENTER | DT_VCENTER | DT_SINGLELINE);  // Microphone
    DrawMeter(dc, l.meterOthers, live ? st.others : 0, st.hasOthers);
    DrawMeter(dc, l.meterYou, live ? st.you : 0, st.hasYou);
    const wchar_t* glyphs[4] = {L"\xE7C1", st.paused ? L"\xE768" : L"\xE769", L"\xE71A", L"\xE74D"};  // Flag, Play/Pause, Stop, Delete
    const COLORREF colors[4] = {theme::kAccent, theme::kText, red, theme::kMuted};
    const bool enabled[4] = {st.phase == Phase::Recording, st.phase == Phase::Recording, st.phase != Phase::Finishing, st.phase != Phase::Finishing};
    for (int i = 0; i < 4; ++i) {
        RECT b = l.buttons[i];
        if (st.hover == i && enabled[i]) FillRounded(dc, b, S(8), theme::kBgRaised);
        HFONT big = i == HudMark && st.flash ? MakeFont(S(20), FW_NORMAL, L"Segoe Fluent Icons") : nullptr;
        SelectObject(dc, big ? big : fb);
        SetTextColor(dc, enabled[i] ? colors[i] : RGB(70, 70, 66));
        DrawTextW(dc, glyphs[i], 1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, fb);
        if (big) DeleteObject(big);
    }
    if (st.markers > 0) {
        SelectObject(dc, fc);
        SetTextColor(dc, theme::kAccent);
        RECT mc = l.markCount;
        const std::wstring n = std::to_wstring(st.markers);
        DrawTextW(dc, n.c_str(), -1, &mc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(dc, old);
    for (HFONT f : {ft, fi, fb, fc}) DeleteObject(f);
}

HudState StateOf(const Session& s, int hover) {
    HudState st;
    st.elapsed = s.Elapsed();
    st.others = s.others ? s.others->level.load() : 0;
    st.you = s.you ? s.you->level.load() : 0;
    st.markers = (int)s.meeting.markers.size();
    st.paused = s.clock.Paused();
    st.hasOthers = s.others != nullptr;
    st.hasYou = s.you != nullptr;
    st.phase = s.phase;
    st.discarding = s.discarding;
    st.blinkOff = (GetTickCount64() / 500) % 2 == 1;
    st.flash = s.markFlash && GetTickCount64() - s.markFlash < 300;
    st.hover = hover;
    return st;
}

int g_hudHover = HudNone;

int HudHit(HWND h, POINT p) {
    const HudLayout l = LayoutHud((float)GetDpiForWindow(h) / 96.f);
    for (int i = 0; i < 4; ++i)
        if (PtInRect(&l.buttons[i], p)) return i;
    return HudNone;
}

void ConfirmDiscard(HWND owner) {
    auto s = g_session;
    if (!s || s->phase == Phase::Finishing) return;
    const std::wstring body = meeting_format::Clock(s->Elapsed()) + L" of audio will be thrown away.";
    TASKDIALOG_BUTTON buttons[] = {{IDYES, L"Discard"}, {IDNO, L"Keep Recording"}};
    TASKDIALOGCONFIG c{sizeof(c)};
    c.hwndParent = owner;
    c.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
    c.pszWindowTitle = kProductName;
    c.pszMainInstruction = L"Discard this meeting recording?";
    c.pszContent = body.c_str();
    c.cButtons = 2;
    c.pButtons = buttons;
    c.nDefaultButton = IDNO;
    int pressed = IDNO;
    if (SUCCEEDED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr)) && pressed == IDYES && g_session == s) StopMeetingRecording(true);
}

LRESULT CALLBACK HudProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h, &p);
            return HudHit(h, p) == HudNone ? HTCAPTION : HTCLIENT;  // drag anywhere but the buttons
        }
        case WM_MOUSEMOVE: {
            const int hit = HudHit(h, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (hit != g_hudHover) {
                g_hudHover = hit;
                InvalidateRect(h, nullptr, FALSE);
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0};
                TrackMouseEvent(&t);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_hudHover = HudNone;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            switch (HudHit(h, {GET_X_LPARAM(l), GET_Y_LPARAM(l)})) {
                case HudMark: MarkMeetingMoment(); break;
                case HudPause: ToggleMeetingPause(); break;
                case HudStop: StopMeetingRecording(false); break;
                case HudDiscard: ConfirmDiscard(h); break;
                default: break;
            }
            return 0;
        case WM_TIMER:
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_EXITSIZEMOVE:
            if (g_hooks.settings) {
                RECT r;
                GetWindowRect(h, &r);
                g_hooks.settings->WriteString(kSection, L"MeetingHUDOrigin", L"{" + std::to_wstring(r.left) + L", " + std::to_wstring(r.top) + L"}");
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            auto bmp = Bitmap::Create(RectW(rc), RectH(rc));
            {
                MemDC mem(bmp->Handle(), dc);
                if (g_session) PaintHud(mem, LayoutHud((float)GetDpiForWindow(h) / 96.f), StateOf(*g_session, g_hudHover));
                BitBlt(dc, 0, 0, RectW(rc), RectH(rc), mem, 0, 0, SRCCOPY);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND CreateHud() {
    static bool registered = false;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpfnWndProc = HudProc;
        wc.lpszClassName = L"AtherScreenshotMeetingBar";
        RegisterClassExW(&wc);
        registered = true;
    }
    POINT cursor;
    GetCursorPos(&cursor);
    const RECT work = MonitorRectAt(cursor, true);
    const float s = DpiScaleAt(cursor);
    const int w = Px(s, kHudW), hgt = Px(s, kHudH);
    POINT o{work.left + (RectW(work) - w) / 2, work.top + Px(s, 12)};
    const std::wstring saved = Setting(L"MeetingHUDOrigin");
    long sx = 0, sy = 0;
    if (swscanf_s(saved.c_str(), L"{%ld, %ld}", &sx, &sy) == 2) {
        const RECT want{sx, sy, sx + w, sy + hgt};
        const RECT mon = MonitorRectAt({sx + w / 2, sy + hgt / 2}, true);
        RECT inter;
        if (IntersectRect(&inter, &want, &mon) && EqualRect(&inter, &want)) o = {sx, sy};  // still fully on a screen
    }
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"AtherScreenshotMeetingBar", L"Meeting recording", WS_POPUP, o.x,
                             o.y, w, hgt, nullptr, nullptr, inst, nullptr);
    ExcludeFromCapture(h);
    PrepareChromeless(h, true);
    SetTimer(h, 1, 50, nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    return h;
}

// ---------- saving ----------

void Save(std::shared_ptr<Session> s, std::wstring note) {
    // On a worker: finish the files, give the folder its real name, write meeting.json, mix. Then back on the UI thread.
    const std::wstring dst = MeetingStore::Shared().UniqueFolder(MeetingFolderName(s->meeting.created, s->meeting.title));
    std::thread([s, dst, note] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Meeting& m = s->meeting;
        if (s->others && FAILED(s->others->writer.Finalize())) DeleteFileW(s->others->path.c_str());
        if (s->you && FAILED(s->you->writer.Finalize())) DeleteFileW(s->you->path.c_str());
        m.hasOthers = m.hasOthers && s->others && FileExists(s->others->path);
        m.hasYou = m.hasYou && s->you && FileExists(s->you->path);
        if (!m.hasOthers && !m.hasYou) {
            RemoveTemp(s->tmp);
            if (SUCCEEDED(co)) CoUninitialize();
            return RunOnUi([s] {
                Finished(s, nullptr);
                Toast(L"Meeting recording failed", L"Nothing was recorded.", 7000);
            });
        }
        // The finished tracks get their real folder and meeting.json first, so whatever happens next (a failed mix, the app
        // quitting) they're listed, and the mix is retried at the next launch.
        if (MoveFileExW(s->tmp.c_str(), dst.c_str(), 0)) m.folder = dst;
        m.transcript = s->options.transcribe ? TranscriptState::Pending : TranscriptState::None;
        MeetingStore::Write(m);
        std::wstring mixError;
        const bool mixed = MixMeetingTracks(m, &mixError);
        if (SUCCEEDED(co)) CoUninitialize();
        RunOnUi([s, note, mixed, mixError] {
            const Meeting saved = s->meeting;
            MeetingStore::Shared().Save(saved);
            if (!mixed) Toast(L"The meeting's tracks are saved, but not mixed", mixError, 8000);
            Finished(s, &saved);
            const std::wstring id = saved.id;
            const int ms = (g_hooks.settings ? g_hooks.settings->toastMs : 2500) + 3500;
            Toast(note.empty() ? L"Meeting saved" : L"Meeting recording stopped: " + note,
                  saved.title + L"  ·  " + meeting_format::Clock(saved.duration) + (s->options.transcribe ? L"  ·  transcribing on this PC…" : L""), ms,
                  [id] {
                      if (g_hooks.open) g_hooks.open(id);
                  });
            if (s->options.transcribe && g_hooks.transcribe) g_hooks.transcribe(id);
        });
    }).detach();
}

}  // namespace

// ---------- public ----------

MeetingRecordOptions MeetingRecordOptions::FromSettings(const Settings& s) {
    auto flag = [&](const wchar_t* key, bool def) {
        const std::wstring v = s.Raw(kSection, key, def ? L"1" : L"0");
        return v == L"1" || _wcsicmp(v.c_str(), L"true") == 0;
    };
    MeetingRecordOptions o;
    o.others = flag(L"MeetingSystemAudio", true);
    o.you = flag(L"MeetingMicrophone", true);
    o.app = s.Raw(kSection, L"MeetingApp", L"");
    o.micId = s.Raw(kSection, L"MeetingMicDevice", L"");
    o.transcribe = flag(L"MeetingTranscribe", true);
    return o;
}

void SetMeetingHooks(MeetingHooks hooks) { g_hooks = std::move(hooks); }

bool StartMeetingRecording(const MeetingRecordOptions& o, std::wstring* error) {
    if (g_session) return false;
    if (!o.others && !o.you) {
        Toast(L"Nothing to record", L"Turn on system audio or the microphone in Settings › Meetings.", 6000, [] {
            if (g_hooks.openSettings) g_hooks.openSettings();
        });
        if (error) *error = L"Nothing to record.";
        return false;
    }
    const std::wstring root = MeetingStore::Shared().Root();
    if (root.empty()) {
        if (error) *error = L"No captures folder.";
        return false;
    }
    auto s = std::make_shared<Session>();
    s->options = o;
    Meeting& m = s->meeting;
    m.id = NewUuid();
    m.created = NowSeconds();
    m.title = o.title.empty() ? L"Meeting " + meeting_format::DefaultTitle(m.created) : o.title;
    s->tmp = root + L"\\.recording-" + m.id;
    m.folder = s->tmp;
    SHCreateDirectoryExW(nullptr, (s->tmp + L"\\tracks").c_str(), nullptr);
    g_session = s;
    Changed();

    // Sources: either one may fail as long as the other works.
    std::wstring err;
    auto open = [&](bool others) -> std::unique_ptr<Source> {
        if (g_meetingTestSources) {
            auto t = g_meetingTestSources(others);
            if (!t) err = others ? L"No system audio." : L"No microphone found.";
            return t ? std::make_unique<TestSource>(std::move(t)) : nullptr;
        }
        if (others) return OpenSystemAudio(o.app, &err);
        std::wstring name;
        auto src = OpenMicrophone(o.micId, &name, &err);
        if (src) m.micName = name;
        return src;
    };
    std::wstring fail;
    for (bool others : {true, false}) {
        if (others ? !o.others : !o.you) continue;
        err.clear();
        auto src = open(others);
        if (!src) {
            s->notices.push_back((others ? L"Others' sound isn't recorded: " : L"Your microphone isn't recorded: ") + err);
            fail = err;
            continue;
        }
        auto t = std::make_unique<Track>();
        t->others = others;
        t->channels = others ? 2 : 1;
        t->path = s->tmp + (others ? L"\\tracks\\others.m4a" : L"\\tracks\\you.m4a");
        t->source = std::move(src);
        const HRESULT hr = t->writer.Begin(t->path, 0, 0, 0, kRate, t->channels, 0, false, 0, others ? 128000 : 96000);
        if (FAILED(hr)) {
            fail = L"Can't write the audio (" + HrText(hr) + L").";
            continue;
        }
        if (others) {
            m.hasOthers = true;
            if (!o.app.empty()) m.app = MeetingAppName(o.app);
            s->others = std::move(t);
        } else {
            m.hasYou = true;
            s->you = std::move(t);
        }
    }
    if (!s->others && !s->you) {
        Abort(s, fail.empty() ? L"Nothing to record." : fail);
        if (error) *error = fail;
        return false;
    }

    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    s->clock.freq = f.QuadPart;
    s->clock.start = RecClock::Now();
    s->phase = Phase::Recording;
    s->thread = std::thread(Run, s);
    s->hud = CreateHud();
    Changed();
    if (s->notices.size()) {
        std::wstring body;
        for (const auto& n : s->notices) body += (body.empty() ? L"" : L"\n") + n;
        Toast(L"Recording the meeting", body, 7000);
    }
    // Recording people is regulated in many places: the first time, say so once.
    if (g_hooks.settings && Setting(L"MeetingConsentShown", L"0") != L"1") {
        g_hooks.settings->WriteString(kSection, L"MeetingConsentShown", L"1");
        SetTimer(nullptr, 0, 2500, [](HWND, UINT, UINT_PTR id, DWORD) {
            KillTimer(nullptr, id);
            Toast(L"Let everyone know you're recording", L"Recording a call may need everyone's consent where you or they are.", 8000);
        });
    }
    return true;
}

bool MeetingRecorderActive() { return g_session != nullptr; }
bool MeetingRecording() { return g_session && g_session->phase == Phase::Recording; }
bool MeetingPaused() { return MeetingRecording() && g_session->clock.Paused(); }
double MeetingElapsed() { return g_session ? g_session->Elapsed() : 0; }
const Meeting* RecordingMeeting() { return g_session ? &g_session->meeting : nullptr; }

void ToggleMeetingPause() {
    if (!MeetingRecording()) return;
    if (g_session->clock.Paused()) g_session->clock.Resume();
    else g_session->clock.Pause();
    if (g_session->hud) InvalidateRect(g_session->hud, nullptr, FALSE);
    Changed();
}

bool MarkMeetingMoment(const std::wstring& label, double at) {
    if (!MeetingRecording()) return false;
    Meeting& m = g_session->meeting;
    MeetingMarker mk;
    mk.id = NewUuid();
    mk.time = std::max(0.0, at >= 0 ? std::min(at, g_session->Elapsed()) : g_session->Elapsed());
    mk.label = label.empty() ? L"Marked moment " + std::to_wstring(m.markers.size() + 1) : label;
    m.markers.push_back(mk);
    g_session->markFlash = GetTickCount64();
    if (g_session->hud) InvalidateRect(g_session->hud, nullptr, FALSE);
    return true;
}

void StopMeetingRecording(bool discard, const std::wstring& reason) {
    auto s = g_session;
    if (!s || s->phase != Phase::Recording) return;
    if (s->clock.Paused()) s->clock.Resume();
    s->finalDuration = s->Elapsed();
    s->phase = Phase::Finishing;
    s->discarding = discard;
    if (s->hud) InvalidateRect(s->hud, nullptr, FALSE);
    SetEvent(s->stopEvent);
    if (s->thread.joinable()) s->thread.join();  // flushes up to the clock: a few milliseconds
    Changed();
    if (discard) return Abort(s, L"", L"Meeting recording discarded");
    s->meeting.duration = s->finalDuration;
    Save(s, reason);
}

void WhenMeetingFinishes(std::function<void(const Meeting*)> fn) {
    if (g_session) g_session->whenFinished.push_back(std::move(fn));
    else fn(nullptr);
}

void RetryMeetingMixes() {
    std::vector<Meeting> todo;
    for (const auto& m : MeetingStore::Shared().All())
        if (NeedsMix(m) && !MeetingStore::FolderInUse(m.id)) todo.push_back(m);
    if (todo.empty()) return;
    std::thread([todo] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (const auto& m : todo) MixMeetingTracks(m, nullptr);
        if (SUCCEEDED(co)) CoUninitialize();
    }).detach();
}

std::vector<std::pair<std::wstring, std::wstring>> MeetingMicrophones(const std::wstring& current) {
    std::vector<std::pair<std::wstring, std::wstring>> out;
    auto en = Enumerator();
    std::wstring def;
    ComPtr<IMMDevice> d;
    if (en && SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, &d))) def = DeviceName(d.Get());
    out.push_back({L"", def.empty() ? L"System default" : L"System default (" + def + L")"});
    ComPtr<IMMDeviceCollection> all;
    UINT n = 0;
    if (en && SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &all)) && SUCCEEDED(all->GetCount(&n))) {
        for (UINT i = 0; i < n; ++i) {
            ComPtr<IMMDevice> dev;
            LPWSTR id = nullptr;
            if (FAILED(all->Item(i, &dev)) || FAILED(dev->GetId(&id))) continue;
            out.push_back({id, DeviceName(dev.Get())});
            CoTaskMemFree(id);
        }
    }
    if (!current.empty() && std::none_of(out.begin(), out.end(), [&](const auto& c) { return c.first == current; }))
        out.push_back({current, L"A microphone that isn't connected"});
    return out;
}

namespace {
const std::pair<const wchar_t*, const wchar_t*> kKnownApps[] = {
    {L"Zoom.exe", L"Zoom"}, {L"ms-teams.exe", L"Microsoft Teams"}, {L"Teams.exe", L"Microsoft Teams (classic)"}, {L"slack.exe", L"Slack"},
    {L"CiscoCollabHost.exe", L"Webex"}, {L"webexmta.exe", L"Webex"}, {L"Discord.exe", L"Discord"}, {L"WhatsApp.exe", L"WhatsApp"},
    {L"chrome.exe", L"Google Chrome"}, {L"msedge.exe", L"Microsoft Edge"}, {L"firefox.exe", L"Firefox"}, {L"brave.exe", L"Brave"},
    {L"Skype.exe", L"Skype"}, {L"RingCentral.exe", L"RingCentral"}, {L"g2mcomm.exe", L"GoTo Meeting"}, {L"Telegram.exe", L"Telegram"},
};
}  // namespace

std::wstring MeetingAppName(const std::wstring& exe) {
    for (const auto& k : kKnownApps)
        if (_wcsicmp(k.first, exe.c_str()) == 0) return k.second;
    std::wstring n = exe;
    if (n.size() > 4 && _wcsicmp(n.c_str() + n.size() - 4, L".exe") == 0) n.resize(n.size() - 4);
    return n;
}

std::vector<std::pair<std::wstring, std::wstring>> MeetingAppChoices(const std::wstring& current) {
    std::vector<std::pair<std::wstring, std::wstring>> out{{L"", L"All apps (everyone in any call)"}};
    // Running apps with a window: the known meeting apps first, then the others by name.
    std::vector<std::wstring> running;
    EnumWindows(
        [](HWND h, LPARAM p) {
            if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || GetWindowTextLengthW(h) == 0) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == GetCurrentProcessId()) return TRUE;
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!proc) return TRUE;
            wchar_t path[MAX_PATH];
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(proc, 0, path, &n)) {
                auto* v = reinterpret_cast<std::vector<std::wstring>*>(p);
                const std::wstring exe = FileNameOf(path);
                if (_wcsicmp(exe.c_str(), L"explorer.exe") && std::none_of(v->begin(), v->end(), [&](const std::wstring& e) { return _wcsicmp(e.c_str(), exe.c_str()) == 0; }))
                    v->push_back(exe);
            }
            CloseHandle(proc);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&running));
    auto has = [&](const std::wstring& exe) {
        return std::any_of(out.begin(), out.end(), [&](const auto& c) { return _wcsicmp(c.first.c_str(), exe.c_str()) == 0; });
    };
    for (const auto& k : kKnownApps)
        for (const auto& r : running)
            if (_wcsicmp(k.first, r.c_str()) == 0 && !has(r)) out.push_back({r, k.second});
    std::sort(running.begin(), running.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    for (const auto& r : running)
        if (!has(r)) out.push_back({r, MeetingAppName(r)});
    if (!current.empty() && !has(current)) out.push_back({current, MeetingAppName(current) + L" (not running)"});
    return out;
}

std::wstring CallAppOf(const std::vector<std::wstring>& micUsers) {
    static const std::pair<const wchar_t*, const wchar_t*> packaged[] = {
        {L"MSTeams_", L"Microsoft Teams"}, {L"MicrosoftTeams_", L"Microsoft Teams"}, {L"5319275A.WhatsAppDesktop_", L"WhatsApp"},
        {L"Microsoft.SkypeApp_", L"Skype"}, {L"Zoom.Zoom_", L"Zoom"}, {L"TelegramMessengerLLP.TelegramDesktop_", L"Telegram"},
    };
    const std::wstring self = LowerText(SelfExePath());
    for (const auto& key : micUsers) {
        for (const auto& p : packaged)
            if (_wcsnicmp(key.c_str(), p.first, wcslen(p.first)) == 0) return p.second;
        std::wstring path = key;
        std::replace(path.begin(), path.end(), L'#', L'\\');
        if (LowerText(path) == self) continue;
        const std::wstring exe = FileNameOf(path);
        for (const auto& k : kKnownApps)
            if (_wcsicmp(k.first, exe.c_str()) == 0) return k.second;
    }
    return L"";
}

std::vector<std::wstring> AppsUsingMicrophone() {
    std::vector<std::wstring> out;
    // HKCU\...\ConsentStore\microphone\<app> and ...\microphone\NonPackaged\<path>: LastUsedTimeStop is 0 while in use.
    auto scan = [&](const std::wstring& base) {
        HKEY k;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, base.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return;
        wchar_t name[512];
        for (DWORD i = 0;; ++i) {
            DWORD n = 512;
            if (RegEnumKeyExW(k, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            ULONGLONG start = 0, stop = 1;
            DWORD sz = sizeof(start);
            RegGetValueW(k, name, L"LastUsedTimeStart", RRF_RT_REG_QWORD, nullptr, &start, &sz);
            sz = sizeof(stop);
            RegGetValueW(k, name, L"LastUsedTimeStop", RRF_RT_REG_QWORD, nullptr, &stop, &sz);
            if (start && !stop) out.push_back(name);
        }
        RegCloseKey(k);
    };
    const std::wstring root = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
    scan(root);
    scan(root + L"\\NonPackaged");
    return out;
}

namespace {
struct Detector {
    UINT_PTR timer = 0;
    std::wstring inCall;
    ULONGLONG quietSince = 0;
    bool offeredStop = false;
} g_detector;

void PollCalls() {
    Detector& d = g_detector;
    const std::wstring app = CallAppOf(AppsUsingMicrophone());
    if (!app.empty() && d.inCall.empty()) {
        d.inCall = app;
        d.quietSince = 0;
        d.offeredStop = false;
        if (MeetingRecorderActive()) return;
        const std::wstring hk = g_hooks.hotkey ? g_hooks.hotkey(L"RecordMeeting") : L"";
        Toast(L"Record this meeting?", app + L" is using the microphone. Click to record the call's sound" + (hk.empty() ? L"" : L", or press " + hk) + L".",
              12000, [] {
                  if (!MeetingRecorderActive() && g_hooks.settings) StartMeetingRecording(MeetingRecordOptions::FromSettings(*g_hooks.settings));
              });
    } else if (app.empty() && !d.inCall.empty()) {
        if (!d.quietSince) d.quietSince = GetTickCount64();
        // A short drop (muting, switching microphones) isn't the end of the call.
        if (GetTickCount64() - d.quietSince > 20000) {
            const std::wstring was = d.inCall;
            d.inCall.clear();
            if (MeetingRecording() && !d.offeredStop) {
                d.offeredStop = true;
                Toast(L"Did the call end?", was + L" stopped using the microphone. Click to stop and save the meeting recording.", 15000,
                      [] { StopMeetingRecording(); });
            }
        }
    } else if (!app.empty()) {
        d.quietSince = 0;
    }
}
}  // namespace

void ApplyMeetingDetector(bool on) {
    if (on && !g_detector.timer) {
        g_detector.timer = SetTimer(nullptr, 0, 3000, [](HWND, UINT, UINT_PTR, DWORD) { PollCalls(); });
    } else if (!on && g_detector.timer) {
        KillTimer(nullptr, g_detector.timer);
        g_detector = {};
    }
}

BitmapPtr MeetingHudSnapshot(double elapsed, float others, float you, int markers, bool paused, bool hasOthers, bool hasYou) {
    const HudLayout l = LayoutHud(2);
    auto bmp = Bitmap::Create(Px(2, kHudW), Px(2, kHudH));
    HudState st;
    st.elapsed = elapsed;
    st.others = others;
    st.you = you;
    st.markers = markers;
    st.paused = paused;
    st.hasOthers = hasOthers;
    st.hasYou = hasYou;
    {
        MemDC dc(bmp->Handle());
        PaintHud(dc, l, st);
    }
    for (int i = 0, n = bmp->Width() * bmp->Height(); i < n; ++i) bmp->Bits()[i] |= 0xFF000000;
    return bmp;
}

// ---------- tests ----------

namespace {

// A tone on one side and silence-with-gaps on the other, delivered as a real device would: in bursts, sometimes nothing.
class ToneSource : public MeetingTestSource {
public:
    ToneSource(int channels, double freq, bool gappy) : ch_(channels), freq_(freq), gappy_(gappy), last_(GetTickCount64()) {}
    bool Read(std::vector<float>& out) override {
        const ULONGLONG now = GetTickCount64();
        const size_t frames = (size_t)((now - last_) * kRate / 1000);
        last_ = now;
        if (gappy_ && (now / 300) % 2) return true;  // a quiet loopback sends nothing at all
        for (size_t i = 0; i < frames; ++i, ++n_) {
            const float v = 0.3f * (float)std::sin(2 * 3.14159265358979 * freq_ * (double)n_ / kRate);
            for (int c = 0; c < ch_; ++c) out.push_back(v);
        }
        return true;
    }

private:
    int ch_;
    double freq_;
    bool gappy_;
    ULONGLONG last_;
    uint64_t n_ = 0;
};

void PumpUntil(const std::function<bool()>& done, int ms) {
    const ULONGLONG end = GetTickCount64() + (ULONGLONG)ms;
    MSG msg;
    while (!done() && GetTickCount64() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

}  // namespace

ATHER_TEST(meeting_recorder_records_two_tracks_on_one_timeline) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring captures = std::wstring(tmp) + L"AtherMeetingRec-" + std::to_wstring(GetTickCount64());
    auto& store = MeetingStore::Shared();
    const std::wstring before = store.Root();
    store.SetCapturesFolder(captures);
    g_meetingTestSources = [](bool others) -> std::unique_ptr<MeetingTestSource> {
        return std::make_unique<ToneSource>(others ? 2 : 1, others ? 440 : 220, others);
    };
    MeetingRecordOptions o;
    o.transcribe = false;
    o.title = L"Recorder test";
    std::wstring err;
    CHECK(StartMeetingRecording(o, &err));
    CHECK(MeetingRecorderActive() && MeetingRecording());
    CHECK(!StartMeetingRecording(o));  // one at a time
    PumpUntil([] { return false; }, 700);
    CHECK(MarkMeetingMoment());
    ToggleMeetingPause();
    CHECK(MeetingPaused());
    const double atPause = MeetingElapsed();
    PumpUntil([] { return false; }, 400);
    CHECK_NEAR(MeetingElapsed(), atPause, 0.02);  // paused time isn't counted
    ToggleMeetingPause();
    PumpUntil([] { return false; }, 700);
    const Meeting* live = RecordingMeeting();
    CHECK(live && live->markers.size() == 1 && live->markers[0].label == L"Marked moment 1");
    bool done = false;
    Meeting saved;
    WhenMeetingFinishes([&](const Meeting* m) {
        done = true;
        if (m) saved = *m;
    });
    StopMeetingRecording();
    PumpUntil([&] { return done; }, 20000);
    CHECK(done && !MeetingRecorderActive());
    CHECK(saved.hasOthers && saved.hasYou);
    CHECK_NEAR(saved.duration, 1.4, 0.3);
    CHECK(saved.folder.find(L".recording-") == std::wstring::npos);
    CHECK(FileExists(saved.AudioPath()) && FileExists(saved.JsonPath()));
    CHECK(FileExists(saved.TrackPath(Speaker::Others)) && FileExists(saved.TrackPath(Speaker::Me)));
    // Both tracks are as long as the recording, the quiet gaps padded with silence.
    PcmBuffer a, b, mix;
    CHECK(ReadPcm(saved.TrackPath(Speaker::Others), &a) && ReadPcm(saved.TrackPath(Speaker::Me), &b) && ReadPcm(saved.AudioPath(), &mix));
    CHECK_EQ(a.channels, 2);
    CHECK_EQ(b.channels, 1);
    CHECK_NEAR(a.Seconds(), saved.duration, 0.15);
    CHECK_NEAR(b.Seconds(), saved.duration, 0.15);
    CHECK_NEAR(mix.Seconds(), saved.duration, 0.15);
    const auto back = MeetingStore::Read(saved.folder);
    CHECK(back && back->markers.size() == 1 && back->transcript == TranscriptState::None && back->title == L"Recorder test");
    CHECK(store.Find(saved.id).has_value());

    // Discarding leaves nothing behind.
    CHECK(StartMeetingRecording(o));
    PumpUntil([] { return false; }, 300);
    done = false;
    WhenMeetingFinishes([&](const Meeting* m) { done = m == nullptr; });
    StopMeetingRecording(true);
    CHECK(done);
    store.Reload();
    CHECK_EQ(store.All().size(), 1u);
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((store.Root() + L"\\.recording-*").c_str(), &fd);
    CHECK(f == INVALID_HANDLE_VALUE);
    if (f != INVALID_HANDLE_VALUE) FindClose(f);

    // A mix that was cut off is redone.
    DeleteFileW(saved.AudioPath().c_str());
    store.Reload();
    const auto unmixed = store.Find(saved.id);
    CHECK(unmixed && NeedsMix(*unmixed));
    if (unmixed) CHECK(MixMeetingTracks(*unmixed, nullptr) && FileExists(saved.AudioPath()));

    // Only a microphone that works: still recorded, with a notice.
    g_meetingTestSources = [](bool others) -> std::unique_ptr<MeetingTestSource> {
        return others ? nullptr : std::make_unique<ToneSource>(1, 220, false);
    };
    CHECK(StartMeetingRecording(o));
    CHECK(RecordingMeeting() && !RecordingMeeting()->hasOthers && RecordingMeeting()->hasYou);
    PumpUntil([] { return false; }, 300);
    done = false;
    WhenMeetingFinishes([&](const Meeting* m) { done = m && !m->hasOthers && m->hasYou; });
    StopMeetingRecording();
    PumpUntil([&] { return done; }, 20000);
    CHECK(done);
    // Nothing works: refused.
    g_meetingTestSources = [](bool) -> std::unique_ptr<MeetingTestSource> { return nullptr; };
    CHECK(!StartMeetingRecording(o, &err));
    CHECK(!MeetingRecorderActive());

    g_meetingTestSources = nullptr;
    HideToast();
    store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);  // Root() ends in \\Meetings
    SHFILEOPSTRUCTW op{};
    const std::wstring from = captures + std::wstring(1, L'\0');
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NO_UI;
    SHFileOperationW(&op);
}

ATHER_TEST(meeting_app_names_and_bar_snapshot) {
    CHECK_EQ(MeetingAppName(L"Zoom.exe"), std::wstring(L"Zoom"));
    CHECK_EQ(MeetingAppName(L"ZOOM.EXE"), std::wstring(L"Zoom"));
    CHECK_EQ(MeetingAppName(L"obs64.exe"), std::wstring(L"obs64"));
    const auto apps = MeetingAppChoices(L"Gone.exe");
    CHECK(apps.size() >= 2 && apps[0].first.empty() && apps.back().second == L"Gone (not running)");
    const auto mics = MeetingMicrophones(L"{gone}");
    CHECK(mics.size() >= 2 && mics[0].first.empty() && mics.back().second == L"A microphone that isn't connected");
    // Calls: a meeting app on the microphone, found by its packaged name or its exe path; other apps are no call.
    CHECK_EQ(CallAppOf({L"MSTeams_8wekyb3d8bbwe"}), std::wstring(L"Microsoft Teams"));
    CHECK_EQ(CallAppOf({L"C:#Program Files#Zoom#bin#Zoom.exe"}), std::wstring(L"Zoom"));
    CHECK_EQ(CallAppOf({L"C:#Tools#obs64.exe", L"C:#Program Files#Google#Chrome#Application#chrome.exe"}), std::wstring(L"Google Chrome"));
    CHECK(CallAppOf({L"C:#Tools#obs64.exe"}).empty());
    std::wstring self = SelfExePath();
    std::replace(self.begin(), self.end(), L'\\', L'#');
    CHECK(CallAppOf({self}).empty());
    (void)AppsUsingMicrophone();  // reads the registry without failing
    auto bar = MeetingHudSnapshot(754, 0.7f, 0.4f, 2, false);
    CHECK(bar && bar->Width() == 808 && bar->Height() == 92);
    wchar_t out[MAX_PATH];
    if (GetEnvironmentVariableW(L"ATHER_TEST_OUT", out, MAX_PATH)) {
        CHECK(SavePng(*bar, std::wstring(out) + L"\\meeting-bar.png"));
        CHECK(SavePng(*MeetingHudSnapshot(61, 0, 0, 0, true, true, false), std::wstring(out) + L"\\meeting-bar-paused.png"));
    }
}

}  // namespace ather
