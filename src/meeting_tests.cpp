// Meeting model tests (MeetingTests.swift, MeetingEditTests.swift): the transcript, exports, meeting.json with the Mac,
// and the edit arithmetic. Pure: these also run without Windows.
#include <algorithm>
#include <cmath>

#include "meeting.h"
#include "meetings_model.h"
#include "selftest.h"

namespace ather {
namespace {

std::vector<TimedWord> Words(const std::wstring& text, double start, double step = 0.4) {
    std::vector<TimedWord> out;
    size_t i = 0;
    for (size_t a = 0; a <= text.size();) {
        size_t b = text.find(L' ', a);
        if (b == std::wstring::npos) b = text.size();
        if (b > a) {
            out.push_back({start + i * step, start + i * step + step * 0.8, text.substr(a, b - a)});
            ++i;
        }
        a = b + 1;
    }
    return out;
}

std::vector<TimedWord> Cat(std::vector<TimedWord> a, const std::vector<TimedWord>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Meeting Sample() {
    Meeting m;
    m.id = NewUuid();
    m.title = L"Sprint planning";
    m.created = 1764927660;  // 2025-12-05T09:41:00Z
    m.duration = 20;
    m.hasOthers = m.hasYou = true;
    m.transcript = TranscriptState::Done;
    m.lines = meeting_transcript::Merge(Words(L"So um I think we we should ship on Friday.", 6),
                                        Cat(Words(L"Morning everyone. Let's look at the release.", 0.5), Words(L"Friday works, uh, for the design team.", 12)));
    m.markers = {{NewUuid(), 7, L"Ship date"}};
    return m;
}

const MeetingLine* First(const std::vector<MeetingLine>& lines, Speaker s, bool last = false) {
    const MeetingLine* found = nullptr;
    for (const auto& l : lines)
        if (l.speaker == s) {
            found = &l;
            if (!last) break;
        }
    return found;
}

bool Has(const std::wstring& hay, const std::wstring& needle) { return hay.find(needle) != std::wstring::npos; }

}  // namespace

ATHER_TEST(meeting_lines_split_on_pauses_and_sentences) {
    auto w = Words(L"Hello there. How are you", 0);
    for (int i = 2; i < 5; ++i) w[i].start += 0.6, w[i].end += 0.6;  // a sentence end, then a short pause
    const auto lines = meeting_transcript::Lines(Cat(w, Words(L"Later words", 10)), Speaker::Others);
    CHECK_EQ(lines.size(), 3u);
    if (lines.size() == 3) {
        CHECK(lines[0].text == L"Hello there." && lines[1].text == L"How are you" && lines[2].text == L"Later words");
        CHECK_EQ(lines[0].words.size(), 2u);
        CHECK_NEAR(lines[2].start, 10, 0.001);
    }
    for (const auto& l : lines) CHECK(l.speaker == Speaker::Others);
}

ATHER_TEST(meeting_echo_of_others_on_the_microphone_is_dropped) {
    const auto others = Words(L"we need the budget numbers by Monday", 2);
    const auto echo = Words(L"need the budget numbers by Monday", 2.3);  // the mic heard the speakers
    const auto lines = meeting_transcript::Merge(Cat(echo, Words(L"I can send them tonight", 8)), others);
    CHECK_EQ(lines.size(), 2u);
    if (lines.size() == 2) {
        CHECK(lines[0].speaker == Speaker::Others && lines[1].speaker == Speaker::Me);
        CHECK(lines[1].text == L"I can send them tonight");
    }
    // Talking over each other with different words keeps both.
    CHECK_EQ(meeting_transcript::Merge(Words(L"wait one second please", 2.2), others).size(), 2u);
    // Vietnamese words are words too.
    CHECK((meeting_transcript::NormalizedWords(L"Chào buổi sáng, mọi người!") ==
           std::vector<std::wstring>{L"chào", L"buổi", L"sáng", L"mọi", L"người"}));
    CHECK_NEAR(meeting_transcript::Overlap(L"Chào mọi người", L"chào MỌI người nhé"), 1.0, 0.001);
}

ATHER_TEST(meeting_exports) {
    Meeting m = Sample();
    m.names = {{L"others", L"Team"}};
    m.summary = MeetingSummary{L"Ship Friday.", {L"Release review"}, {L"Ship on Friday"}, {L"You: tell design"}, m.created};
    const std::wstring md = ExportMarkdown(m);
    CHECK(Has(md, L"# Sprint planning"));
    CHECK(Has(md, L"## Action items\n\n- [ ] You: tell design"));
    CHECK(Has(md, L"**0:00 Team:** Morning everyone."));
    CHECK(Has(md, L"**0:06 You:** So um I think we we should ship on Friday."));
    CHECK(Has(md, L"- **0:07** Ship date"));
    const std::wstring srt = ExportSrt(m);
    CHECK(srt.starts_with(L"1\n00:00:00,500 --> "));
    CHECK(Has(srt, L"You: So um I think"));
    CHECK(Has(ExportText(m), L"[0:12] Team: Friday works, uh, for the design team."));
    CHECK(meeting_format::Clock(3725) == L"1:02:05");
    CHECK(meeting_format::SrtTime(83.45) == L"00:01:23,450");
    CHECK(meeting_format::Short(12 * 60) == L"12m" && meeting_format::Short(65 * 60) == L"1h 05m");
    // The agent's transcript.json: words with times, the edited text without the cut words.
    meeting_edit::Cut(m, 6.4, 6.7, CutReason::Filler);
    const Json j = AgentJson(m);
    CHECK(j["title"].Str() == "Sprint planning");
    bool found = false;
    for (const auto& l : j["lines"].Items())
        if (l["speaker"].Str() == "You") {
            found = true;
            CHECK(l["edited_text"].Str() == "So I think we we should ship on Friday.");
            CHECK(l["words"][0].Has("t"));
        }
    CHECK(found);
}

ATHER_TEST(meeting_json_round_trips_with_the_mac) {
    // Written by the Mac (JSONEncoder, .prettyPrinted, .sortedKeys, .iso8601), with a key this version doesn't know.
    const std::string mac = R"({
  "app" : "Zoom",
  "cleanSound" : true,
  "cleanVersion" : 2,
  "created" : "2026-12-05T05:56:00Z",
  "cuts" : [
    { "end" : 3.5, "id" : "0B1C7D4E-1A2B-4C3D-8E9F-001122334455", "reason" : "filler", "start" : 3.25 }
  ],
  "duration" : 1234.5,
  "format" : 1,
  "futureThing" : { "nested" : [1, 2, 3] },
  "hasOthers" : true,
  "hasYou" : false,
  "id" : "E621E1F8-C36C-495A-93FC-0C247A3E6E5F",
  "imported" : false,
  "language" : "vi-VN",
  "lines" : [
    { "end" : 4.2, "id" : "AAAAAAAA-1A2B-4C3D-8E9F-001122334455", "speaker" : "others", "start" : 1.5, "text" : "Xin chào mọi người",
      "words" : [ { "end" : 2, "start" : 1.5, "text" : "Xin" } ] }
  ],
  "markers" : [ { "id" : "BBBBBBBB-1A2B-4C3D-8E9F-001122334455", "label" : "Quan trọng", "time" : 10 } ],
  "micName" : "",
  "names" : { "others" : "Khách" },
  "notes" : "line one\nline \"two\"",
  "outputs" : [ { "created" : "2026-12-05T06:00:00Z", "id" : "CCCCCCCC-1A2B-4C3D-8E9F-001122334455", "kind" : "Email", "text" : "Hi" } ],
  "rating" : 9,
  "summary" : { "actionItems" : [ "Tín: write the notes" ], "created" : "2026-12-05T06:01:00Z", "decisions" : [ ], "keyPoints" : [ "A" ], "overview" : "Done." },
  "tags" : [ "Client", "vi" ],
  "title" : "Họp khách hàng",
  "transcript" : "done",
  "transcriptEngine" : "Windows speech"
})";
    bool ok = false;
    const Json src = Json::Parse(mac, &ok);
    CHECK(ok);
    const Meeting m = MeetingFromJson(src);
    CHECK(m.id == L"E621E1F8-C36C-495A-93FC-0C247A3E6E5F" && m.title == L"Họp khách hàng" && m.app == L"Zoom");
    CHECK_NEAR(m.created, 1796450160, 0.5);
    CHECK_NEAR(m.duration, 1234.5, 1e-9);
    CHECK(m.hasOthers && !m.hasYou && m.cleanSound && m.cleanVersion == 2 && !m.imported);
    CHECK_EQ(m.rating, 5);  // clamped
    CHECK(m.language && *m.language == L"vi-VN" && m.transcript == TranscriptState::Done);
    CHECK(m.lines.size() == 1 && m.lines[0].words.size() == 1 && m.lines[0].text == L"Xin chào mọi người");
    CHECK(m.cuts.size() == 1 && m.cuts[0].reason == CutReason::Filler);
    CHECK(m.markers.size() == 1 && m.markers[0].label == L"Quan trọng");
    CHECK(m.summary && m.summary->actionItems.size() == 1 && m.summary->decisions.empty());
    CHECK(m.Name(Speaker::Others) == L"Khách" && m.Name(Speaker::Me) == L"You");
    CHECK(m.notes == L"line one\nline \"two\"");
    // Written back: the same meaning, every key the Mac's decoder needs, the unknown key kept, ISO dates without fractions.
    const Json back = Json::Parse(MeetingJsonText(m), &ok);
    CHECK(ok);
    for (const auto& [k, v] : src.Members()) {
        test::Note("key " + k);
        if (k == "rating") CHECK_EQ(back[k.c_str()].Int(), 5);
        else CHECK(back[k.c_str()].Dump() == v.Dump());
    }
    CHECK_EQ(back.size(), src.size());
    std::vector<std::string> keys;
    for (const auto& kv : back.Members()) keys.push_back(kv.first);
    CHECK(std::is_sorted(keys.begin(), keys.end()));
    // An older meeting.json with missing keys still loads.
    const Meeting old = MeetingFromJson(Json::Parse(R"({"title": "Old one", "duration": 5})"));
    CHECK(old.title == L"Old one" && old.duration == 5 && !old.id.empty() && old.transcript == TranscriptState::None);
    // A new meeting writes every key the Mac's decoders need (synthesized Codable: all fields of nested values).
    Meeting fresh = Sample();
    fresh.outputs = {{NewUuid(), L"Email", L"Hi", 1764927700.25}};
    const Json f = Json::Parse(MeetingJsonText(fresh));
    for (const char* k : {"format", "id", "title", "created", "duration", "app", "hasOthers", "hasYou", "micName", "markers", "lines",
                          "notes", "transcript", "cuts", "names", "outputs", "imported", "cleanSound", "cleanVersion", "tags", "rating"})
        CHECK(f.Has(k));
    CHECK(f["created"].Str() == "2025-12-05T09:41:00Z");
    CHECK(f["outputs"][0]["created"].Str() == "2025-12-05T09:41:40Z");  // whole seconds: Swift's .iso8601 reads no fractions
    for (const char* k : {"id", "time", "label"}) CHECK(f["markers"][0].Has(k));
    double t = 0;
    CHECK(ParseIsoDate("2026-12-05T12:56:00+07:00", &t) && std::fabs(t - 1796450160) < 0.5);
    CHECK(ParseIsoDate("2026-12-05T05:56:00.250Z", &t) && std::fabs(t - 1796450160.25) < 0.001);
    CHECK(!ParseIsoDate("yesterday", &t));
}

