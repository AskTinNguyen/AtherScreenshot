// Audio gallery tests (AudioLibraryTests.swift): tags and stars in meeting.json, filters, sorting, tags, batch-rename
// templates and the list's multi-selection. Pure: these also run without Windows.
#include "audio_library.h"
#include "selftest.h"

namespace ather {
namespace {

Meeting Rec(const std::wstring& title, double created, double duration = 60, std::vector<std::wstring> tags = {}, int rating = 0) {
    Meeting m;
    m.id = NewUuid();
    m.title = title;
    m.created = created;
    m.duration = duration;
    m.tags = std::move(tags);
    m.rating = rating;
    return m;
}

std::wstring Titles(const std::vector<Meeting>& all, const AudioFilter& f, AudioSort s, double now) {
    std::wstring out;
    for (const auto& m : audio_library::Apply(all, f, s, now)) out += (out.empty() ? L"" : L"|") + m.title;
    return out;
}

}  // namespace

// meeting.json from before the gallery opens with no tags and no stars; tags and stars survive a save and a read.
ATHER_TEST(audio_library_labels_are_saved) {
    const auto old = MeetingFromJson(Json::Parse(R"({"format":1,"id":"A0B1C2D3-0000-4000-8000-000000000001","title":"Old","created":"2026-01-02T03:04:05Z","duration":12})"));
    CHECK(old.tags.empty() && old.rating == 0 && SourceOf(old) == AudioSource::Meeting);
    Meeting n = Rec(L"Labelled", 1764927660, 60, {L"Client", L"pricing"}, 4);
    n.imported = true;
    const Meeting back = MeetingFromJson(Json::Parse(MeetingJsonText(n)));
    CHECK((back.tags == std::vector<std::wstring>{L"Client", L"pricing"}));
    CHECK_EQ(back.rating, 4);
    CHECK(SourceOf(back) == AudioSource::Imported);
    CHECK_EQ(MeetingFromJson(Json::Parse(R"({"title":"Too many","rating":9})")).rating, 5);  // stars are kept to 0–5
}

ATHER_TEST(audio_library_filters) {
    const double now = NowSeconds();
    Meeting a = Rec(L"Client kickoff", now, 120, {L"Client", L"Q1"}, 3);
    a.lines.push_back({NewUuid(), 0, 2, Speaker::Me, L"budget talk", {}});
    Meeting b = Rec(L"Standup", now - 10 * 86400, 900, {L"team"});
    b.cuts.push_back({NewUuid(), 1, 2, CutReason::Manual});
    Meeting c = Rec(L"Voice memo", now - 400 * 86400, 3600);
    c.fromRecorder = true;
    c.cleanSound = true;
    const std::vector<Meeting> all{a, b, c};
    auto titles = [&](const AudioFilter& f) { return Titles(all, f, AudioSort::Newest, now); };
    CHECK_EQ(titles({}), std::wstring(L"Client kickoff|Standup|Voice memo"));
    AudioFilter f;
    f.tags = {L"client", L"q1"};
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff"));  // all tags, any case
    f = {};
    f.tags = {L"client", L"team"};
    CHECK_EQ(titles(f), std::wstring(L""));
    f = {};
    f.untagged = true;
    CHECK_EQ(titles(f), std::wstring(L"Voice memo"));
    f = {};
    f.minRating = 1;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff"));
    f = {};
    f.sources = {AudioSource::Recorder};
    CHECK_EQ(titles(f), std::wstring(L"Voice memo"));
    f = {};
    f.period = AudioPeriod::Month;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff|Standup"));
    f = {};
    f.period = AudioPeriod::Today;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff"));
    f = {};
    f.period = AudioPeriod::Year;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff|Standup"));
    f = {};
    f.length = AudioLength::Medium;
    CHECK_EQ(titles(f), std::wstring(L"Standup"));
    f = {};
    f.length = AudioLength::Long;
    CHECK_EQ(titles(f), std::wstring(L"Voice memo"));
    f = {};
    f.transcribed = true;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff"));
    f = {};
    f.edited = true;
    CHECK_EQ(titles(f), std::wstring(L"Standup"));
    f = {};
    f.cleaned = false;
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff|Standup"));
    f = {};
    f.text = L"team";
    CHECK_EQ(titles(f), std::wstring(L"Standup"));  // search finds tags
    f = {};
    f.text = L"budget";
    CHECK_EQ(titles(f), std::wstring(L"Client kickoff"));  // and transcripts

    f = {};
    f.text = L"x";
    CHECK(!f.HasConstraints());  // search text alone isn't a filter chip
    f.minRating = 2;
    f.tags = {L"Client"};
    f.sources = {AudioSource::Recorder};
    const auto chips = f.Chips();
    CHECK_EQ(chips.size(), 3u);
    if (chips.size() == 3) {
        CHECK(chips[0].label == L"★★+" && chips[1].label == L"#Client" && chips[2].label == L"Voice recorder");
        AudioFilter g = f;
        chips[1].clear(g);
        CHECK(g.tags.empty() && g.minRating == 2);
    }
}

ATHER_TEST(audio_library_sorting) {
    const double t = 1764927660;
    const std::vector<Meeting> all{Rec(L"b", t, 30, {}, 2), Rec(L"A", t - 60, 90, {}, 5), Rec(L"c", t - 120, 10)};
    auto order = [&](AudioSort s) {
        std::wstring o;
        for (const auto& m : audio_library::Apply(all, {}, s, t)) o += m.title;
        return o;
    };
    CHECK_EQ(order(AudioSort::Newest), std::wstring(L"bAc"));
    CHECK_EQ(order(AudioSort::Oldest), std::wstring(L"cAb"));
    CHECK_EQ(order(AudioSort::Title), std::wstring(L"Abc"));
    CHECK_EQ(order(AudioSort::Longest), std::wstring(L"Abc"));
    CHECK_EQ(order(AudioSort::Shortest), std::wstring(L"cbA"));
    CHECK_EQ(order(AudioSort::Rating), std::wstring(L"Abc"));
    CHECK(audio_library::NaturalLess(L"Call 2", L"Call 10") && !audio_library::NaturalLess(L"call 10", L"Call 2"));
    for (int i = 0; i < kAudioSorts; ++i) CHECK(AudioSortFromKey(AudioSortKey((AudioSort)i)) == (AudioSort)i);
    CHECK(AudioSortFromKey(L"nonsense") == AudioSort::Newest);
}

ATHER_TEST(audio_library_tags_and_rename_templates) {
    CHECK((audio_library::ParseTags(L" client, #Pricing ,, CLIENT, q1 ") == std::vector<std::wstring>{L"client", L"Pricing", L"q1"}));
    const auto tags = audio_library::AllTags({Rec(L"1", 0, 1, {L"Client", L"q1"}), Rec(L"2", 0, 1, {L"client"}), Rec(L"3", 0, 1, {L"Q1", L"x"})});
    CHECK_EQ(tags.size(), 3u);
    if (tags.size() == 3) {
        // One tag per spelling, the first spelling shown, most used first.
        CHECK(tags[0].first == L"Client" && tags[1].first == L"q1" && tags[2].first == L"x");
        CHECK(tags[0].second == 2 && tags[1].second == 2 && tags[2].second == 1);
    }
    Meeting m = Rec(L"Call", 0, 3900);
    ParseIsoDate("2026-12-05T10:00:00Z", &m.created);
    CHECK_EQ(audio_library::Renamed(L"{n} {name} {length}", m, 3, 12), std::wstring(L"03 Call 1h 05m"));
    m.duration = 20;
    const std::wstring r = audio_library::Renamed(L"{date} · {length}", m, 1, 1);
    CHECK(r.size() > 5 && r.substr(r.size() - 5) == L" · 1m");
    CHECK_EQ(audio_library::Renamed(L"  {name}  ", m, 1, 1), std::wstring(L"Call"));
}

// Ctrl-click adds, Shift-click selects the run, a plain click starts over; batch actions go to the selection in list order.
ATHER_TEST(audio_library_multi_selection) {
    std::vector<Meeting> list;
    for (int i = 0; i < 4; ++i) list.push_back(Rec(L"Select " + std::to_wstring(i), 1000.0 - i));
    AudioPicker p;
    CHECK(p.Targets(list).empty());
    p.Pick(list, list[0].id, false, false);
    p.Pick(list, list[2].id, false, true);
    CHECK((p.picked == std::set<std::wstring>{list[0].id, list[1].id, list[2].id}));
    p.Pick(list, list[1].id, true, false);
    CHECK((p.Targets(list) == std::vector<std::wstring>{list[0].id, list[2].id}));
    p.Pick(list, list[3].id, false, false);
    CHECK((p.picked == std::set<std::wstring>{list[3].id}) && p.open == list[3].id);
    p.Pick(list, list[3].id, true, false);  // removing the last keeps the open one
    CHECK((p.picked == std::set<std::wstring>{list[3].id}));
    p.picked.clear();
    CHECK((p.Targets(list) == std::vector<std::wstring>{list[3].id}));
}

}  // namespace ather
