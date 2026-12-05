#include "meeting_transcribe.h"

#include "common.h"  // windows.h, with NOMINMAX

#include <sapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <thread>

#include "meeting_audio.h"
#include "meeting_recorder.h"
#include "meeting_store.h"
#include "selftest.h"
#include "toast.h"
#include "videoio.h"

namespace ather {

namespace {
TranscribeHooks g_hooks;
std::set<std::wstring> g_running;
}  // namespace

void SetTranscribeHooks(TranscribeHooks hooks) { g_hooks = std::move(hooks); }

const std::vector<std::pair<std::wstring, std::wstring>>& MeetingLanguages() {
    static const std::vector<std::pair<std::wstring, std::wstring>> langs = {
        {L"", L"Same as the system"}, {L"en-US", L"English (US)"}, {L"en-GB", L"English (UK)"}, {L"en-AU", L"English (Australia)"},
        {L"en-IN", L"English (India)"}, {L"vi-VN", L"Tiếng Việt"}, {L"es-ES", L"Español (España)"}, {L"es-MX", L"Español (México)"},
        {L"fr-FR", L"Français"}, {L"de-DE", L"Deutsch"}, {L"it-IT", L"Italiano"}, {L"pt-BR", L"Português (Brasil)"}, {L"ja-JP", L"日本語"},
        {L"ko-KR", L"한국어"}, {L"zh-CN", L"中文（普通话）"}, {L"zh-TW", L"中文（台灣）"}, {L"yue-CN", L"粵語"}, {L"nl-NL", L"Nederlands"},
        {L"sv-SE", L"Svenska"}, {L"ru-RU", L"Русский"}, {L"hi-IN", L"हिन्दी"},
    };
    return langs;
}

bool TranscribeAudio(const std::wstring& path, const std::wstring& language, SpeechResult* out, std::wstring* error,
                     const std::function<bool()>& cancelled) {
    std::vector<int16_t> s16;  // an hour is 115 MB at 16 kHz: fine, where float at the file's own rate isn't
    const bool read = StreamPcm(path, 16000, 1, [&](const float* p, size_t n) {
        for (size_t i = 0; i < n; ++i) s16.push_back((int16_t)std::lround(std::clamp(p[i], -1.f, 1.f) * 32767));
    }, cancelled);
    if (!read) {
        if (error) *error = cancelled && cancelled() ? L"Cancelled." : L"Can't read " + FileNameOf(path) + L".";
        return false;
    }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring wav = std::wstring(tmp) + L"ather-meeting-" + std::to_wstring(GetCurrentProcessId()) + L"-" + NewUuid() + L".wav";
    if (!WriteWav16(wav, s16, 16000)) {
        if (error) *error = L"Can't prepare the audio for speech recognition.";
        return false;
    }
    std::vector<CaptionWord> words;
    std::wstring locale;
    const bool ok = TranscribeWav(wav, 0, &words, error, language, &locale, cancelled);
    DeleteFileW(wav.c_str());
    if (!ok) return false;
    out->words.clear();
    for (const auto& w : words) out->words.push_back({w.start, w.end, w.text});
    out->engine = L"Windows speech recognition on this PC";
    out->locale = locale.empty() ? language : locale;
    return true;
}

bool MeetingTranscribing(const std::wstring& id) { return g_running.count(id) > 0; }

void TranscribeMeeting(const std::wstring& id, const std::wstring& lang) {
    auto& store = MeetingStore::Shared();
    const auto found = store.Find(id);
    if (g_running.count(id) || !found) return;
    g_running.insert(id);
    store.busy.insert(id);  // a rename meanwhile keeps the folder where it is
    store.Update(id, [](Meeting& m) {
        m.transcript = TranscriptState::Running;
        m.transcriptError.reset();
    });
    const std::wstring language = !lang.empty() ? lang : g_hooks.language ? g_hooks.language() : L"";
    const Meeting m = *found;
    std::thread([m, id, language] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::vector<TimedWord> me, others;
        std::wstring engine, locale, failure;
        std::vector<Speaker> tracks = m.Tracks();
        if (tracks.empty()) tracks.push_back(Speaker::Others);  // an imported file: one voice track, the file itself
        for (Speaker s : tracks) {
            const std::wstring path = FileExists(m.TrackPath(s)) ? m.TrackPath(s) : m.cleanSound && FileExists(m.CleanPath()) ? m.CleanPath() : m.AudioPath();
            SpeechResult r;
            if (!TranscribeAudio(path, language, &r, &failure)) break;
            (s == Speaker::Me ? me : others) = std::move(r.words);
            engine = r.engine;
            locale = r.locale;
        }
        const auto lines = meeting_transcript::Merge(me, others);
        if (SUCCEEDED(co)) CoUninitialize();
        RunOnUi([id, lines, engine, locale, failure] {
            auto& st = MeetingStore::Shared();
            st.Update(id, [&](Meeting& x) {
                if (!failure.empty()) {
                    x.transcript = TranscriptState::Failed;
                    x.transcriptError = failure;
                } else {
                    x.transcript = TranscriptState::Done;
                    x.lines = lines;
                    x.transcriptEngine = engine;
                    x.language = locale;
                    // Clean-up is redone on the new words; cuts made by hand stay.
                    std::erase_if(x.cuts, [](const MeetingCut& c) { return c.reason != CutReason::Manual && c.reason != CutReason::Trim; });
                }
            });
            g_running.erase(id);
            st.busy.erase(id);
            st.Changed(id);
            if (!failure.empty())
                ShowToast(L"Couldn't transcribe the meeting", failure, nullptr, [id] {
                    if (g_hooks.open) g_hooks.open(id);
                }, 9000);
        });
    }).detach();
}