ATHER_TEST(meeting_folder_names) {
    CHECK(SanitizeFileName(L" a/b:c*d?\"e<f>g|h. ") == L"a_b_c_d__e_f_g_h");
    const std::wstring n = MeetingFolderName(1764927660, L"Sprint: planning");
    CHECK(n.size() > 17 && n.substr(16) == L" Sprint_ planning" && n[4] == L'-' && n[13] == L'-');
    CHECK_EQ(MeetingFolderName(1764927660, L"").size(), 16u);
}

ATHER_TEST(meeting_cut_arithmetic) {
    using namespace meeting_edit;
    Meeting m;
    m.duration = 10;
    Cut(m, 2, 3);
    Cut(m, 2.5, 4);   // overlaps: merged
    Cut(m, 8, 20);    // clamped to the end
    auto spans = Merged(m.cuts);
    CHECK_EQ(spans.size(), 2u);
    CHECK(spans[0].start == 2 && spans[0].end == 4 && spans[1].end == 10);
    CHECK_NEAR(EditedDuration(m), 6, 0.001);
    CHECK_NEAR(EditedTime(1, spans), 1, 0.001);
    CHECK_NEAR(EditedTime(3, spans), 2, 0.001);  // inside a cut: where the cut was
    CHECK_NEAR(EditedTime(5, spans), 3, 0.001);
    const auto kept = Kept(10, spans);
    CHECK(kept.size() == 2 && kept[0].start == 0 && kept[0].end == 2 && kept[1].start == 4 && kept[1].end == 8);
    CHECK(CutEnd(2.5, spans) == 4.0);
    CHECK(!CutEnd(5, spans));
    Restore(m, 2.5, 3);  // restoring the middle of a cut splits it
    spans = Merged(m.cuts);
    CHECK(spans.size() == 3 && spans[0].end == 2.5 && spans[1].start == 3 && spans[2].start == 8);
    CHECK_NEAR(EditedDuration(m), 6.5, 0.001);
    CHECK(!Cut(m, 5, 5.001));  // an empty cut is ignored
    // A 10 ms sliver between two cuts would overlap the fades at both joins: they become one.
    Meeting s;
    s.duration = 10;
    Cut(s, 1, 2);
    Cut(s, 2.01, 3);
    CHECK_EQ(Merged(s.cuts).size(), 1u);
    CHECK_EQ(Kept(10, Merged(s.cuts)).size(), 2u);
}

