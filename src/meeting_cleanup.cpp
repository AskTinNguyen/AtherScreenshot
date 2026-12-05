#include "meeting_cleanup.h"

#include "common.h"  // first: Windows without min/max macros

#include <algorithm>
#include <cmath>
#include <set>
#include <thread>

#include "meeting_audio.h"
#include "meeting_store.h"
#include "selftest.h"
#include "sound_cleanup.h"
#include "videoio.h"

#include <shlobj.h>

namespace ather {

const wchar_t kSoundCleanedMessage[] = L"Sound cleaned up: levels evened out, harsh “s” sounds and pops softened";

bool SoundCleanupOutdated(const Meeting& m) {
    return m.cleanSound && FileExists(m.CleanPath()) && m.cleanVersion < kSoundCleanupVersion;
}

bool EnhanceAudioFile(const std::wstring& src, const std::wstring& out, bool cleanup, std::wstring* error) {
    using namespace sound_cleanup;
    auto fail = [&](const std::wstring& e) {
        if (error) *error = e;
        return false;
    };
    int rate = 0, channels = 0;
    {
        AudioFileReader probe;
        if (!probe.Open(src)) return fail(L"Can't read " + FileNameOf(src) + L".");
        rate = probe.Rate();
        channels = probe.Channels();
    }
    // The chain runs at the rate the AAC encoder takes (44.1 or 48 kHz), one or two channels.
    const int r = rate == 44100 || rate == 48000 ? rate : 48000, ch = std::clamp(channels, 1, 2);

    // Pass 0 (clean-up only): the peak (clipped?) and the first half second (a start click?).
    float peak = 0;
    size_t muteEnd = 0;
    if (cleanup) {
        std::vector<float> head;
        const size_t headCount = (size_t)r / 2;
        if (!StreamPcm(src, r, ch, [&](const float* s, size_t n) {
                for (size_t i = 0; i < n * (size_t)ch; ++i) peak = std::max(peak, std::fabs(s[i]));
                for (size_t i = 0; i < n && head.size() < headCount; ++i) head.push_back(s[i * (size_t)ch]);
            }))
            return fail(L"Can't read " + FileNameOf(src) + L".");
        muteEnd = StartClickEnd(head, r);
    }
    const bool declip = cleanup && Declipper::Needed(peak, muteEnd);

    // The chain over the whole file, a piece at a time; the same input gives the same output, so pass 2 runs it again
    // rather than keeping pass 1's result.
    auto run = [&](const std::function<void(float*, size_t)>& sink) {
        EnhanceChain chain((float)r, ch, cleanup);
        Declipper clip(ch, r, peak, muteEnd);
        std::vector<float> piece;
        auto take = [&](std::vector<float>& v) {
            const size_t frames = v.size() / (size_t)ch;
            if (!frames) return;
            chain.Process(v.data(), frames);
            sink(v.data(), frames);
        };
        const bool ok = StreamPcm(src, r, ch, [&](const float* s, size_t n) {
            if (declip) {
                clip.Push(s, n, piece, false);
            } else {
                piece.assign(s, s + n * (size_t)ch);
            }
            take(piece);
        });
        if (ok && declip) {
            clip.Push(nullptr, 0, piece, true);
            take(piece);
        }
        return ok;
    };

    LoudnessMeter meter;
    if (!run([&](float* s, size_t n) { meter.Add(s, n * (size_t)ch); })) return fail(L"Can't read " + FileNameOf(src) + L".");
    const float gain = meter.Gain();
    AacStreamWriter w;
    if (!w.Begin(out, r, ch, error)) return false;
    bool wrote = true;
    const bool read = run([&](float* s, size_t n) {
        for (size_t i = 0; i < n * (size_t)ch; ++i) s[i] *= gain;
        wrote = w.Write(s, n) && wrote;
    });
    if (!w.Finish(error)) return false;
    if (!read || !wrote) {
        DeleteFileW(out.c_str());
        return fail(L"Can't write " + FileNameOf(out) + L".");
    }
    return true;
}

namespace {

std::set<std::wstring> g_running;  // UI thread

void Worker(std::function<void()> fn) {
    std::thread([fn = std::move(fn)] {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        fn();
        if (SUCCEEDED(hr)) CoUninitialize();
    }).detach();
}

ULONGLONG ModifiedTime(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

}  // namespace

bool CleaningUpSound(const std::wstring& id) { return g_running.count(id) > 0; }

void CleanUpSound(const std::wstring& id, std::function<void(const std::wstring& error)> done) {
    auto finish = [done](const std::wstring& e) {
        if (done) done(e);
    };
    auto& store = MeetingStore::Shared();
    const auto m = store.Find(id);
    if (!m) return finish(L"That meeting doesn't exist.");
    const std::wstring src = OriginalAudioPath(*m);
    if (!FileExists(src)) return finish(L"The recording has no sound yet.");
    if (g_running.count(id)) return finish(L"The sound is already being cleaned up.");
    g_running.insert(id);
    store.busy.insert(id);  // a rename meanwhile keeps the folder where it is
    MeetingStore::UseFolder(id, true);
    store.Changed(id);
    const std::wstring folder = m->folder, dst = m->CleanPath();
    Worker([id, src, dst, folder, done] {
        const std::wstring tmp = folder + L"\\.cleaning-" + NewUuid() + L".m4a";
        std::wstring err;
        bool ok = EnhanceAudioFile(src, tmp, true, &err);
        if (ok && !MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            ok = false;
            err = L"Can't replace clean.m4a (is it open somewhere?).";
        }
        DeleteFileW(tmp.c_str());
        MeetingStore::UseFolder(id, false);
        RunOnUi([id, ok, err, done] {
            g_running.erase(id);
            auto& s = MeetingStore::Shared();
            s.busy.erase(id);
            if (ok) {
                s.Update(id, [](Meeting& x) {
                    x.cleanSound = true;
                    x.cleanVersion = kSoundCleanupVersion;
                });
            } else {
                s.Changed(id);
            }
            if (done) done(ok ? L"" : err);
        });
    });
}

void UseOriginalSound(const std::wstring& id) {
    MeetingStore::Shared().Update(id, [](Meeting& m) { m.cleanSound = false; });
}

void UseCleanSound(const std::wstring& id, std::function<void(const std::wstring& error)> done) {
    auto& store = MeetingStore::Shared();
    const auto m = store.Find(id);
    if (m && m->cleanVersion == kSoundCleanupVersion && FileExists(m->CleanPath()) &&
        ModifiedTime(m->CleanPath()) >= ModifiedTime(OriginalAudioPath(*m))) {
        store.Update(id, [](Meeting& x) { x.cleanSound = true; });
        if (done) done(L"");
        return;
    }
    CleanUpSound(id, std::move(done));
}

// ---------- tests ----------

namespace {
void PumpWhile(const std::function<bool()>& waiting, int ms) {
    const ULONGLONG end = GetTickCount64() + (ULONGLONG)ms;
    MSG msg;
    while (waiting() && GetTickCount64() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    }
}

PcmBuffer Tones(const std::vector<std::pair<double, float>>& parts, int channels, int rate = 48000) {
    PcmBuffer b;
    b.rate = rate;
    b.channels = channels;
    size_t at = 0;
    for (const auto& [seconds, amp] : parts) {
        const size_t n = (size_t)(seconds * rate);
        for (size_t i = 0; i < n; ++i, ++at) {
            const float v = amp * (float)std::sin(2 * 3.141592653589793 * 220 * (double)at / rate);
            for (int c = 0; c < channels; ++c) b.samples.push_back(v);
        }
    }
    return b;
}
}  // namespace

// Same length and channels, and peaks below full scale (testChainKeepsLengthAndBringsLevelsUpWithHeadroom), for both
// variants; a clipped recording with a start click goes through the declip stage too.
ATHER_TEST(sound_cleanup_file_keeps_length_with_headroom) {
    const std::wstring dir = test::TempDir();
    for (int channels : {1, 2}) {
        const std::wstring src = dir + L"\\src" + std::to_wstring(channels) + L".m4a";
        CHECK(WriteAac(src, Tones({{1.0, 0.05f}, {0.5, 0.f}, {1.0, 0.08f}}, channels), nullptr));
        for (bool cleanup : {true, false}) {
            const std::wstring out = dir + L"\\clean" + std::to_wstring(channels) + (cleanup ? L"c" : L"e") + L".m4a";
            std::wstring err;
            CHECK(EnhanceAudioFile(src, out, cleanup, &err));
            if (!err.empty()) test::Note("enhance: failed");
            PcmBuffer b;
            CHECK(ReadPcm(out, &b));
            CHECK_NEAR(b.Seconds(), 2.5, 0.1);
            CHECK_EQ(b.channels, channels);
            float peak = 0;
            for (float v : b.samples) peak = std::max(peak, std::fabs(v));
            CHECK(peak > 0.1f && 20 * std::log10(peak) <= -0.5f);  // brought up, below full scale
        }
    }
    PcmBuffer clipped = Tones({{0.05, 0.9f}, {0.25, 0.f}, {1.5, 1.4f}}, 1);
    for (auto& v : clipped.samples) v = std::clamp(v, -1.f, 1.f);
    const std::wstring src = dir + L"\\clipped.m4a", out = dir + L"\\clipped-clean.m4a";
    CHECK(WriteAac(src, clipped, nullptr));
    CHECK(EnhanceAudioFile(src, out, true, nullptr));
    PcmBuffer b;
    CHECK(ReadPcm(out, &b));
    CHECK_NEAR(b.Seconds(), 1.8, 0.1);
    CHECK(!EnhanceAudioFile(dir + L"\\missing.m4a", out, true, nullptr));
}

// Cleaned-up sound is played, can be switched back instantly, and is redone when the chain improved
// (testCleanUpIsPlayedAndCanBeUndone).
ATHER_TEST(sound_cleanup_is_played_and_can_be_undone) {
    auto& store = MeetingStore::Shared();
    const std::wstring before = store.Root();
    const std::wstring captures = test::TempDir() + L"\\cleanup";
    store.SetCapturesFolder(captures);
    Meeting m;
    m.id = NewUuid();
    m.title = L"Clean-up test";
    m.created = NowSeconds();
    m.imported = true;
    m.folder = store.UniqueFolder(MeetingFolderName(m.created, m.title));
    SHCreateDirectoryExW(nullptr, m.folder.c_str(), nullptr);
    CHECK(WriteAac(m.AudioPath(), Tones({{1.5, 0.1f}}, 1), nullptr));
    CHECK(store.Save(m));
    std::string original;
    CHECK(ReadFileBytes(m.AudioPath(), &original));

    bool done = false;
    std::wstring error = L"not run";
    CleanUpSound(m.id, [&](const std::wstring& e) {
        done = true;
        error = e;
    });
    CHECK(CleaningUpSound(m.id) && store.busy.count(m.id));
    PumpWhile([&] { return !done; }, 30000);
    CHECK(done && error.empty());
    CHECK(!CleaningUpSound(m.id) && !store.busy.count(m.id));
    auto now = store.Find(m.id);
    CHECK(now && now->cleanSound && now->cleanVersion == kSoundCleanupVersion);
    if (now) {
        CHECK_EQ(PlayablePath(*now), now->CleanPath());
        std::string after;
        CHECK(ReadFileBytes(m.AudioPath(), &after) && after == original);  // the original is untouched
        const auto read = MeetingStore::Read(m.folder);
        CHECK(read && read->cleanSound);  // saved in meeting.json
    }

    UseOriginalSound(m.id);
    now = store.Find(m.id);
    CHECK(now && PlayablePath(*now) == now->AudioPath() && FileExists(now->CleanPath()));  // kept, so switching back is instant

    const ULONGLONG stamp = ModifiedTime(m.CleanPath());
    done = false;
    UseCleanSound(m.id, [&](const std::wstring& e) {
        done = true;
        error = e;
    });
    CHECK(done && error.empty());  // at once: not redone
    CHECK_EQ(ModifiedTime(m.CleanPath()), stamp);
    now = store.Find(m.id);
    CHECK(now && now->cleanSound);

    store.Update(m.id, [](Meeting& x) { x.cleanVersion = 1; });  // cleaned up by an earlier version
    now = store.Find(m.id);
    CHECK(now && SoundCleanupOutdated(*now));
    done = false;
    UseCleanSound(m.id, [&](const std::wstring& e) {
        done = true;
        error = e;
    });
    PumpWhile([&] { return !done; }, 30000);
    CHECK(done && error.empty());
    now = store.Find(m.id);
    CHECK(now && now->cleanVersion == kSoundCleanupVersion && !SoundCleanupOutdated(*now));
    CHECK(ModifiedTime(m.CleanPath()) != stamp);  // redone

    bool missing = false;
    CleanUpSound(L"no-such-meeting", [&](const std::wstring& e) { missing = !e.empty(); });
    CHECK(missing);
    store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);
}

}  // namespace ather