void ResumePendingTranscripts() {
    auto& store = MeetingStore::Shared();
    // A recording that never got going (the app quit while starting) leaves a hidden folder of empty tracks: tidy it away.
    if (!MeetingRecorderActive() && !store.Root().empty()) {
        WIN32_FIND_DATAW fd;
        HANDLE f = FindFirstFileW((store.Root() + L"\\.recording-*").c_str(), &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring dir = store.Root() + L"\\" + fd.cFileName, tracks = dir + L"\\tracks";
                bool empty = true;
                for (const wchar_t* t : {L"\\others.m4a", L"\\you.m4a"}) {
                    WIN32_FILE_ATTRIBUTE_DATA a{};
                    if (GetFileAttributesExW((tracks + t).c_str(), GetFileExInfoStandard, &a) && (a.nFileSizeHigh || a.nFileSizeLow >= 4096)) empty = false;
                }
                if (!empty) continue;
                for (const wchar_t* t : {L"\\others.m4a", L"\\you.m4a"}) DeleteFileW((tracks + t).c_str());
                RemoveDirectoryW(tracks.c_str());
                RemoveDirectoryW(dir.c_str());
            } while (FindNextFileW(f, &fd));
            FindClose(f);
        }
    }
    for (const auto& m : store.All())
        if (m.transcript == TranscriptState::Pending || m.transcript == TranscriptState::Running) TranscribeMeeting(m.id);
}

// ---------- tests ----------

namespace {
// Text spoken by Windows' own voice into a 16 kHz WAV; false when the PC has no voice.
bool SpeakToWav(const std::wstring& text, const std::wstring& wav) {
    Microsoft::WRL::ComPtr<ISpVoice> voice;
    Microsoft::WRL::ComPtr<ISpStream> stream;
    WAVEFORMATEX wfx{WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice));
    if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_SpStream, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&stream));
    if (SUCCEEDED(hr)) hr = stream->BindToFile(wav.c_str(), SPFM_CREATE_ALWAYS, &SPDFID_WaveFormatEx, &wfx, 0);
    if (SUCCEEDED(hr)) hr = voice->SetOutput(stream.Get(), TRUE);
    if (SUCCEEDED(hr)) hr = voice->Speak(text.c_str(), SPF_DEFAULT, nullptr);
    if (stream) stream->Close();
    return SUCCEEDED(hr);
}
}  // namespace