ATHER_TEST(meeting_edited_transcript_drops_cut_words_and_retimes) {
    using namespace meeting_edit;
    Meeting m = Sample();
    const MeetingLine mine = *First(m.lines, Speaker::Me);
    const auto um = std::find_if(mine.words.begin(), mine.words.end(), [](const TimedWord& w) { return w.text == L"um"; });
    CHECK(um != mine.words.end());
    if (um == mine.words.end()) return;
    Cut(m, um->start, um->end);
    const MeetingLine first = m.lines[0];
    Cut(m, first.start, first.end);  // the whole first line
    const auto edited = EditedLines(m);
    CHECK_EQ(edited.size(), m.lines.size() - 1);
    for (const auto& l : edited) CHECK(!Has(l.text, L"Morning"));
    const MeetingLine* e = First(edited, Speaker::Me);
    CHECK(e && e->text == L"So I think we we should ship on Friday.");
    if (e) CHECK_NEAR(e->start, mine.start - (first.end - first.start), 0.001);  // times move up by what was cut before
    CHECK(Has(ExportMarkdown(m, true), L"So I think we we should"));
}

ATHER_TEST(meeting_fillers_repeats_and_pauses) {
    using namespace meeting_edit;
    Meeting m = Sample();
    const auto r = CleanUp(m, true, true, false, {});
    CHECK_EQ(r.fillers, 2);  // um and uh,
    CHECK_EQ(r.repeats, 1);  // we we
    CHECK(r.saved > 0.5);
    const auto edited = EditedLines(m);
    CHECK(First(edited, Speaker::Me) && First(edited, Speaker::Me)->text == L"So I think we should ship on Friday.");
    CHECK(First(edited, Speaker::Others, true) && First(edited, Speaker::Others, true)->text == L"Friday works, for the design team.");
    const auto again = CleanUp(m, true, true, false, {});  // running it again replaces, not stacks
    CHECK_NEAR(again.saved, 0, 0.001);
    CHECK_EQ(m.cuts.size(), 3u);
    // 1 s loud, 2.5 s quiet, 1 s loud, 0.6 s quiet, 1 s loud at 20 ms windows: only the pause over 1 s.
    std::vector<float> rms;
    for (auto [secs, v] : std::vector<std::pair<double, float>>{{1.0, 0.2f}, {2.5, 0.001f}, {1.0, 0.2f}, {0.6, 0.001f}, {1.0, 0.2f}})
        rms.insert(rms.end(), (size_t)std::lround(secs / 0.02), v);
    const auto cuts = PauseCuts(rms, 0.02, 1.0, 0.4);
    CHECK_EQ(cuts.size(), 1u);
    if (!cuts.empty()) {
        CHECK_NEAR(cuts[0].start, 1.2, 0.03);
        CHECK_NEAR(cuts[0].end, 3.3, 0.03);
    }
}


