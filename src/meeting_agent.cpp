#include "common.h"  // first: sets NOMINMAX before <windows.h>

#include "meeting_agent.h"

#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <thread>

#include "audio_convert.h"
#include "audio_library.h"
#include "meeting.h"
#include "meeting_audio.h"
#include "meeting_cleanup.h"
#include "meeting_recorder.h"
#include "meeting_store.h"
#include "meeting_transcribe.h"
#include "meetings_window.h"
#include "neo_collector.h"
#include "selftest.h"
#include "settings.h"

namespace ather {

const char kMeetingAgentInstructions[] =
    " For calls: start_meeting_recording / stop_meeting_recording record a meeting's sound, list_meetings browses and "
    "filters the audio gallery (tags, stars, source), organize_meeting renames, stars and tags recordings, get_meeting "
    "reads its transcript (who said what, with times), edit_meeting cleans it up and cuts it, export_meeting writes the "
    "edited audio and transcript; import_audio brings in any audio file; save_meeting_audio saves it as m4a, wav or flac; "
    "clean_up_sound removes rumble, clicks and harshness and evens out levels. A Boya Notra Neo voice recorder set up on "
    "this PC: recorder_status (mic level, battery, storage), record_on_recorder starts and stops a recording on it, and "
    "collect_from_recorder brings its new recordings in as meetings.";

namespace {

using mcp::ErrorResult;
using mcp::JsonResult;
using mcp::Reply;
using mcp::Tool;

Settings* g_settings = nullptr;

std::wstring Setting(const wchar_t* key, const wchar_t* def) { return g_settings ? g_settings->Raw(L"Meetings", key, def) : def; }

double Round(double v, double to) { return std::round(v * to) / to; }

Json Strings(const std::vector<std::wstring>& v) {
    Json a = Json::Array();
    for (const auto& s : v) a.Push(s);
    return a;
}

std::vector<std::wstring> StringList(const Json& j) {
    std::vector<std::wstring> v;
    for (const auto& x : j.Items())
        if (x.IsString()) v.push_back(x.WStr());
    return v;
}

std::optional<bool> OptBool(const Json& j) {
    if (j.type() == Json::Type::Bool) return j.Bool();
    return std::nullopt;
}

const char* StateKey(TranscriptState s) {
    switch (s) {
        case TranscriptState::None: return "none";
        case TranscriptState::Pending: return "pending";
        case TranscriptState::Running: return "running";
        case TranscriptState::Done: return "done";
        case TranscriptState::Failed: return "failed";
    }
    return "none";
}

const char* SourceKey(AudioSource s) {
    switch (s) {
        case AudioSource::Meeting: return "meeting";
        case AudioSource::Recorder: return "recorder";
        case AudioSource::Imported: return "imported";
    }
    return "meeting";
}

const char* PeriodKey(AudioPeriod p) {
    switch (p) {
        case AudioPeriod::Any: return "any";
        case AudioPeriod::Today: return "today";
        case AudioPeriod::Week: return "week";
        case AudioPeriod::Month: return "month";
        case AudioPeriod::Year: return "year";
    }
    return "any";
}

bool SoundIsClean(const Meeting& m) { return PlayablePath(m) == m.CleanPath(); }

// Runs `done` on the UI thread once `ready` (checked there every half second) or after `seconds`.
struct Waiter {
    double until = 0;
    std::function<bool()> ready;
    std::function<void()> done;
};

void Tick(std::shared_ptr<Waiter> w) {
    if (w->ready() || NowSeconds() >= w->until) return w->done();
    std::thread([w] {
        Sleep(500);
        RunOnUi([w] { Tick(w); });
    }).detach();
}

void WaitFor(double seconds, std::function<bool()> ready, std::function<void()> done) {
    Tick(std::make_shared<Waiter>(Waiter{NowSeconds() + seconds, std::move(ready), std::move(done)}));
}

// Work off the UI thread (COM initialized), then `then` back on it.
void Background(std::function<void()> work, std::function<void()> then) {
    std::thread([work = std::move(work), then = std::move(then)]() mutable {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        work();
        if (SUCCEEDED(co)) CoUninitialize();
        RunOnUi(std::move(then));
    }).detach();
}

// ---- resolving ----

std::optional<Meeting> Find(const Json& a, std::string* error) {
    const auto& all = MeetingStore::Shared().All();
    const std::wstring key = TrimText(a["id"].WStr(L"latest"));
    if (key.empty() || key == L"latest") {
        if (all.empty()) return *error = "There are no meetings yet.", std::nullopt;
        return all.front();
    }
    const std::wstring lower = LowerText(key);
    for (const auto& m : all)
        if (LowerText(m.id) == lower) return m;
    for (const auto& m : all)
        if (LowerText(m.title).find(lower) != std::wstring::npos) return m;
    *error = "No meeting matches \"" + ToUtf8(key) + "\". Use list_meetings.";
    return std::nullopt;
}

Json Brief(const Meeting& m) {
    Json j = Json::Object();
    j.Set("id", m.id);
    j.Set("title", m.title);
    j.Set("created", IsoDate(m.created));
    j.Set("duration", Round(m.duration, 10));
    j.Set("edited_duration", Round(meeting_edit::EditedDuration(m), 10));
    j.Set("sources", m.SourcesLabel());
    j.Set("transcript", StateKey(m.transcript));
    j.Set("lines", (int)m.lines.size());
    j.Set("markers", (int)m.markers.size());
    j.Set("has_summary", HasSummary(m));
    j.Set("folder", m.folder);
    j.Set("audio", PlayablePath(m));
    j.Set("sound_cleaned", SoundIsClean(m));
    j.Set("transcript_json", m.AgentPath());
    j.Set("transcript_md", m.MarkdownPath());
    if (m.imported) j.Set("imported", true);
    if (m.transcriptError) j.Set("transcript_error", *m.transcriptError);
    j.Set("tags", Strings(m.tags));
    j.Set("stars", m.rating);
    j.Set("source", SourceKey(SourceOf(m)));
    return j;
}

Json Without(const Json& obj, const char* key) {
    Json o = Json::Object();
    for (const auto& [k, v] : obj.Members())
        if (k != key) o.Set(k, v);
    return o;
}

// Only C:\… paths: anything else could reach a network server, which would get this user's Windows sign-in.
bool IsDrivePath(const std::wstring& p) {
    return p.size() >= 3 && (p[0] | 0x20) >= L'a' && (p[0] | 0x20) <= L'z' && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/');
}

// ---- recording ----

void StartTool(const Json& a, Reply reply) {
    if (MeetingRecorderActive()) return reply(ErrorResult("A meeting is already being recorded. Call stop_meeting_recording first."));
    MeetingRecordOptions o = g_settings ? MeetingRecordOptions::FromSettings(*g_settings) : MeetingRecordOptions{};
    if (auto v = OptBool(a["system_audio"])) o.others = *v;
    if (auto v = OptBool(a["microphone"])) o.you = *v;
    if (a["app_bundle_id"].IsString()) o.app = a["app_bundle_id"].WStr();
    if (auto v = OptBool(a["transcribe"])) o.transcribe = *v;
    o.title = a["title"].WStr();
    if (!o.others && !o.you) return reply(ErrorResult("Turn on system_audio or microphone."));
    std::wstring err;
    if (!StartMeetingRecording(o, &err) || !RecordingMeeting())
        return reply(ErrorResult("Couldn't start the meeting recording" + (err.empty() ? std::string(".") : ": " + ToUtf8(err))));
    const Meeting* m = RecordingMeeting();
    Json d = Json::Object();
    d.Set("recording", true);
    d.Set("id", m->id);
    d.Set("title", m->title);
    d.Set("system_audio", o.others);
    d.Set("microphone", o.you);
    d.Set("app", o.app.empty() ? std::wstring(L"all apps") : o.app);
    reply(JsonResult(d));
}

Json MarkersList(const Meeting& m) {
    Json a = Json::Array();
    for (const auto& k : m.markers) {
        Json x = Json::Object();
        x.Set("time", Round(k.time, 10));
        x.Set("label", k.label);
        a.Push(std::move(x));
    }
    return a;
}

void StopTool(const Json& a, Reply reply) {
    if (!MeetingRecorderActive()) return reply(ErrorResult("No meeting is being recorded."));
    if (!MeetingRecording()) return reply(ErrorResult("The meeting recording is still starting or saving; call stop_meeting_recording again in a moment."));
    const bool discard = a["discard"].Bool(false);
    WhenMeetingFinishes([reply, discard](const Meeting* finished) {
        if (discard) {
            Json d = Json::Object();
            d.Set("discarded", true);
            return reply(JsonResult(d));
        }
        if (!finished) return reply(ErrorResult("The meeting recording couldn't be saved."));
        const Meeting m = MeetingStore::Shared().Find(finished->id).value_or(*finished);
        Json d = Brief(m);
        d.Set("markers_list", MarkersList(m));
        reply(JsonResult(d));
    });
    StopMeetingRecording(discard);
}

void MarkTool(const Json& a, Reply reply) {
    if (!MeetingRecorderActive()) return reply(ErrorResult("No meeting is being recorded."));
    const std::wstring label = TrimText(a["label"].WStr());
    if (label.empty()) return reply(ErrorResult("A marker needs a label."));
    const double at = a["seconds"].IsNumber() ? std::max(0.0, a["seconds"].Num()) : -1;
    if (!MarkMeetingMoment(label, at)) return reply(ErrorResult("The recording hasn't started yet."));
    const Meeting* m = RecordingMeeting();
    Json d = Json::Object();
    d.Set("time", Round(m->markers.back().time, 10));
    d.Set("label", m->markers.back().label);
    d.Set("markers", (int)m->markers.size());
    reply(JsonResult(d));
}

// ---- the gallery ----

Json ListJson(const Json& a) {
    const auto& store = MeetingStore::Shared();
    const size_t limit = (size_t)std::clamp<int64_t>(a["limit"].Int(20), 1, 200);
    AudioFilter f;
    f.text = a["query"].WStr();
    f.tags = StringList(a["tags"]);
    f.minRating = (int)std::clamp<int64_t>(a["min_stars"].Int(0), 0, 5);
    const std::string source = a["source"].Str();
    for (AudioSource s : {AudioSource::Meeting, AudioSource::Recorder, AudioSource::Imported})
        if (source == SourceKey(s)) f.sources = {s};
    const std::string since = a["since"].Str();
    for (AudioPeriod p : {AudioPeriod::Today, AudioPeriod::Week, AudioPeriod::Month, AudioPeriod::Year})
        if (since == PeriodKey(p)) f.period = p;
    const auto all = audio_library::Apply(store.All(), f, AudioSortFromKey(a["sort"].WStr(L"newest")), NowSeconds());
    Json items = Json::Array();
    for (size_t i = 0; i < all.size() && i < limit; ++i) items.Push(Brief(all[i]));
    Json d = Json::Object();
    d.Set("meetings", std::move(items));
    d.Set("total", (int)all.size());
    if (MeetingRecorderActive() && RecordingMeeting()) {
        Json r = Json::Object();
        r.Set("id", RecordingMeeting()->id);
        r.Set("seconds", (int)MeetingElapsed());
        r.Set("paused", MeetingPaused());
        d.Set("recording_now", std::move(r));
    }
    return d;
}

void ListTool(const Json& a, Reply reply) { reply(JsonResult(ListJson(a))); }

// Changes land only on recordings named exactly (an id, or a title only one recording has): never "the latest" or the
// first partial match, since a rename also moves the folder.
bool Exact(const std::wstring& key, std::wstring* id, std::string* error) {
    const std::wstring k = TrimText(key), lower = LowerText(k);
    std::vector<std::wstring> same;
    for (const auto& m : MeetingStore::Shared().All()) {
        if (LowerText(m.id) == lower) return *id = m.id, true;
        if (LowerText(m.title) == lower) same.push_back(m.id);
    }
    if (same.size() == 1) return *id = same[0], true;
    *error = same.empty() ? "No recording has the id or title \"" + ToUtf8(k) + "\". Use the ids from list_meetings."
                          : std::to_string(same.size()) + " recordings are titled \"" + ToUtf8(k) + "\": use their ids from list_meetings.";
    return false;
}

Json OrganizeJson(const Json& a, std::string* error) {
    auto& store = MeetingStore::Shared();
    const Json& rt = a["rename_tag"];
    if (rt.IsObject() && rt["from"].IsString() && rt["to"].IsString()) store.RenameTag(rt["from"].WStr(), rt["to"].WStr());
    if (a["delete_tag"].IsString()) store.DeleteTag(a["delete_tag"].WStr());
    std::vector<std::wstring> keys = StringList(a["ids"]);
    if (keys.empty() && a["id"].IsString()) keys = {a["id"].WStr()};
    const bool changes = a.Has("title") || a.Has("stars") || a.Has("add_tags") || a.Has("remove_tags");
    if (changes && keys.empty()) return *error = "Say which recordings: id or ids (from list_meetings).", Json();
    std::vector<std::wstring> ids;
    for (const auto& k : keys) {
        std::wstring id;
        if (!Exact(k, &id, error)) return Json();  // nothing changed when one name was wrong
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (a["title"].IsString() && !ids.empty()) {
        if (ids.size() == 1) store.Rename(ids[0], a["title"].WStr());
        else store.BatchRename(ids, a["title"].WStr());
    }
    if (a["stars"].IsNumber()) store.SetRating((int)std::clamp<int64_t>(a["stars"].Int(), 0, 5), ids);
    if (const auto add = StringList(a["add_tags"]); !add.empty()) store.AddTags(add, ids);
    for (const auto& t : StringList(a["remove_tags"])) store.RemoveTag(t, ids);
    Json list = Json::Array();
    for (const auto& id : ids)
        if (auto m = store.Find(id)) list.Push(Brief(*m));
    Json tags = Json::Array();
    for (const auto& [tag, count] : store.AllTags()) {
        Json t = Json::Object();
        t.Set("tag", tag);
        t.Set("count", count);
        tags.Push(std::move(t));
    }
    Json d = Json::Object();
    d.Set("meetings", std::move(list));
    d.Set("tags", std::move(tags));
    return d;
}

void OrganizeTool(const Json& a, Reply reply) {
    std::string err;
    Json d = OrganizeJson(a, &err);
    reply(err.empty() ? JsonResult(d) : ErrorResult(err));
}

void GetTool(const Json& a, Reply reply) {
    std::string err;
    const auto found = Find(a, &err);
    if (!found) return reply(ErrorResult(err));
    const std::wstring id = found->id;
    auto unfinished = [id] {
        auto m = MeetingStore::Shared().Find(id);
        return m && (m->transcript == TranscriptState::Pending || m->transcript == TranscriptState::Running || MeetingStore::Shared().busy.count(id) ||
                     MeetingTranscribing(id));
    };
    const bool words = a["words"].Bool(false);
    WaitFor(std::clamp(a["wait_seconds"].Num(120), 0.0, 600.0), [unfinished] { return !unfinished(); }, [id, words, found, reply, unfinished] {
        const Meeting m = MeetingStore::Shared().Find(id).value_or(*found);
        Json j = AgentJson(m);
        if (!words && j["lines"].IsArray()) {
            Json lines = Json::Array();
            for (const auto& l : j["lines"].Items()) lines.Push(Without(l, "words"));
            j.Put("lines", std::move(lines));
        }
        j.Put("id", m.id);
        j.Put("folder", m.folder);
        Json files = Json::Object();
        files.Set("audio", PlayablePath(m));
        files.Set("original_audio", OriginalAudioPath(m));
        files.Set("transcript_md", m.MarkdownPath());
        files.Set("transcript_json", m.AgentPath());
        files.Set("edited_audio", FileExists(m.EditedAudioPath()) ? Json(m.EditedAudioPath()) : Json());
        j.Put("files", std::move(files));
        if (unfinished()) j.Put("note", "The transcript isn't finished yet; call get_meeting again.");
        if (m.transcriptError) j.Put("transcript_error", *m.transcriptError);
        reply(JsonResult(j));
    });
}

std::vector<meeting_edit::Span> Spans(const Json& v) {
    std::vector<meeting_edit::Span> out;
    for (const auto& x : v.Items())
        if (x.IsObject() && x["start"].IsNumber() && x["end"].IsNumber() && x["end"].Num() > x["start"].Num())
            out.push_back({x["start"].Num(), x["end"].Num()});
    return out;
}

void ApplyEdit(const Json& a, const std::wstring& id, const std::vector<float>& levels, Reply reply) {
    auto& store = MeetingStore::Shared();
    auto found = store.Find(id);  // the latest copy: the transcript or a rename may have landed meanwhile
    if (!found) return reply(ErrorResult("That meeting is gone."));
    Meeting m = *found;
    const bool pauses = a["shorten_pauses"].Bool(false);
    if (m.transcript != TranscriptState::Done && !pauses && !a.Has("cut") && !a.Has("restore") && !a.Has("restore_all"))
        return reply(ErrorResult(std::string("This meeting has no transcript yet (") + StateKey(m.transcript) + "); fillers and repeats need one."));
    const double before = meeting_edit::EditedDuration(m);
    if (a["restore_all"].Bool(false)) m.cuts.clear();
    for (const auto& s : Spans(a["restore"])) meeting_edit::Restore(m, s.start, s.end);
    for (const auto& s : Spans(a["cut"])) meeting_edit::Cut(m, s.start, s.end);
    const auto lineIds = StringList(a["cut_lines"]);
    for (const auto& l : std::vector<MeetingLine>(m.lines))
        for (const auto& want : lineIds)
            if (LowerText(want) == LowerText(l.id)) meeting_edit::Cut(m, l.start, l.end);
    const auto r = meeting_edit::CleanUp(m, a["remove_fillers"].Bool(false), a["remove_repeats"].Bool(false), pauses, levels,
                                         std::clamp(a["min_pause"].Num(1.0), 0.3, 10.0));
    store.Save(m);
    Json cuts = Json::Array();
    for (const auto& s : meeting_edit::Merged(m.cuts)) {
        Json c = Json::Object();
        c.Set("start", Round(s.start, 100));
        c.Set("end", Round(s.end, 100));
        cuts.Push(std::move(c));
    }
    const double after = meeting_edit::EditedDuration(m);
    Json d = Json::Object();
    d.Set("id", m.id);
    d.Set("duration", Round(m.duration, 100));
    d.Set("edited_duration", Round(after, 100));
    d.Set("shorter_by", Round(before - after, 100));
    d.Set("fillers_cut", r.fillers);
    d.Set("repeats_cut", r.repeats);
    d.Set("pauses_shortened", r.pauses);
    d.Set("cuts", std::move(cuts));
    reply(JsonResult(d));
}

void EditTool(const Json& a, Reply reply) {
    std::string err;
    const auto m = Find(a, &err);
    if (!m) return reply(ErrorResult(err));
    if (!a["shorten_pauses"].Bool(false)) return ApplyEdit(a, m->id, {}, reply);
    auto levels = std::make_shared<std::vector<float>>();
    Background([path = PlayablePath(*m), levels] { FileRms(path, 0.02, levels.get()); }, [a, id = m->id, levels, reply] { ApplyEdit(a, id, *levels, reply); });
}

bool ExportKind(const std::string& name, MeetingExportKind* k) {
    if (name == "markdown") *k = MeetingExportKind::Markdown;
    else if (name == "text") *k = MeetingExportKind::Text;
    else if (name == "srt") *k = MeetingExportKind::Srt;
    else if (name == "json") *k = MeetingExportKind::Json;
    else return false;
    return true;
}

void ExportTool(const Json& a, Reply reply) {
    std::string err;
    const auto found = Find(a, &err);
    if (!found) return reply(ErrorResult(err));
    std::vector<std::string> formats;
    for (const auto& f : a["formats"].Items())
        if (f.IsString()) formats.push_back(f.Str());
    if (formats.empty()) formats = {"markdown"};
    for (const auto& f : formats) {
        MeetingExportKind k;
        if (!ExportKind(f, &k)) return reply(ErrorResult("Unknown format " + f + "."));
    }
    const bool edited = a["edited"].Bool(true);
    auto writeText = [formats, edited, reply](const Meeting& m, Json files) {
        for (const auto& f : formats) {
            MeetingExportKind k = MeetingExportKind::Markdown;
            ExportKind(f, &k);
            const std::wstring path = m.Path(((edited ? std::wstring(L"edited.") : std::wstring(L"transcript-full.")) + ExportExtension(k)).c_str());
            if (!MeetingStore::Export(m, k, edited, path)) return reply(ErrorResult("Couldn't write " + ToUtf8(path) + "."));
            files.Set(f, path);
        }
        Json d = Json::Object();
        d.Set("id", m.id);
        d.Set("files", std::move(files));
        d.Set("edited_duration", Round(meeting_edit::EditedDuration(m), 100));
        reply(JsonResult(d));
    };
    if (!a["audio"].Bool(true)) return writeText(*found, Json::Object());
    const Meeting m = *found;
    const bool enhance = a["enhance"].Bool(Setting(L"MeetingEnhance", L"1") != L"0") && !SoundIsClean(m);
    std::vector<std::pair<double, double>> spans;
    for (const auto& k : meeting_edit::Kept(m.duration, meeting_edit::Merged(m.cuts))) spans.push_back({k.start, k.end});
    MeetingStore::UseFolder(m.id, true);
    auto result = std::make_shared<std::wstring>();
    auto ok = std::make_shared<bool>(false);
    Background(
        [m, spans, enhance, result, ok] {
            const std::wstring src = PlayablePath(m), out = m.EditedAudioPath();
            if (enhance) {
                const std::wstring joined = m.folder + L"\\.exporting-" + NewUuid() + L".m4a";
                *ok = ExportSpans(src, spans, joined, result.get()) && EnhanceAudioFile(joined, out, false, result.get());
                DeleteFileW(joined.c_str());
            } else {
                *ok = ExportSpans(src, spans, out, result.get());
            }
        },
        [m, result, ok, reply, writeText] {
            MeetingStore::UseFolder(m.id, false);
            if (!*ok) return reply(ErrorResult("The audio export failed: " + ToUtf8(*result)));
            Json files = Json::Object();
            files.Set("audio", m.EditedAudioPath());
            writeText(MeetingStore::Shared().Find(m.id).value_or(m), std::move(files));
        });
}

void TranscribeTool(const Json& a, Reply reply) {
    std::string err;
    const auto m = Find(a, &err);
    if (!m) return reply(ErrorResult(err));
    TranscribeMeeting(m->id, TrimText(a["language"].WStr()));  // for this meeting only; the app's setting stays
    Json d = Json::Object();
    d.Set("id", m->id);
    d.Set("transcript", "running");
    reply(JsonResult(d));
}

void ImportTool(const Json& a, Reply reply) {
    const std::wstring path = a["path"].WStr();
    if (path.empty()) return reply(ErrorResult("Give a path."));
    if (!IsDrivePath(path)) return reply(ErrorResult("Give a full path on this PC, like C:\\Users\\me\\call.m4a."));
    if (!FileExists(path)) return reply(ErrorResult("File not found: " + ToUtf8(path)));
    ImportAudioQuietly(path, TrimText(a["title"].WStr()), Setting(L"MeetingTranscribe", L"1") != L"0",
                       [reply](const std::wstring& id, const std::wstring& error) {
                           auto m = id.empty() ? std::nullopt : MeetingStore::Shared().Find(id);
                           if (!m) return reply(ErrorResult("The import failed: " + ToUtf8(error)));
                           reply(JsonResult(Brief(*m)));
                       });
}

void SaveAudioTool(const Json& a, Reply reply) {
    std::string err;
    const auto found = Find(a, &err);
    if (!found) return reply(ErrorResult(err));
    const auto f = AudioFormatFromKey(a["format"].WStr());
    if (!f) return reply(ErrorResult("format: one of m4a, wav, flac, original."));
    const auto allowed = AudioFormatsFor(*found);
    if (std::find(allowed.begin(), allowed.end(), *f) == allowed.end())
        return reply(ErrorResult(*f == AudioFormat::Flac ? "Windows can't write FLAC on this PC. Use wav for lossless sound."
                                                          : "This meeting has no original recorder file."));
    const Meeting m = *found;
    auto out = std::make_shared<std::wstring>(), error = std::make_shared<std::wstring>();
    auto ok = std::make_shared<bool>(false);
    MeetingStore::UseFolder(m.id, true);
    Background([m, f, out, error, ok] { *ok = audio_convert::Save(m, *f, out.get(), error.get()); },
               [m, f, out, error, ok, reply] {
                   MeetingStore::UseFolder(m.id, false);
                   if (!*ok) return reply(ErrorResult("Couldn't save the audio: " + ToUtf8(*error)));
                   Json d = Json::Object();
                   d.Set("id", m.id);
                   d.Set("path", *out);
                   d.Set("format", std::wstring(AudioFormatKey(*f)));
                   reply(JsonResult(d));
               });
}

void CleanSoundTool(const Json& a, Reply reply) {
    std::string err;
    const auto m = Find(a, &err);
    if (!m) return reply(ErrorResult(err));
    if (!a["on"].Bool(true)) {
        UseOriginalSound(m->id);
        Json d = Json::Object();
        d.Set("id", m->id);
        d.Set("sound", "original");
        d.Set("audio", OriginalAudioPath(*m));
        return reply(JsonResult(d));
    }
    UseCleanSound(m->id, [id = m->id, reply](const std::wstring& error) {
        if (!error.empty()) return reply(ErrorResult("The clean-up failed: " + ToUtf8(error)));
        const auto now = MeetingStore::Shared().Find(id);
        if (!now) return reply(ErrorResult("That meeting is gone."));
        Json d = Json::Object();
        d.Set("id", id);
        d.Set("sound", "cleaned");
        d.Set("voice_isolation", false);  // Windows has no on-device voice isolation; the sound chain alone
        d.Set("audio", now->CleanPath());
        d.Set("original_audio", OriginalAudioPath(*now));
        reply(JsonResult(d));
    });
}

// ---- the voice recorder ----

Json RecorderStatus() {
    Json j = Json::Object();
    j.Set("set_up", NeoHasDevice());
    j.Set("collecting", NeoCollecting());
    j.Set("status", NeoStatusText());
    if (!NeoDeviceSerial().empty()) j.Set("serial", NeoDeviceSerial());
    if (NeoLastTakeTime() > 0) j.Set("last_recording", IsoDate(NeoLastTakeTime()));
    if (!NeoLastTakeId().empty()) j.Set("last_meeting_id", NeoLastTakeId());
    const NeoReadings r = NeoCurrentReadings();
    if (r.micGain >= 0) j.Set("mic_gain_db", r.micGain);
    if (r.battery >= 0) j.Set("battery_percent", r.battery);
    if (r.totalKB > 0) {
        j.Set("storage_free_mb", r.freeKB / 1024);
        j.Set("storage_total_mb", r.totalKB / 1024);
    }
    j.Set("recording", NeoRecordingFromHere());
    if (!NeoHasDevice())
        j.Set("how_to_set_up", "The person at the PC sets it up once: Settings › Voice recorder › Set up (or the command palette's "
                               "\"Collect recordings from Boya Notra Neo\").");
    return j;
}

void RecorderStatusTool(const Json&, Reply reply) { reply(JsonResult(RecorderStatus())); }

// The meeting the newest recording became, once it arrived after `since`.
void ReplyWithTake(double since, double wait, const char* note, Reply reply) {
    WaitFor(wait, [since] { return NeoLastTakeTime() >= since && !NeoLastTakeId().empty(); }, [since, note, reply] {
        auto m = NeoLastTakeTime() >= since ? MeetingStore::Shared().Find(NeoLastTakeId()) : std::nullopt;
        if (!m) {
            Json j = RecorderStatus();
            j.Put("recording", NeoRecordingFromHere());
            j.Set("collected", false);
            j.Set("note", note);
            return reply(JsonResult(j));
        }
        Json j = Brief(*m);
        j.Set("collected", true);
        reply(JsonResult(j));
    });
}

void RecordOnRecorderTool(const Json& a, Reply reply) {
    if (!NeoHasDevice()) return reply(JsonResult(RecorderStatus()));
    const std::string action = a["action"].Str();
    if (action == "start") {
        if (NeoRecordingFromHere()) {
            Json d = Json::Object();
            d.Set("recording", true);
            d.Set("note", "Already recording on the recorder.");
            return reply(JsonResult(d));
        }
        NeoToggleRecording();
        return WaitFor(20, [] { return NeoRecordingFromHere(); }, [reply] {  // up to 20 s to connect and start
            if (!NeoRecordingFromHere())
                return reply(ErrorResult("The recorder didn't start recording: it isn't connected (off, out of range, or the Boya app has it). "
                                         "recorder_status shows its state."));
            Json d = Json::Object();
            d.Set("recording", true);
            d.Set("note", "Recording on the recorder. Call record_on_recorder with action stop to end it.");
            reply(JsonResult(d));
        });
    }
    if (action == "stop") {
        if (!NeoRecordingFromHere()) return reply(ErrorResult("No recording was started from this PC."));
        const double since = NowSeconds();
        NeoToggleRecording();
        return ReplyWithTake(since, std::clamp(a["wait_seconds"].Num(30), 0.0, 600.0),
                             "The recorder stopped but no recording came. Its firmware may not keep recordings started over Bluetooth: ask the person "
                             "to press Record on the device, then use collect_from_recorder.",
                             reply);
    }
    reply(ErrorResult("action: start or stop."));
}

void CollectTool(const Json& a, Reply reply) {
    if (!NeoHasDevice())
        return reply(ErrorResult("No voice recorder is set up on this PC. The person at the PC sets one up once: Settings › Voice recorder › Set up."));
    const double since = NowSeconds();
    NeoCheckNow();  // starts collecting when it was paused
    ReplyWithTake(since, std::clamp(a["wait_seconds"].Num(30), 0.0, 600.0), "No new recording arrived. Record and stop one on the device, then call again.",
                  reply);
}

// ---- schemas ----

Json Schema(const std::string& props, const char* required = "") {
    std::string s = "{\"type\": \"object\", \"properties\": {" + props + "}";
    if (*required) s += ", \"required\": [" + std::string(required) + "]";
    s += "}";
    bool ok = false;
    Json j = Json::Parse(s, &ok);
    return ok ? j : Json::Parse(R"({"type": "object"})");
}

Tool Make(const char* name, const char* title, const char* description, Json schema, std::function<void(const Json&, Reply)> run, bool readOnly = false,
          int timeoutSeconds = 60) {
    Tool t;
    t.name = name;
    t.title = title;
    t.description = description;
    t.inputSchema = std::move(schema);
    t.run = std::move(run);
    t.readOnly = readOnly;
    t.uiThread = true;
    t.timeoutMs = timeoutSeconds * 1000;
    return t;
}

const char kMeetingId[] = R"("id": {"type": "string", "description": "The meeting's id from list_meetings, part of its title, or \"latest\" (the default)."})";
const char kSpans[] = R"({"type": "array", "items": {"type": "object", "properties": {"start": {"type": "number"}, "end": {"type": "number"}}, "required": ["start", "end"]}, "description": "Time spans in seconds of the original recording."})";

}  // namespace

std::vector<mcp::Tool> MeetingAgentTools(Settings* settings) {
    g_settings = settings;
    const std::string id = kMeetingId, spans = kSpans;
    std::vector<Tool> t;
    t.push_back(Make("start_meeting_recording", "Record a meeting",
                     "Starts recording a meeting's sound (no video): everyone else in the call (system audio, optionally only one app's) and the "
                     "person at the computer (microphone), on separate tracks. Returns right away; call stop_meeting_recording to finish. After it "
                     "stops, the meeting is transcribed on this PC with who spoke (You / Others).",
                     Schema(R"("title": {"type": "string"}, "system_audio": {"type": "boolean"}, "microphone": {"type": "boolean"},
    "app_bundle_id": {"type": "string", "description": "Only this app's sound for Others: its program on Windows, e.g. Zoom.exe or ms-teams.exe. Default: the app's setting (all apps)."},
    "transcribe": {"type": "boolean", "description": "Transcribe after stopping. Default: the app's setting (on)."})"),
                     StartTool));
    t.push_back(Make("stop_meeting_recording", "Stop the meeting recording",
                     "Stops the meeting recording, waits until meeting.m4a is saved and returns the meeting (id, folder, files, length, markers). "
                     "The transcript follows; get_meeting waits for it.",
                     Schema(R"("discard": {"type": "boolean", "description": "Throw the recording away instead."})"), StopTool, false, 300));
    t.push_back(Make("add_meeting_marker", "Mark a moment in the meeting",
                     "Marks a moment of the running meeting recording (e.g. \"pricing decision\"). Markers are saved with the meeting.",
                     Schema(R"("label": {"type": "string"}, "seconds": {"type": "number", "minimum": 0, "description": "Recording time. Default: now."})", "\"label\""),
                     MarkTool));
    t.push_back(Make("list_meetings", "List meetings",
                     "The audio gallery: meetings, opened audio files and voice-recorder recordings, with id, title, date, length, edited length, "
                     "transcript state, whether there's a summary, tags, stars (0–5) and source. query searches titles, tags, notes and "
                     "transcripts; tags, min_stars, source and since filter; sort orders (default newest).",
                     Schema(R"("query": {"type": "string"}, "limit": {"type": "integer", "minimum": 1, "maximum": 200, "description": "Default 20."},
    "tags": {"type": "array", "items": {"type": "string"}, "description": "Only recordings with all of these tags."},
    "min_stars": {"type": "integer", "minimum": 0, "maximum": 5, "description": "1 = starred."},
    "source": {"type": "string", "enum": ["meeting", "recorder", "imported"], "description": "meeting: recorded on this PC, recorder: from the voice recorder, imported: an opened file."},
    "since": {"type": "string", "enum": ["any", "today", "week", "month", "year"]},
    "sort": {"type": "string", "enum": ["newest", "oldest", "title", "longest", "shortest", "rating"]})"),
                     ListTool, true));
    t.push_back(Make("get_meeting", "Read a meeting",
                     "A meeting's transcript (speaker, start/end seconds, text, and the text left after cuts), markers, notes, summary, outputs "
                     "and file paths. Waits for a transcript still being made (up to wait_seconds). words: true adds every word's time (for "
                     "precise cuts with edit_meeting).",
                     Schema(id + R"(, "words": {"type": "boolean", "description": "Include word times. Default false."},
    "wait_seconds": {"type": "number", "minimum": 0, "maximum": 600, "description": "How long to wait for the transcript. Default 120."})"),
                     GetTool, true, 620));
    t.push_back(Make("organize_meeting", "Label, star or rename recordings",
                     "Organizes recordings in the audio gallery like a person does in the Meetings window: rename (title; also renames its "
                     "folder), stars (0–5, 0 clears), add_tags / remove_tags. ids takes several recordings at once (title then works as a batch "
                     "template: {n} number, {name} current title, {date}, {length}). rename_tag / delete_tag change a tag on every recording. "
                     "Returns the recordings as list_meetings does.",
                     Schema(R"("id": {"type": "string", "description": "The recording's id from list_meetings (or its exact title)."},
    "ids": {"type": "array", "items": {"type": "string"}, "description": "Several recordings instead of id."},
    "title": {"type": "string"}, "stars": {"type": "integer", "minimum": 0, "maximum": 5},
    "add_tags": {"type": "array", "items": {"type": "string"}}, "remove_tags": {"type": "array", "items": {"type": "string"}},
    "rename_tag": {"type": "object", "properties": {"from": {"type": "string"}, "to": {"type": "string"}}, "required": ["from", "to"]},
    "delete_tag": {"type": "string"})"),
                     OrganizeTool));
    t.push_back(Make("edit_meeting", "Clean up and cut a meeting",
                     "Edits a meeting by cutting audio (the files are never changed; playback and exports skip cuts). remove_fillers cuts "
                     "um/uh/er…, remove_repeats cuts stammered repeats (\"the the\"), shorten_pauses turns silences over min_pause seconds into "
                     "0.4 s. cut / restore take time spans; cut_lines takes line ids from get_meeting. Returns the edited length.",
                     Schema(id + R"(, "remove_fillers": {"type": "boolean"}, "remove_repeats": {"type": "boolean"}, "shorten_pauses": {"type": "boolean"},
    "min_pause": {"type": "number", "minimum": 0.3, "maximum": 10, "description": "Default 1.0 s."},
    "cut": )" + spans + R"(, "cut_lines": {"type": "array", "items": {"type": "string"}}, "restore": )" + spans + R"(,
    "restore_all": {"type": "boolean", "description": "Remove every cut first."})"),
                     EditTool, false, 180));
    t.push_back(Make("export_meeting", "Export a meeting",
                     "Writes the edited audio (edited.m4a; enhance adds a rumble filter, compression and even loudness) and/or the transcript in "
                     "the formats asked (markdown, text, srt, json), edited (cuts left out, re-timed) or full. Returns the file paths.",
                     Schema(id + R"(, "audio": {"type": "boolean", "description": "Export edited.m4a. Default true."}, "enhance": {"type": "boolean", "description": "Default: the app's setting (on)."},
    "formats": {"type": "array", "items": {"type": "string", "enum": ["markdown", "text", "srt", "json"]}, "description": "Default [\"markdown\"]."},
    "edited": {"type": "boolean", "description": "Transcripts without the cut words. Default true."})"),
                     ExportTool, false, 600));
    t.push_back(Make("transcribe_meeting", "Transcribe a meeting again",
                     "Transcribes a meeting again on this PC (e.g. in another language). Returns at once; get_meeting waits for the result.",
                     Schema(id + R"(, "language": {"type": "string", "description": "A locale like en-US or vi-VN, for this meeting only. Default: the app's setting."})"),
                     TranscribeTool));
    t.push_back(Make("import_audio", "Open an audio file to edit",
                     "Copies an audio file's sound (or a video's) into Meetings as a new meeting and transcribes it, so it can be read, cleaned up "
                     "and exported like a recording. Returns its id.",
                     Schema(R"("path": {"type": "string"}, "title": {"type": "string"})", "\"path\""), ImportTool, false, 300));
    t.push_back(Make("save_meeting_audio", "Save a meeting's audio in another format",
                     "Saves a meeting's whole recording as m4a (AAC), wav (16-bit), flac (lossless, when Windows can write it) or original (a "
                     "voice recorder's own .ogg file, when the meeting came from one), next to its other files. Returns the file path. MP3 isn't "
                     "available.",
                     Schema(id + R"(, "format": {"type": "string", "enum": ["m4a", "wav", "flac", "original"]})", "\"format\""), SaveAudioTool, false, 300));
    t.push_back(Make("clean_up_sound", "Clean up a meeting's sound",
                     "Cleans up a meeting's recording: removes the start click, repairs clipped peaks, filters rumble, tames boxiness, harsh "
                     "\"s\" sounds and pops, evens out levels and brings speech to podcast loudness, saved as clean.m4a. The meeting then plays, "
                     "transcribes and exports the cleaned-up sound. on: false switches back to the original, which is always kept. Run "
                     "transcribe_meeting afterwards for a transcript from the clearer sound.",
                     Schema(id + R"(, "on": {"type": "boolean", "description": "Default true. false: use the original sound."})"), CleanSoundTool, false, 900));
    t.push_back(Make("recorder_status", "Voice recorder status",
                     "The Boya Notra Neo voice recorder set up on this PC: whether there is one, its serial number, whether recordings are being "
                     "collected over Bluetooth, what it's doing now, and the last recording collected.",
                     Schema(""), RecorderStatusTool, true));
    t.push_back(Make("record_on_recorder", "Record on the voice recorder",
                     "Starts or stops a recording on the Boya Notra Neo set up on this PC (its red light shows it's recording). Stopping waits up "
                     "to wait_seconds for the recording to be collected and returns it as a meeting. Some firmware doesn't keep recordings "
                     "started over Bluetooth: then stop returns collected: false and the person should press Record on the device.",
                     Schema(R"("action": {"type": "string", "enum": ["start", "stop"]},
    "wait_seconds": {"type": "number", "minimum": 0, "maximum": 600, "description": "For stop. Default 30."})", "\"action\""),
                     RecordOnRecorderTool, false, 620));
    t.push_back(Make("collect_from_recorder", "Collect from the voice recorder",
                     "Makes sure recordings are being collected from the Boya Notra Neo set up on this PC, checks for a new one now, and waits up "
                     "to wait_seconds for one to arrive (recorded and stopped on the device). A collected recording becomes a meeting "
                     "(transcribed like any other) and is returned. Setting a recorder up the first time needs the person at the PC.",
                     Schema(R"("wait_seconds": {"type": "number", "minimum": 0, "maximum": 600, "description": "Default 30."})"), CollectTool, false, 620));
    return t;
}

// ---- tests ----

namespace {

// A tool's reply when it answers at once (list, organize, recorder_status).
Json Call(const std::vector<Tool>& tools, const char* name, const char* args) {
    Json out;
    for (const auto& t : tools)
        if (t.name == name) t.run(Json::Parse(args), [&out](Json r) { out = std::move(r); });
    return out;
}

Meeting Saved(MeetingStore& store, const std::wstring& title, const std::wstring& tag) {
    Meeting m;
    m.id = NewUuid();
    m.title = title;
    m.created = NowSeconds() - 60;
    m.duration = 30;
    m.hasOthers = true;
    m.tags = {tag};
    m.folder = store.UniqueFolder(MeetingFolderName(m.created, m.title));
    store.Save(m);
    return m;
}

}  // namespace

// The same tools and order as the Mac (AgentTests testToolsMatchWindows), each with a valid object schema.
ATHER_TEST(meeting_agent_tools_match_the_mac) {
    Settings s;
    const auto tools = MeetingAgentTools(&s);
    std::vector<std::string> names;
    for (const auto& t : tools) {
        names.push_back(t.name);
        CHECK(t.inputSchema.IsObject() && t.inputSchema["type"].Str() == "object" && t.inputSchema["properties"].IsObject());
        CHECK(!t.description.empty());
    }
    CHECK((names == std::vector<std::string>{"start_meeting_recording", "stop_meeting_recording", "add_meeting_marker", "list_meetings", "get_meeting",
                                             "organize_meeting", "edit_meeting", "export_meeting", "transcribe_meeting", "import_audio",
                                             "save_meeting_audio", "clean_up_sound", "recorder_status", "record_on_recorder", "collect_from_recorder"}));
    for (const auto& t : tools)
        if (t.name == "edit_meeting") CHECK(t.inputSchema["properties"]["cut"]["items"]["required"].size() == 2u);
    // Without a recorder: says how to set one up, and collecting needs the person at the PC.
    if (!NeoHasDevice()) {
        const Json st = Call(tools, "recorder_status", "{}");
        CHECK(!st["structuredContent"]["set_up"].Bool(true));
        CHECK(st["structuredContent"]["how_to_set_up"].IsString());
        CHECK(Call(tools, "collect_from_recorder", "{}")["isError"].Bool());
    }
    g_settings = nullptr;  // `s` goes away with this test
}

// AudioLibraryTests testAgentToolsListAndOrganize and testOrganizeNeedsExactRecordings.
ATHER_TEST(meeting_agent_lists_and_organizes) {
    Settings s;
    const auto tools = MeetingAgentTools(&s);
    auto& store = MeetingStore::Shared();
    const std::wstring before = store.Root();
    const std::wstring captures = test::TempDir();
    store.SetCapturesFolder(captures);
    const std::wstring tag = L"agent-" + NewUuid().substr(0, 6);
    const std::string t8 = ToUtf8(tag);
    const Meeting a = Saved(store, L"Agent gallery 1", tag), b = Saved(store, L"Agent gallery 2", tag);
    const std::string ids = "[\"" + ToUtf8(a.id) + "\", \"" + ToUtf8(b.id) + "\"]";

    Json r = Call(tools, "organize_meeting", ("{\"ids\": " + ids + R"(, "stars": 2, "add_tags": ["call"], "title": "Call {n}"})").c_str());
    const Json& out = r["structuredContent"]["meetings"];
    CHECK_EQ(out.size(), 2u);
    CHECK(out[0]["title"].Str() == "Call 1" && out[1]["title"].Str() == "Call 2");
    CHECK_EQ(out[0]["stars"].Int(), 2);
    CHECK(out[0]["tags"].size() == 2u && out[0]["tags"][0].Str() == t8 && out[0]["tags"][1].Str() == "call");
    CHECK(out[0]["source"].Str() == "meeting");

    Call(tools, "organize_meeting", ("{\"id\": \"" + ToUtf8(a.id) + R"(", "stars": 0, "remove_tags": ["call"]})").c_str());
    CHECK_EQ(Call(tools, "list_meetings", ("{\"tags\": [\"" + t8 + "\"], \"min_stars\": 1}").c_str())["structuredContent"]["total"].Int(), 1);
    const Json byTitle = Call(tools, "list_meetings", ("{\"tags\": [\"" + t8 + "\"], \"sort\": \"title\"}").c_str())["structuredContent"]["meetings"];
    CHECK(byTitle.size() == 2u && byTitle[0]["title"].Str() == "Call 1" && byTitle[1]["title"].Str() == "Call 2");

    // Only recordings named exactly: never the latest, never a partial title, nothing when one name is wrong.
    CHECK(Call(tools, "organize_meeting", R"({"stars": 3})")["isError"].Bool());
    CHECK(Call(tools, "organize_meeting", R"({"id": "Call", "stars": 3})")["isError"].Bool());
    CHECK(Call(tools, "organize_meeting", ("{\"ids\": [\"" + ToUtf8(a.id) + R"(", "nope"], "stars": 3})").c_str())["isError"].Bool());
    CHECK_EQ(store.Find(a.id)->rating, 0);
    CHECK(!Call(tools, "organize_meeting", R"({"id": "call 2", "stars": 3})")["isError"].Bool(false));  // an exact title, any case
    CHECK_EQ(store.Find(b.id)->rating, 3);

    Call(tools, "organize_meeting", ("{\"rename_tag\": {\"from\": \"" + t8 + "\", \"to\": \"" + t8 + "-x\"}}").c_str());
    CHECK_EQ(Call(tools, "list_meetings", ("{\"tags\": [\"" + t8 + "-x\"]}").c_str())["structuredContent"]["total"].Int(), 2);
    Call(tools, "organize_meeting", ("{\"delete_tag\": \"" + t8 + "-x\"}").c_str());
    CHECK_EQ(Call(tools, "list_meetings", ("{\"tags\": [\"" + t8 + "-x\"]}").c_str())["structuredContent"]["total"].Int(), 0);

    // An id, part of a title or "latest" finds a meeting to read; a missing one says so.
    std::string err;
    CHECK(Find(Json::Parse("{\"id\": \"gallery\"}"), &err) == std::nullopt);  // renamed away
    CHECK(Find(Json::Parse("{\"id\": \"call 1\"}"), &err).value_or(Meeting{}).id == a.id);
    CHECK(Find(Json::Parse("{}"), &err).has_value());

    store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);
    g_settings = nullptr;  // `s` goes away with this test
}

}  // namespace ather
