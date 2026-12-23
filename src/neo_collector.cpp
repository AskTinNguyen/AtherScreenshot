#include "neo_collector.h"

#include "common.h"  // first: Windows without min/max macros

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>

#include "audio_dsp.h"
#include "meeting_audio.h"
#include "meeting_cleanup.h"
#include "meeting_store.h"
#include "meeting_transcribe.h"
#include "ogg_opus.h"
#include "opus_decode.h"
#include "selftest.h"
#include "toast.h"

#include <shlobj.h>

namespace ather {

namespace {

NeoCollectorHost g_host;

std::wstring Get(const wchar_t* key, const wchar_t* def = L"") { return g_host.get ? g_host.get(key, def) : def; }
void Set(const wchar_t* key, const std::wstring& v) {
    if (g_host.set) g_host.set(key, v);
}

// ---------- what the UI sees (UI thread) ----------

struct Ui {
    NeoPhase phase = NeoPhase::Off;
    std::wstring why;  // Away / Blocked
    size_t got = 0, of = 0;
    bool connected = false;
    int micGain = -1, battery = -1;
    int64_t totalKB = 0, freeKB = 0;
    double recordingSince = 0;
    bool recordStartQueued = false;
    std::wstring lastTakeId;
    double lastTake = 0;
    std::vector<std::pair<int, std::function<void()>>> listeners;
    int nextToken = 1;
} g_ui;

void Notify() {
    const auto copy = g_ui.listeners;
    for (const auto& [t, fn] : copy) fn();
}

void SetPhase(NeoPhase p, const std::wstring& why = {}) {
    g_ui.phase = p;
    g_ui.why = why;
    Notify();
}

// ---------- the worker ----------

// One collecting session: a thread that owns the link. Cancelled by Stop; the UI talks to it through flags and a queue.
struct Worker {
    std::thread thread;
    std::mutex m;
    std::condition_variable cv;
    std::atomic<bool> cancelled{false};
    bool checkNow = false, gainFlag = false;
    int wantedGain = 0;
    uint64_t address = 0;
    bool quiet = false;
    std::unique_ptr<NeoLink> link;
    // Commands for the recorder, each with a deadline: a recording asked for now must not start hours later.
    struct Action {
        std::chrono::steady_clock::time_point deadline;
        std::function<void(NeoLink&)> run;
        std::function<void()> expired;  // on the UI thread
    };
    std::deque<Action> actions;
    bool recordingFromHere = false;  // mirrors g_ui.recordingSince != 0 || queued, for the worker