// The Meetings window's editor (MeetingsModel): click and shift-click select words, ⌫ cuts them (and restores them when
// all are cut), undo and redo walk the cuts back and forth, and playback skips what was cut.
ATHER_TEST(meetings_editor_selects_cuts_and_undoes) {
    MeetingsEditor ed;
    int saves = 0;
    ed.save = [&](const Meeting&) { ++saves; };
    Meeting m = Sample();
    ed.Load(m);
    CHECK(ed.Words().size() > 10);
    CHECK_EQ(ed.LineStart().size(), m.lines.size());
    // The words of "So um I think we we should ship on Friday." (You's line).
    int so = -1;
    for (size_t i = 0; i < ed.Words().size(); ++i)
        if (ed.Words()[i].word.text == L"So") so = (int)i;
    CHECK(so >= 0);
    if (so < 0) return;
    CHECK_NEAR(ed.Click(so + 1, false), ed.Words()[so + 1].word.start, 0.0001);  // "um"
    CHECK(ed.Selection() && ed.Selection()->first == so + 1 && ed.Selection()->second == so + 1);
    const auto span = ed.SelectedSpan();
    CHECK(span && span->second == ed.Words()[so + 2].word.start);  // on to the next word, so the gap goes too
    ed.DeleteSelection();
    CHECK(ed.Words()[so + 1].cut && !ed.Words()[so + 2].cut);
    CHECK_EQ(ed.anchor, so + 2);  // the selection moved past the cut
    CHECK(ed.status.rfind(L"Cut ", 0) == 0);
    CHECK(ed.CanUndo() && !ed.CanRedo());
    CHECK(ed.SkipCut((span->first + span->second) / 2).has_value());
    CHECK(!ed.SkipCut(span->first - 0.05).has_value());
    // Shift-click extends; deleting a stretch that's all cut restores it.
    ed.Click(so + 1, false);
    CHECK(ed.SelectionIsCut());
    ed.DeleteSelection();
    CHECK(!ed.Words()[so + 1].cut);
    CHECK(ed.status.rfind(L"Restored ", 0) == 0);
    ed.Undo();
    CHECK(ed.Words()[so + 1].cut && ed.status == L"Undone");
    ed.Undo();
    CHECK(!ed.Words()[so + 1].cut && !ed.CanUndo() && ed.CanRedo());
    ed.Redo();
    CHECK(ed.Words()[so + 1].cut && ed.status == L"Redone");
    ed.Click(so, false);
    ed.Click(so + 3, true);
    CHECK(ed.Selection() && ed.Selection()->second - ed.Selection()->first == 3);
    ed.RestoreAll();
    CHECK(ed.Current()->cuts.empty());
    // Trimming keeps one start trim and one end trim.
    ed.TrimStart(1);
    ed.TrimStart(2);
    ed.TrimEnd(18);
    ed.TrimEnd(17);
    CHECK_EQ(ed.Current()->cuts.size(), 2u);
    CHECK_NEAR(meeting_edit::EditedDuration(*ed.Current()), 15, 0.001);
    // Clean up reports what it did.
    ed.RestoreAll();
    ed.CleanUp(true, true, false, {});
    CHECK(ed.status.rfind(L"Removed 2 filler words, 1 repeat · ", 0) == 0);
    CHECK(saves >= 10);
    // A line selects whole; the current line follows the playhead.
    CHECK(ed.SelectLine(0).has_value() && ed.Selection()->first == 0);
    CHECK_EQ(ed.CurrentLine(0.6), 0);
    CHECK_EQ(ed.CurrentLine(-1), -1);
    CHECK(!ed.SelectLine(999));
    CHECK_EQ(CleanupStatus({0, 0, 1, 2.6}, false, false, true), L"Removed 1 long pause · 2.6 s shorter");
}

