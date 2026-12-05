#pragma once
// Meetings (Meeting.swift, MeetingEdit.swift on the Mac): one folder per meeting in <captures>\Meetings\, holding
//   meeting.m4a          both sources mixed (what you share)
//   tracks\others.m4a    system audio: everyone else in the call
//   tracks\you.m4a       the microphone: you
//   meeting.json         the source of truth (same keys and types as the Mac, so a folder opens on both)
//   transcript.md        readable notes, rewritten whenever meeting.json is
//   transcript.json      word by word, for AI agents
//   edited.m4a, clean.m4a, recorder.ogg (a voice recorder's original bytes)
// A meeting still being recorded lives in a hidden ".recording-<id>" folder, so the store never lists it.
//
// Pure C++ (no Windows headers): the model, its JSON, the transcript, the edit arithmetic and the exports. The store
// that reads and writes folders is in meeting_store.cpp.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "json.h"

namespace ather {

enum class Speaker { Me, Others };
const wchar_t* SpeakerLabel(Speaker s);  // You, Others
const char* SpeakerKey(Speaker s);       // me, others (the JSON value)

struct TimedWord {
    double start = 0, end = 0;
    std::wstring text;
};

struct MeetingMarker {
    std::wstring id;
    double time = 0;
    std::wstring label;
};

struct MeetingLine {
    std::wstring id;
    double start = 0, end = 0;
    Speaker speaker = Speaker::Others;
    std::wstring text;
    std::vector<TimedWord> words;  // each word's time, for editing the audio by its text
};

// A stretch of the recording left out of the edit. The files never change; playback and exports skip it.
enum class CutReason { Manual, Filler, Repeated, Pause, Trim };
struct MeetingCut {
    std::wstring id;
    double start = 0, end = 0;
    CutReason reason = CutReason::Manual;
    double Length() const { return end > start ? end - start : 0; }
};

// Something made from the transcript: a follow-up email, show notes, key quotes.
struct MeetingOutput {
    std::wstring id;
    std::wstring kind, text;
    double created = 0;  // seconds since 1970 (UTC)
};

struct MeetingSummary {
    std::wstring overview;
    std::vector<std::wstring> keyPoints, decisions, actionItems;
    double created = 0;
    bool Empty() const { return overview.empty() && keyPoints.empty() && decisions.empty() && actionItems.empty(); }
};

enum class TranscriptState { None, Pending, Running, Done, Failed };

struct Meeting {
    int format = 1;
    std::wstring id;  // an uppercase UUID, as Swift writes them
    std::wstring title = L"Meeting";
    double created = 0;   // when recording started, seconds since 1970 (UTC)
    double duration = 0;  // recording time, pauses left out
    std::wstring app;     // the app whose sound was recorded; empty: all apps
    bool hasOthers = false, hasYou = false;
    std::wstring micName;
    std::vector<MeetingMarker> markers;
    std::vector<MeetingLine> lines;
    std::wstring notes;
    std::optional<MeetingSummary> summary;
    TranscriptState transcript = TranscriptState::None;
    std::optional<std::wstring> transcriptError, transcriptEngine, language, summaryError;
    std::vector<MeetingCut> cuts;
    std::map<std::wstring, std::wstring> names;  // speaker key → name shown ("others" → "Guest")
    std::vector<MeetingOutput> outputs;
    bool imported = false;    // opened from an audio file rather than recorded
    bool cleanSound = false;  // play and export clean.m4a; the original stays
    int cleanVersion = 0;     // which version of the clean-up made clean.m4a
    std::vector<std::wstring> tags;
    int rating = 0;  // 0–5 stars

    // Not saved.
    bool fromRecorder = false;  // collected from a voice recorder (recorder.ogg is in the folder)
    std::wstring folder;        // where meeting.json was found
    Json extra;                 // keys this version doesn't know, written back unchanged

    std::wstring Name(Speaker s) const;
    std::vector<Speaker> Tracks() const;  // Others first, then You
    std::wstring SourcesLabel() const;
    std::wstring SearchText() const;  // lowercased: title, notes, app, tags, markers, transcript, summary