    // Sleeps up to `ms`, waking early when cancelled or asked to check now.
    void Nap(int ms) {
        std::unique_lock lock(m);
        cv.wait_for(lock, std::chrono::milliseconds(ms), [&] { return cancelled.load() || checkNow || gainFlag || !actions.empty(); });
    }
};

std::shared_ptr<Worker> g_worker;  // UI thread

std::wstring SeenPath() { return SupportFolder() + L"\\recorder-seen.txt"; }

// The MD5s of recordings already collected (the last 1000), so one offered again isn't collected twice. Any thread.
std::mutex g_seenLock;
bool Seen(const std::string& md5) {
    std::lock_guard lock(g_seenLock);
    std::string all;
    if (!ReadFileBytes(SeenPath(), &all)) return false;
    return all.find(md5) != std::string::npos;
}
void Remember(const std::string& md5) {
    std::lock_guard lock(g_seenLock);
    std::string all;
    ReadFileBytes(SeenPath(), &all);
    std::vector<std::string> lines;
    size_t at = 0;
    while (at < all.size()) {
        const size_t nl = all.find('\n', at);
        const std::string line = all.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        if (!line.empty()) lines.push_back(line);
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    lines.push_back(md5);
    if (lines.size() > 1000) lines.erase(lines.begin(), lines.end() - 1000);
    std::string out;
    for (const auto& l : lines) out += l + "\n";
    SHCreateDirectoryExW(nullptr, SupportFolder().c_str(), nullptr);
    WriteFileAtomically(SeenPath(), out);
}

void Post(std::function<void()> fn) { RunOnUi(std::move(fn)); }

// The recorder's status, as the UI shows it.
void PublishStatus(const std::map<uint8_t, neo::Bytes>& st) {
    int gain = -1, battery = -1;
    int64_t total = 0, free = 0;
    if (auto it = st.find(neo::kAttrMicGain); it != st.end() && !it->second.empty()) gain = it->second[0];
    if (auto it = st.find(neo::kAttrBattery); it != st.end() && !it->second.empty() && it->second[0] <= 100) battery = it->second[0];
    const auto it = st.find(neo::kAttrStorage);
    if (const auto s = neo::ParseStorage(it == st.end() ? nullptr : &it->second)) {
        total = s->totalKB;
        free = s->freeKB;
    }
    Post([gain, battery, total, free] {
        if (gain >= 0) g_ui.micGain = gain;
        if (battery >= 0) g_ui.battery = battery;
        if (total > 0) {
            g_ui.totalKB = total;
            g_ui.freeKB = free;
        }
        Notify();
    });
}

// Reads the status, and sets the mic gain when it isn't what's wanted (only while it isn't recording).
void SyncGain(Worker& w, NeoLink& l, std::chrono::steady_clock::time_point* checkedAt) {
    int want;
    bool recordingHere;
    {
        std::lock_guard lock(w.m);
        w.gainFlag = false;
        want = w.wantedGain;
        recordingHere = w.recordingFromHere;
    }
    *checkedAt = std::chrono::steady_clock::now();
    auto st = l.ReadStatus();
    const auto rec = st.find(neo::kAttrRecord);
    const bool idle = rec != st.end() && !rec->second.empty() && rec->second[0] == 0 && !recordingHere;
    const auto have = st.find(neo::kAttrMicGain);
    if (want > 0 && idle && have != st.end() && !have->second.empty() && have->second[0] != want) {
        l.SetAttr(neo::kAttrMicGain, {(uint8_t)want});
        Sleep(300);
        st = l.ReadStatus();
    }
    PublishStatus(st);
}

void Saved(const Meeting& m, bool decoded, const std::wstring& error);

// Pulls the pending recording if it's one this PC hasn't collected yet.
void CollectOnce(NeoLink& l) {
    NeoError err = NeoError::None;
    const auto key = l.PendingKey(&err);
    if (!key) {
        if (err == NeoError::Disconnected) throw err;
        return;
    }
    std::string md5;
    size_t size = 0;
    l.Open(*key, &md5, &size);
    if (!md5.empty() && Seen(md5)) return;  // offered again: already in Meetings
    Post([size] {
        g_ui.got = 0;
        g_ui.of = size;
        SetPhase(NeoPhase::Receiving);
    });
    neo::Bytes data;
    auto lastPost = std::chrono::steady_clock::now();
    const bool ok = l.Pull(*key, size, [&](size_t got) {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastPost < std::chrono::milliseconds(250)) return;
        lastPost = now;
        Post([got] {
            g_ui.got = got;
            Notify();
        });
    }, &data, &err);
    Post([] { SetPhase(NeoPhase::Waiting); });
    if (!ok) {
        if (err == NeoError::Disconnected) throw err;
        return;
    }
    const std::string got = Md5Hex(data.data(), data.size());
    if (!md5.empty() && got != md5) {
        Post([] { ShowToast(L"A recording didn't come through whole", L"It will be tried again.", nullptr, nullptr, 5000); });
        return;
    }
    if (Seen(got)) return;
    // Saved into Meetings: the folder named here, the store told on the UI thread.
    struct Ask {
        std::mutex m;
        std::condition_variable cv;
        bool have = false;
        std::wstring root;
        bool transcribe = true;
    };
    const auto ask = std::make_shared<Ask>();  // outlives this call if the UI thread answers late
    Post([ask] {
        std::lock_guard lock(ask->m);
        ask->root = MeetingStore::Shared().Root();
        ask->transcribe = Get(L"MeetingTranscribe", L"1") != L"0";
        ask->have = true;
        ask->cv.notify_all();
    });
    std::wstring root;
    bool transcribe = true;
    {
        std::unique_lock lock(ask->m);
        if (!ask->cv.wait_for(lock, std::chrono::seconds(10), [&] { return ask->have; })) return;
        root = ask->root;
        transcribe = ask->transcribe;
    }
    if (root.empty()) return;
    const double created = NowSeconds();
    std::wstring folder = root + L"\\" + MeetingFolderName(created, NeoTakeTitle(created));
    for (int i = 2; GetFileAttributesW(folder.c_str()) != INVALID_FILE_ATTRIBUTES; ++i)
        folder = root + L"\\" + MeetingFolderName(created, NeoTakeTitle(created) + L" " + std::to_wstring(i));
    Meeting m;
    bool decoded = false;
    std::wstring error;
    if (!SaveNeoTake(std::string(data.begin(), data.end()), folder, created, transcribe, &m, &decoded, &error)) {
        Post([error] { ShowToast(L"Couldn't save a recording from your Neo", error, nullptr, nullptr, 7000); });
        return;
    }
    Remember(got);
    Post([m, decoded, error] { Saved(m, decoded, error); });
}

void Run(std::shared_ptr<Worker> w) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int misses = 0;
    bool announced = w->quiet;
    while (!w->cancelled) {
        if (!w->link) w->link = std::make_unique<NeoLink>();
        NeoLink& l = *w->link;
        std::weak_ptr<Worker> weak = w;
        l.onDisconnect = [weak] {
            if (const auto s = weak.lock()) {
                s->cv.notify_all();
                Post([] {
                    if (g_worker) SetPhase(NeoPhase::Away, L"Out of range · reconnects by itself");
                });
            }
        };
        try {
            if (!l.Connected()) {
                Post([] { SetPhase(NeoPhase::Connecting); });
                NeoError err = NeoError::None;
                if (!l.Connect(w->address, 25, &err)) throw err;
                const std::wstring serial = l.serial;
                Post([serial] {
                    if (!serial.empty()) Set(L"RecorderDeviceSerial", serial);
                });
                misses = 0;
            }
            auto checkedAt = std::chrono::steady_clock::time_point{};
            SyncGain(*w, l, &checkedAt);
            Post([] {
                g_ui.connected = true;
                SetPhase(NeoPhase::Waiting);
            });
            if (!announced) {
                announced = true;
                Post([] {
                    ShowToast(L"Connected to your Boya Notra Neo", L"Record on it as usual: each recording lands in Meetings when you stop it.", nullptr,
                              nullptr, 4000);
                });
            }
            while (!w->cancelled && l.Connected()) {
                // The Neo sometimes falls back to its own 24 dB while connected, so the wanted level is checked every 30 s.
                bool gainDue;
                {
                    std::lock_guard lock(w->m);
                    gainDue = w->gainFlag || (w->wantedGain > 0 && std::chrono::steady_clock::now() - checkedAt > std::chrono::seconds(30));
                }
                if (gainDue) SyncGain(*w, l, &checkedAt);
                // Queued commands (start / stop a recording), dropping the expired ones.
                while (true) {
                    Worker::Action a;
                    {
                        std::lock_guard lock(w->m);
                        if (w->actions.empty()) break;
                        a = std::move(w->actions.front());
                        w->actions.pop_front();
                    }
                    if (std::chrono::steady_clock::now() > a.deadline) {
                        if (a.expired) Post(a.expired);
                        continue;
                    }
                    a.run(l);
                }
                bool recordingHere;
                {
                    std::lock_guard lock(w->m);
                    recordingHere = w->recordingFromHere;
                }
                // Never ask for files while it records (by its button, the Boya app or this PC): that ends the recording.
                if (!recordingHere && l.IsRecording() == false) CollectOnce(l);
                {
                    std::lock_guard lock(w->m);
                    w->checkNow = false;
                }
                w->Nap(3000);
            }
        } catch (NeoError e) {
            if (w->cancelled) break;
            if (e == NeoError::NoBluetooth) {
                Post([] {
                    g_ui.connected = false;
                    SetPhase(NeoPhase::Blocked, L"This PC has no Bluetooth LE");
                });
                break;
            }
            if (e == NeoError::BluetoothOff) {
                Post([] {
                    g_ui.connected = false;
                    SetPhase(NeoPhase::Blocked, L"Bluetooth is off on this PC");
                });
            } else {
                ++misses;
                Post([misses] {
                    g_ui.connected = false;
                    SetPhase(NeoPhase::Away, misses > 1 ? L"Not nearby · the Boya app may have it" : L"Not nearby · keeps trying");
                });
            }
        }
        if (w->cancelled) break;
        l.Disconnect();
        Post([] {
            g_ui.connected = false;
            Notify();
        });
        // Not found or dropped: the recorder sleeps, walks away, or the phone has it. Back off up to a minute.
        const int wait = std::min(60, 10 * std::max(1, misses));
        for (int i = 0; i < wait * 2 && !w->cancelled; ++i) {
            std::unique_lock lock(w->m);
            if (w->cv.wait_for(lock, std::chrono::milliseconds(500), [&] { return w->cancelled.load() || w->checkNow; })) break;
        }
    }
    if (w->link) w->link->Disconnect();
    w->link.reset();
    CoUninitialize();
}

void Saved(const Meeting& m, bool decoded, const std::wstring& error) {
    auto& store = MeetingStore::Shared();
    store.Reload();
    const std::wstring id = m.id;
    g_ui.lastTake = NowSeconds();
    g_ui.lastTakeId = id;
    Notify();
    const std::wstring length = meeting_format::Clock(m.duration);
    ShowToast(L"New recording from your Neo (" + length + L")", decoded ? L"Click to open it in Meetings." : error, nullptr,
              [id] {
                  if (g_host.openMeeting) g_host.openMeeting(id);
              },
              decoded ? 6000 : 9000);
    if (!decoded) return;
    const bool transcribe = Get(L"MeetingTranscribe", L"1") != L"0";
    auto next = [id, transcribe](const std::wstring&) {
        if (transcribe) TranscribeMeeting(id);
    };
    // Clean up the sound first, so the transcript is made from (and the meeting opens with) the clearer version.
    if (Get(L"RecorderCleanSound", L"1") != L"0") {
        CleanUpSound(id, next);
    } else {
        next(L"");
    }
}

uint64_t DeviceAddress() {
    const std::wstring hex = Get(L"RecorderDeviceID");
    if (hex.empty()) return 0;
    try {
        return std::stoull(hex, nullptr, 16);
    } catch (...) {
        return 0;
    }
}

std::wstring Hex(uint64_t v) {
    wchar_t b[24];
    swprintf_s(b, L"%012llX", (unsigned long long)v);
    return b;
}

void Enqueue(double seconds, std::function<void(NeoLink&)> run, std::function<void()> expired) {
    if (!g_worker) NeoStart(true);
    if (!g_worker) {
        if (expired) expired();
        return;
    }
    {
        std::lock_guard lock(g_worker->m);
        g_worker->actions.push_back({std::chrono::steady_clock::now() + std::chrono::milliseconds((int64_t)(seconds * 1000)), std::move(run),
                                     std::move(expired)});
    }
    g_worker->cv.notify_all();
}

}  // namespace