// Opening a short meeting while a longer one is open drops a selection past its end (MeetingTests
// testSwitchingToAShorterMeetingRedrawsSafely), and a transcript arriving keeps a selection that still fits.
ATHER_TEST(meetings_editor_switching_to_a_shorter_meeting_is_safe) {
    MeetingsEditor ed;
    Meeting longer = Sample();
    ed.Load(longer);
    ed.Click((int)ed.Words().size() - 1, false);
    Meeting shorter;
    shorter.id = NewUuid();
    shorter.duration = 2;
    shorter.transcript = TranscriptState::Done;
    shorter.lines = meeting_transcript::Lines(Words(L"Hi.", 0), Speaker::Me);
    ed.Load(shorter);
    CHECK_EQ(ed.Words().size(), 1u);
    CHECK(ed.Words()[0].word.text == L"Hi.");
    CHECK(!ed.Selection() && ed.anchor == -1);
    CHECK(!ed.CanUndo());
    ed.Click(0, false);
    shorter.title = L"Renamed";
    ed.Refresh(shorter);
    CHECK(ed.Selection().has_value() && ed.Current()->title == L"Renamed");
    shorter.lines.clear();
    ed.Refresh(shorter);
    CHECK(!ed.Selection() && ed.Words().empty());
    ed.Load(std::nullopt);
    CHECK(!ed.Open() && ed.Words().empty() && ed.WordRange(0).second == 0);
}