    std::wstring Path(const wchar_t* file) const { return folder + L"\\" + file; }
    std::wstring AudioPath() const { return Path(L"meeting.m4a"); }
    std::wstring JsonPath() const { return Path(L"meeting.json"); }
    std::wstring MarkdownPath() const { return Path(L"transcript.md"); }
    std::wstring AgentPath() const { return Path(L"transcript.json"); }
    std::wstring CleanPath() const { return Path(L"clean.m4a"); }
    std::wstring EditedAudioPath() const { return Path(L"edited.m4a"); }
    std::wstring TrackPath(Speaker s) const { return Path(s == Speaker::Me ? L"tracks\\you.m4a" : L"tracks\\others.m4a"); }
};

// A new random UUID, uppercase ("E621E1F8-C36C-495A-93FC-0C247A3E6E5F").
std::wstring NewUuid();

// ---- meeting.json ----

Json MeetingToJson(const Meeting& m);  // every key, sorted, unknown keys kept
// Missing or unreadable keys fall back to their defaults, so a meeting.json from another version still opens.
Meeting MeetingFromJson(const Json& j);
std::string MeetingJsonText(const Meeting& m);  // pretty, as the Mac writes it

// ---- dates and times ----

std::string IsoDate(double unixSeconds);                        // 2026-12-05T09:41:00Z (whole seconds, as Swift's .iso8601)
bool ParseIsoDate(const std::string& s, double* unixSeconds);  // also takes fractions and ±hh:mm
double NowSeconds();

namespace meeting_format {
std::wstring Clock(double t);    // 1:02:03 or 2:03
std::wstring SrtTime(double t);  // 00:01:23,450
std::wstring Length(double t);   // 45 s, 12 min, 1 h 2 min
std::wstring Short(double t);    // 12m, 1h 05m (batch rename's {length})
std::wstring FolderStamp(double created);   // yyyy-MM-dd HH-mm (local time)
std::wstring DefaultTitle(double created);  // Fri 5 Dec, 14:03
std::wstring DateTime(double created);      // 5 Dec 2026, 14:03
std::wstring Day(double created);           // yyyy-MM-dd
}  // namespace meeting_format

// A file or folder name from a title: no \ / : * ? " < > | or control characters, no leading or trailing dots or spaces.
std::wstring SanitizeFileName(const std::wstring& s, size_t maxLen = 150);
// The folder name for a meeting: "<yyyy-MM-dd HH-mm> <title>".
std::wstring MeetingFolderName(double created, const std::wstring& title);

// ---- text helpers (Unicode-aware enough for Vietnamese) ----

std::wstring LowerText(const std::wstring& s);
std::wstring TrimText(const std::wstring& s);
bool IsWordChar(wchar_t c);

// ---- transcript: words → lines per speaker, echo removed, both speakers merged ----

namespace meeting_transcript {
// A speaker's words become lines: a new line after a pause of 1.2 s, after a sentence end and a 0.5 s pause, or once a
// line runs 30 s.
std::vector<MeetingLine> Lines(std::vector<TimedWord> words, Speaker speaker);
std::vector<std::wstring> NormalizedWords(const std::wstring& s);
double Overlap(const std::wstring& a, const std::wstring& b);  // how much of a's words are in b, 0…1
// A "You" line that mostly repeats what Others said at the same time is the speakers' echo on the microphone.
std::vector<MeetingLine> RemoveEcho(const std::vector<MeetingLine>& me, const std::vector<MeetingLine>& others);
std::vector<MeetingLine> Merge(const std::vector<TimedWord>& me, const std::vector<TimedWord>& others);
}  // namespace meeting_transcript

// ---- editing by text: every edit is a cut ----

namespace meeting_edit {
struct Span {
    double start = 0, end = 0;
};
std::vector<Span> Merged(const std::vector<MeetingCut>& cuts);  // sorted, non-overlapping; slivers < 30 ms merged
bool IsCut(double t, const std::vector<Span>& spans);
bool IsCut(const TimedWord& w, const std::vector<Span>& spans);  // its middle is
std::optional<double> CutEnd(double t, const std::vector<Span>& spans);
std::vector<Span> Kept(double duration, const std::vector<Span>& spans);
double EditedTime(double t, const std::vector<Span>& spans);
double EditedDuration(const Meeting& m);
double SavedSeconds(const Meeting& m);
bool Cut(Meeting& m, double start, double end, CutReason reason = CutReason::Manual);
void Restore(Meeting& m, double start, double end);
void RemoveCuts(Meeting& m, CutReason reason);
std::vector<MeetingLine> EditedLines(const Meeting& m);
std::wstring Join(const std::vector<std::wstring>& words);
std::wstring Bare(const std::wstring& w);
bool IsFiller(const std::wstring& word);
std::vector<MeetingCut> FillerCuts(const Meeting& m);
std::vector<MeetingCut> RepeatCuts(const Meeting& m);
float SilenceThreshold(const std::vector<float>& rms);
std::vector<MeetingCut> PauseCuts(const std::vector<float>& rms, double window, double minPause = 1.0, double keep = 0.4,
                                  std::optional<float> threshold = std::nullopt);
struct CleanupResult {
    int fillers = 0, repeats = 0, pauses = 0;
    double saved = 0;
};
// Adds the clean-up cuts asked for (replacing earlier ones of the same kind). `rms`: loudness per 20 ms, for pauses.
CleanupResult CleanUp(Meeting& m, bool fillers, bool repeats, bool pauses, const std::vector<float>& rms, double minPause = 1.0,
                      double keep = 0.4);
}  // namespace meeting_edit

// ---- exports ----

enum class MeetingExportKind { Markdown, Text, Srt, Json };
const wchar_t* ExportExtension(MeetingExportKind k);  // md, txt, srt, json
const wchar_t* ExportTitle(MeetingExportKind k);
std::wstring ExportMarkdown(const Meeting& m, bool edited = false);
std::wstring ExportText(const Meeting& m, bool edited = false);
std::wstring ExportSrt(const Meeting& m, bool edited = false);
Json AgentJson(const Meeting& m);  // transcript.json: words with times, cut flags, the edited timeline
std::string ExportRender(const Meeting& m, MeetingExportKind k, bool edited = false);  // UTF-8

}  // namespace ather