void SetNeoCollectorHost(NeoCollectorHost host) { g_host = std::move(host); }

bool NeoHasDevice() { return DeviceAddress() != 0; }
bool NeoCollecting() { return g_worker != nullptr; }
bool NeoConnected() { return g_ui.connected; }
NeoPhase NeoCurrentPhase() { return g_ui.phase; }
bool NeoRecordingFromHere() { return g_ui.recordingSince > 0; }
std::wstring NeoLastTakeId() { return g_ui.lastTakeId; }
double NeoLastTakeTime() { return g_ui.lastTake; }
std::wstring NeoDeviceName() {
    const std::wstring n = Get(L"RecorderDeviceName");
    return n.empty() ? L"Boya Notra Neo" : n;
}

std::wstring NeoDeviceSerial() { return Get(L"RecorderDeviceSerial"); }

NeoReadings NeoCurrentReadings() { return {g_ui.micGain, g_ui.battery, g_ui.totalKB, g_ui.freeKB}; }

std::wstring NeoStatusText() {
    switch (g_ui.phase) {
        case NeoPhase::Off: return NeoHasDevice() ? L"Paused · the Boya app can use it" : L"Not set up";
        case NeoPhase::Connecting: return L"Looking for it…";
        case NeoPhase::Waiting:
            if (g_ui.recordingSince > 0) return L"Recording on the recorder · started " + meeting_format::DateTime(g_ui.recordingSince);
            return g_ui.lastTake > 0 ? L"Ready · last recording " + meeting_format::DateTime(g_ui.lastTake) : L"Ready · record on it, it lands here";
        case NeoPhase::Receiving:
            return g_ui.of > 0 ? L"Receiving a recording… " + std::to_wstring(std::min<size_t>(100, g_ui.got * 100 / std::max<size_t>(g_ui.of, 1))) + L"%"
                               : L"Receiving a recording…";
        case NeoPhase::Away:
        case NeoPhase::Blocked: return g_ui.why;
    }
    return L"";
}