// Notes typed in one meeting are saved to it even when another is opened before the save (MeetingTests
// testNotesGoToTheMeetingTheyWereTypedIn).
ATHER_TEST(meetings_editor_notes_go_to_the_meeting_they_were_typed_in) {
    MeetingsEditor ed;
    std::vector<std::pair<std::wstring, std::wstring>> saved;
    ed.saveNotes = [&](const std::wstring& id, const std::wstring& t) { saved.push_back({id, t}); };
    Meeting a = Sample(), b = Sample();
    b.id = NewUuid();
    b.notes = L"B's own notes";
    ed.Load(a);
    ed.SetNotes(L"typed in A");
    CHECK(ed.NotesPending());
    a.title = L"A renamed";  // the meeting changed on disk while typing: the typed notes stay
    ed.Refresh(a);
    CHECK(ed.Current()->notes == L"typed in A");
    ed.Load(b);  // switched before the save timer fired
    CHECK_EQ(saved.size(), 1u);
    CHECK(saved[0].first == a.id && saved[0].second == L"typed in A");
    CHECK(ed.Current()->notes == L"B's own notes" && !ed.NotesPending());
    ed.SetNotes(L"B's own notes");  // unchanged: nothing to save
    CHECK(!ed.NotesPending());
    ed.FlushNotes();
    CHECK_EQ(saved.size(), 1u);
}

}  // namespace ather