ATHER_TEST(meeting_transcribes_each_track_into_lines) {
    auto& store = MeetingStore::Shared();
    const std::wstring before = store.Root();
    const std::wstring captures = test::TempDir() + L"\\transcribe";
    store.SetCapturesFolder(captures);
    Meeting m;
    m.id = NewUuid();
    m.title = L"Transcribe test";
    m.created = NowSeconds();
    m.hasOthers = true;
    m.transcript = TranscriptState::Pending;
    m.folder = store.UniqueFolder(MeetingFolderName(m.created, m.title));
    SHCreateDirectoryExW(nullptr, (m.folder + L"\\tracks").c_str(), nullptr);
    const std::wstring wav = m.folder + L"\\spoken.wav";
    if (!SpeakToWav(L"Open the settings. Then click save.", wav)) {
        test::Note("no text-to-speech voice: skipped");
        store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);
        return;
    }
    PcmBuffer spoken;
    CHECK(ReadPcm(wav, &spoken) && spoken.Seconds() > 1);
    CHECK(WriteAac(m.TrackPath(Speaker::Others), spoken, nullptr));
    m.cuts.push_back({NewUuid(), 0.1, 0.2, CutReason::Filler});
    m.cuts.push_back({NewUuid(), 0.3, 0.4, CutReason::Manual});
    CHECK(store.Save(m));
    TranscribeMeeting(m.id);
    CHECK(MeetingTranscribing(m.id) && store.busy.count(m.id));
    CHECK(store.Find(m.id) && store.Find(m.id)->transcript == TranscriptState::Running);
    for (const ULONGLONG end = GetTickCount64() + 120000; MeetingTranscribing(m.id) && GetTickCount64() < end;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(20);
    }
    CHECK(!MeetingTranscribing(m.id) && !store.busy.count(m.id));
    const auto found = store.Find(m.id);
    CHECK(found.has_value());
    const auto back = found ? MeetingStore::Read(found->folder) : std::nullopt;
    CHECK(back.has_value());
    if (back && back->transcript == TranscriptState::Failed) {
        // A runner without a recognizer: a clear message, kept on the meeting.
        test::Note("no speech recognizer: " + ToUtf8(back->transcriptError.value_or(L"")));
        CHECK(!back->transcriptError.value_or(L"").empty());
    } else if (back) {
        CHECK(back->transcript == TranscriptState::Done);
        CHECK(back->transcriptEngine.value_or(L"").find(L"Windows") != std::wstring::npos);
        std::wstring all;
        for (const auto& l : back->lines) {
            CHECK(l.speaker == Speaker::Others);
            all += LowerText(l.text) + L" ";
        }
        test::Note("heard: " + ToUtf8(all));
        int hits = 0;
        for (const wchar_t* k : {L"open", L"settings", L"click", L"save"}) hits += all.find(k) != std::wstring::npos;
        CHECK(hits >= 2);
        CHECK(back->cuts.size() == 1 && back->cuts[0].reason == CutReason::Manual);  // automatic cuts are redone
        CHECK(FileExists(back->MarkdownPath()));
    }
    // A language Windows can't recognize on this PC fails clearly and never falls back to another.
    SpeechResult r;
    std::wstring err;
    if (!TranscribeAudio(wav, L"yue-CN", &r, &err)) CHECK(err.find(L"speech recognizer") != std::wstring::npos);
    CHECK(!TranscribeAudio(m.folder + L"\\missing.m4a", L"", &r, &err) && !err.empty());
    HideToast();
    store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);
}

ATHER_TEST(meeting_languages_match_the_mac) {
    const auto& l = MeetingLanguages();
    CHECK(l.size() == 21 && l[0].first.empty() && l[5].first == L"vi-VN");
}

}  // namespace ather