std::wstring NeoDeviceInfo() {
    std::vector<std::wstring> parts;
    if (g_ui.micGain >= 0) parts.push_back(L"mic " + std::to_wstring(g_ui.micGain) + L" dB");
    if (g_ui.battery >= 0) parts.push_back(L"battery " + std::to_wstring(g_ui.battery) + L"%");
    if (g_ui.totalKB > 0) {
        auto gb = [](int64_t kb) {
            wchar_t b[32];
            swprintf_s(b, L"%.1f GB", (double)kb * 1024 / 1e9);
            return std::wstring(b);
        };
        parts.push_back(gb(g_ui.freeKB) + L" free of " + gb(g_ui.totalKB));
    }
    std::wstring s;
    for (const auto& p : parts) s += (s.empty() ? L"" : L" · ") + p;
    if (!s.empty()) s[0] = (wchar_t)towupper(s[0]);
    return s;
}

void NeoRestore() {
    if (Get(L"RecorderAutoCollect", L"0") == L"1" && NeoHasDevice()) NeoStart(true);
}

void NeoToggle() {
    if (!NeoHasDevice()) {
        if (g_host.showSetup) g_host.showSetup();
        return;
    }
    if (NeoCollecting()) {
        NeoStop();
    } else {
        NeoStart();
    }
}

static void Launch(std::unique_ptr<NeoLink> adopted, bool quiet) {
    if (g_worker) {
        g_worker->cancelled = true;
        g_worker->cv.notify_all();
        if (g_worker->thread.joinable()) g_worker->thread.detach();  // it lets go of the recorder on its way out
        g_worker.reset();
    }
    Set(L"RecorderAutoCollect", L"1");
    auto w = std::make_shared<Worker>();
    w->address = DeviceAddress();
    w->quiet = quiet;
    try {
        w->wantedGain = std::stoi(Get(L"RecorderMicGain", L"0"));
    } catch (...) {
        w->wantedGain = 0;
    }
    w->link = std::move(adopted);
    g_worker = w;
    g_ui.connected = w->link && w->link->Connected();
    SetPhase(NeoPhase::Connecting);
    w->thread = std::thread([w] { Run(w); });
    w->thread.detach();
}

void NeoStart(bool quiet) {
    if (!NeoHasDevice()) {
        if (g_host.showSetup) g_host.showSetup();
        return;
    }
    Launch(nullptr, quiet);
}

void NeoStop(bool toast) {
    Set(L"RecorderAutoCollect", L"0");
    g_ui.recordingSince = 0;  // a recording started from here goes on until it's stopped on the device
    g_ui.recordStartQueued = false;
    if (g_worker) {
        {
            std::lock_guard lock(g_worker->m);
            g_worker->actions.clear();
        }
        g_worker->cancelled = true;
        g_worker->cv.notify_all();
        g_worker.reset();
    }
    g_ui.connected = false;
    SetPhase(NeoPhase::Off);
    if (toast) ShowToast(L"Recorder paused", L"The Boya app can connect to it again.", nullptr, nullptr, 4000);
}

void NeoForget() {
    NeoStop(false);
    for (const wchar_t* k : {L"RecorderDeviceID", L"RecorderDeviceSerial", L"RecorderDeviceName"}) Set(k, L"");
    g_ui.micGain = g_ui.battery = -1;
    g_ui.totalKB = g_ui.freeKB = 0;
    Notify();
}

void NeoAdopt(std::unique_ptr<NeoLink> link) {
    if (!link || !link->Address()) return;
    Set(L"RecorderDeviceID", Hex(link->Address()));
    Set(L"RecorderDeviceSerial", link->serial);
    Set(L"RecorderDeviceName", link->name);
    Launch(std::move(link), true);
}

void NeoCheckNow() {
    if (!g_worker) {
        NeoStart();
        return;
    }
    {
        std::lock_guard lock(g_worker->m);
        g_worker->checkNow = true;
    }
    g_worker->cv.notify_all();
}

void NeoSetMicGain(int db) {
    Set(L"RecorderMicGain", std::to_wstring(db));
    if (g_worker) {
        {
            std::lock_guard lock(g_worker->m);
            g_worker->wantedGain = db;
            g_worker->gainFlag = true;
        }
        g_worker->cv.notify_all();
    } else if (NeoHasDevice()) {
        NeoStart(true);
    }
    Notify();
}

void NeoToggleRecording() {
    if (!NeoHasDevice()) {
        if (g_host.showSetup) g_host.showSetup();
        return;
    }
    if (g_ui.recordingSince == 0) {
        if (g_ui.recordStartQueued) return;
        g_ui.recordStartQueued = true;
        const bool connected = g_ui.connected;
        Enqueue(
            20,
            [](NeoLink& l) {
                const bool ok = l.SetAttr(neo::kAttrRecord, {2});
                if (g_worker) {
                    std::lock_guard lock(g_worker->m);
                    g_worker->recordingFromHere = ok;
                }
                Post([ok] {
                    g_ui.recordStartQueued = false;
                    if (ok) g_ui.recordingSince = NowSeconds();
                    Notify();
                });
            },
            [] {
                g_ui.recordStartQueued = false;
                ShowToast(L"The recorder didn't start recording", L"It isn't connected. Turn it on and bring it near this PC, then try again.", nullptr,
                          nullptr, 7000);
                Notify();
            });
        if (connected) {
            ShowToast(L"Recording on your Neo", L"Run the command again to stop; it lands in Meetings.", nullptr, nullptr, 4000);
        } else {
            ShowToast(L"Connecting to your Neo…", L"It starts recording as soon as it's connected (within 20 s).", nullptr, nullptr, 4000);
        }
        return;
    }
    Enqueue(
        60,
        [](NeoLink& l) {
            l.SetAttr(neo::kAttrRecord, {0});
            Sleep(1500);  // let it finish the file before asking for it
            if (g_worker) {
                std::lock_guard lock(g_worker->m);
                g_worker->recordingFromHere = false;
                g_worker->checkNow = true;
            }
            Post([] {
                g_ui.recordingSince = 0;
                Notify();
            });
        },
        [] {
            g_ui.recordingSince = 0;
            Notify();
        });
}

int AddNeoListener(std::function<void()> changed) {
    const int t = g_ui.nextToken++;
    g_ui.listeners.push_back({t, std::move(changed)});
    return t;
}

void RemoveNeoListener(int token) {
    std::erase_if(g_ui.listeners, [token](const auto& l) { return l.first == token; });
}

std::wstring NeoTakeTitle(double created) {
    const time_t t = (time_t)created;
    tm local{};
    localtime_s(&local, &t);
    wchar_t b[64];
    wcsftime(b, std::size(b), L"Boya Neo %Y-%m-%d %H.%M", &local);
    return b;
}

bool SaveNeoTake(const std::string& ogg, const std::wstring& folder, double created, bool transcribe, Meeting* out, bool* decoded,
                 std::wstring* error) {
    *decoded = false;
    OggOpus info;
    if (!ParseOggOpus(ogg, &info)) {
        if (error) *error = L"The recorder sent something that isn't a recording.";
        return false;
    }
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    Meeting m;
    m.id = NewUuid();
    m.title = NeoTakeTitle(created);
    m.created = created;
    m.duration = info.Seconds();
    m.folder = folder;
    m.hasOthers = true;
    m.imported = true;
    m.fromRecorder = true;
    // The original, byte for byte.
    if (!WriteFileAtomically(m.Path(L"recorder.ogg"), ogg)) {
        if (error) *error = L"Can't write into " + folder + L".";
        return false;
    }
    PcmBuffer pcm;
    std::wstring decodeError;
    if (DecodeOggOpusBytes(ogg, &pcm, &decodeError) && WriteAac(m.AudioPath(), pcm, &decodeError)) {
        *decoded = true;
        m.duration = pcm.Seconds();
        m.transcript = transcribe ? TranscriptState::Pending : TranscriptState::None;
    } else {
        m.transcript = TranscriptState::Failed;
        m.transcriptError = decodeError;
        if (error) *error = decodeError;
    }
    if (!MeetingStore::Write(m)) {
        if (error) *error = L"Can't write meeting.json in " + folder + L".";
        return false;
    }
    *out = m;
    return true;
}

// ---------- tests ----------

// A recording from the recorder becomes a meeting: the original kept byte for byte, decoded when Windows can, and named
// as on the Mac (BoyaNeoTests testImportsNeoRecordingAsMeeting, with a stream of silent packets for the recording).
ATHER_TEST(neo_take_becomes_a_meeting) {
    const std::wstring dir = test::TempDir() + L"\\neo-take";
    const std::string ogg = WriteOggOpus(std::vector<std::vector<uint8_t>>(150, std::vector<uint8_t>{0xF8}), 1, 3840);
    const double created = NowSeconds();
    Meeting m;
    bool decoded = false;
    std::wstring err;
    CHECK(SaveNeoTake(ogg, dir, created, true, &m, &decoded, &err));
    CHECK(m.title.rfind(L"Boya Neo ", 0) == 0);
    CHECK(m.fromRecorder);
    std::string kept;
    CHECK(ReadFileBytes(m.Path(L"recorder.ogg"), &kept) && kept == ogg);  // the original is kept
    const auto back = MeetingStore::Read(dir);
    CHECK(back && back->fromRecorder && back->id == m.id);
    if (OpusDecoderAvailable()) {
        CHECK(decoded && FileExists(m.AudioPath()));
        CHECK_NEAR(m.duration, 3.0 - 0.08, 0.05);
        CHECK(m.transcript == TranscriptState::Pending);
    } else {
        CHECK(!decoded && !FileExists(m.AudioPath()) && m.transcript == TranscriptState::Failed);
        CHECK_NEAR(m.duration, 3.0 - 0.08, 0.01);  // known from the Ogg pages anyway
    }
    CHECK(!SaveNeoTake("not a recording", dir + L"2", created, true, &m, &decoded, &err) && !err.empty());
    CHECK_EQ(NeoTakeTitle(created).size(), std::wstring(L"Boya Neo 2026-12-05 12.56").size());
}

// Not set up: the command opens setup instead of starting, and nothing is collecting.
ATHER_TEST(neo_without_a_recorder_opens_setup) {
    std::map<std::wstring, std::wstring> values;
    bool setup = false;
    NeoCollectorHost h;
    h.get = [&](const wchar_t* k, const wchar_t* d) {
        const auto it = values.find(k);
        return it == values.end() ? std::wstring(d) : it->second;
    };
    h.set = [&](const wchar_t* k, const std::wstring& v) { values[k] = v; };
    h.showSetup = [&] { setup = true; };
    SetNeoCollectorHost(h);
    CHECK(!NeoHasDevice());
    NeoToggle();
    CHECK(setup && !NeoCollecting());
    CHECK_EQ(NeoStatusText(), std::wstring(L"Not set up"));
    setup = false;
    NeoToggleRecording();
    CHECK(setup && !NeoRecordingFromHere());
    values[L"RecorderDeviceID"] = L"C0FFEE001122";
    CHECK(NeoHasDevice());
    CHECK_EQ(NeoStatusText(), std::wstring(L"Paused · the Boya app can use it"));
    NeoForget();
    CHECK(!NeoHasDevice() && values[L"RecorderDeviceID"].empty());
    SetNeoCollectorHost({});
}

}  // namespace ather
