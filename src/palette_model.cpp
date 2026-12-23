#include "palette_model.h"

#include <algorithm>
#include <climits>
#include <cwctype>

namespace ather {

const wchar_t* AreaTitle(Area a) {
    switch (a) {
        case Area::Recent: return L"Recent";
        case Area::Capture: return L"Capture";
        case Area::Record: return L"Record";
        case Area::Audio: return L"Audio";
        case Area::Prompts: return L"Prompts & AI";
        case Area::App: return L"App";
    }
    return L"";
}

std::vector<std::wstring> AreaTabTitles() {
    std::vector<std::wstring> t;
    for (int i = 0; i < kAreaTabs; ++i) t.push_back(AreaTitle((Area)i));
    return t;
}

namespace {

bool IsWordStart(const std::wstring& t, size_t i) {
    if (i == 0) return true;
    const wchar_t p = t[i - 1];
    return !iswalnum(p) || (iswlower(p) && iswupper(t[i]));
}

int FuzzyPass(const std::wstring& q, const std::wstring& t, std::vector<int>* pos, bool smart) {
    if (pos) pos->clear();
    int score = 0, prev = -2;
    size_t ti = 0;
    for (wchar_t qc0 : q) {
        const wchar_t qc = (wchar_t)towlower(qc0);
        size_t found = std::wstring::npos;
        if (smart) {
            // Prefer continuing a run, then the start of a word, then any occurrence.
            if (ti < t.size() && (int)ti == prev + 1 && (wchar_t)towlower(t[ti]) == qc) found = ti;
            for (size_t i = ti; found == std::wstring::npos && i < t.size(); ++i)
                if ((wchar_t)towlower(t[i]) == qc && IsWordStart(t, i)) found = i;
        }
        for (size_t i = ti; found == std::wstring::npos && i < t.size(); ++i)
            if ((wchar_t)towlower(t[i]) == qc) found = i;
        if (found == std::wstring::npos) return -1;
        score += 1;
        if ((int)found == prev + 1) score += 6;
        if (IsWordStart(t, found)) score += 8;
        if (found == 0) score += 4;
        score -= std::min<int>((int)(found - ti), 4);
        prev = (int)found;
        ti = found + 1;
        if (pos) pos->push_back((int)found);
    }
    return score;
}

// Keywords, hints and tab names only match as word prefixes, so they don't make everything match everything.
bool PrefixOfAWord(const std::wstring& q, const std::wstring& text) {
    for (size_t i = 0; i < text.size(); ++i) {
        if (i > 0 && iswalnum(text[i - 1])) continue;
        size_t k = 0;
        while (k < q.size() && i + k < text.size() && towlower(text[i + k]) == towlower(q[k])) ++k;
        if (k == q.size()) return true;
    }
    return false;
}

}  // namespace

int FuzzyScore(const std::wstring& q, const std::wstring& t, std::vector<int>* pos) {
    const int s = FuzzyPass(q, t, pos, true);
    return s >= 0 ? s : FuzzyPass(q, t, pos, false);
}

std::vector<std::wstring> PaletteModel::Words(const std::wstring& query) {
    std::vector<std::wstring> words;
    std::wstring w;
    for (wchar_t c : query) {
        if (iswspace(c)) {
            if (!w.empty()) words.push_back(std::move(w));
            w.clear();
        } else {
            w += (wchar_t)towlower(c);
        }
    }
    if (!w.empty()) words.push_back(std::move(w));
    return words;
}

int PaletteModel::MruIndex(const std::wstring& key) const {
    if (key.empty()) return -1;
    auto it = std::find(mru.begin(), mru.end(), key);
    return it == mru.end() ? -1 : (int)(it - mru.begin());
}

int PaletteModel::Score(const PaletteItem& item, const std::vector<std::wstring>& words, std::vector<int>* pos) const {
    const std::wstring area = item.tab >= 0 && item.tab < (int)tabs.size() ? tabs[item.tab] : L"";
    if (pos) pos->clear();
    int total = 0;
    for (const auto& w : words) {
        std::vector<int> p;
        int s = FuzzyScore(w, item.title, &p);
        if (s < 0) p.clear();
        if (PrefixOfAWord(w, item.keywords) || PrefixOfAWord(w, item.hint) || PrefixOfAWord(w, area))
            s = std::max(s, 6 + (int)w.size() * 3);
        if (s < 0) return -1;
        total += s;
        if (pos) pos->insert(pos->end(), p.begin(), p.end());
    }
    if (const int i = MruIndex(item.key); i >= 0) total += std::max(0, 12 - i);
    if (pos) {
        std::sort(pos->begin(), pos->end());
        pos->erase(std::unique(pos->begin(), pos->end()), pos->end());
    }
    return total;
}

std::vector<int> PaletteModel::RecentRows(int limit) const {
    std::vector<int> rows;
    for (const auto& key : mru) {
        if ((int)rows.size() >= limit) break;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].key == key) {
                if (!items[i].pinned && items[i].tab != recentTab) rows.push_back(i);
                break;  // vanished commands are skipped; a key appears once
            }
    }
    for (int i = 0; i < (int)items.size(); ++i)
        if (!items[i].pinned && items[i].tab == recentTab && recentTab >= 0) rows.push_back(i);
    return rows;
}

int PaletteModel::OpenTab() const {
    if (tabs.empty()) return 0;
    for (const auto& key : mru)
        for (const auto& it : items)
            if (it.key == key && it.tab >= 0 && it.tab < (int)tabs.size()) return it.tab;
    for (int t = 0; t < (int)tabs.size(); ++t)
        if (t != recentTab) return t;
    return 0;
}

std::vector<PaletteMatch> PaletteModel::Rows(const std::wstring& query, int tab) const {
    std::vector<PaletteMatch> out;
    const auto words = Words(query);
    if (words.empty()) {
        if (tabs.empty()) {  // no tabs: the old behaviour, items in their order, most recently run first
            for (int i = 0; i < (int)items.size(); ++i) out.push_back({i, 0, {}});
            std::stable_sort(out.begin(), out.end(), [&](const PaletteMatch& a, const PaletteMatch& b) {
                const int ia = MruIndex(items[a.item].key), ib = MruIndex(items[b.item].key);
                return (ia < 0 ? INT_MAX : ia) < (ib < 0 ? INT_MAX : ib);
            });
            return out;
        }
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].pinned) out.push_back({i, 0, {}});
        if (tab == recentTab) {
            for (int i : RecentRows(kRecentCommands)) out.push_back({i, 0, {}});
        } else {
            for (int i = 0; i < (int)items.size(); ++i)
                if (!items[i].pinned && items[i].tab == tab) out.push_back({i, 0, {}});
        }
        return out;
    }
    for (int i = 0; i < (int)items.size(); ++i) {
        PaletteMatch m{i, 0, {}};
        m.score = Score(items[i], words, &m.pos);
        if (m.score >= 0) out.push_back(std::move(m));
    }
    // Stable for equal scores: the items keep their own order.
    std::stable_sort(out.begin(), out.end(), [&](const PaletteMatch& a, const PaletteMatch& b) {
        if (items[a.item].pinned != items[b.item].pinned) return items[a.item].pinned;
        return a.score > b.score;
    });
    return out;
}

std::set<int> PaletteModel::Dimmed(const std::wstring& query) const {
    const auto words = Words(query);
    if (words.empty() || tabs.empty()) return {};
    std::set<int> lit;
    for (const auto& it : items)
        if (!it.pinned && it.tab >= 0 && Score(it, words) >= 0) lit.insert(it.tab);
    if (recentTab >= 0)
        for (int i : RecentRows(kRecentCommands))
            if (Score(items[i], words) >= 0) lit.insert(recentTab);
    std::set<int> dim;
    for (int t = 0; t < (int)tabs.size(); ++t)
        if (!lit.count(t)) dim.insert(t);
    return dim;
}

std::vector<std::wstring> PaletteModel::Ran(const std::wstring& key, const std::vector<std::wstring>& mru) {
    std::vector<std::wstring> out{key};
    for (const auto& k : mru)
        if (k != key && out.size() < 12) out.push_back(k);
    return out;
}

}  // namespace ather

// ---- tests (LauncherTests.swift: the parts that don't need the app's commands; those are in main.cpp) ----

#include "selftest.h"

namespace ather {
namespace {
PaletteItem Item(const wchar_t* key, const wchar_t* title, int tab, bool pinned = false) {
    PaletteItem p;
    p.key = key;
    p.title = title;
    p.tab = tab;
    p.pinned = pinned;
    return p;
}
std::vector<std::wstring> Keys(const PaletteModel& m, const std::vector<PaletteMatch>& rows) {
    std::vector<std::wstring> k;
    for (const auto& r : rows) k.push_back(m.items[r.item].key);
    return k;
}
}  // namespace

ATHER_TEST(palette_without_tabs_keeps_most_recent_first) {
    PaletteModel m;
    m.items = {Item(L"a", L"Alpha", -1), Item(L"b", L"Beta", -1), Item(L"c", L"Gamma", -1)};
    m.mru = {L"c"};
    CHECK((Keys(m, m.Rows(L"", 0)) == std::vector<std::wstring>{L"c", L"a", L"b"}));
    CHECK(m.Dimmed(L"").empty());
    m.mru.clear();  // pickers pass their items already in order
    CHECK((Keys(m, m.Rows(L"", 0)) == std::vector<std::wstring>{L"a", L"b", L"c"}));
    CHECK_EQ(m.OpenTab(), 0);
}

ATHER_TEST(palette_ran_moves_to_front_and_keeps_twelve) {
    std::vector<std::wstring> mru;
    for (int i = 0; i < 12; ++i) mru.push_back(L"x" + std::to_wstring(i));
    const auto after = PaletteModel::Ran(L"x5", mru);
    CHECK(after.front() == L"x5");
    CHECK_EQ(after.size(), 12u);
    CHECK(PaletteModel::Ran(L"new", mru).back() == L"x10");
}

ATHER_TEST(palette_tabs_pinned_recent_and_search) {
    CHECK((AreaTabTitles() == std::vector<std::wstring>{L"Recent", L"Capture", L"Record", L"Audio", L"Prompts & AI"}));
    CHECK_EQ(AreaTab(Area::App), -1);
    const int rec = AreaTab(Area::Recent), cap = AreaTab(Area::Capture), aud = AreaTab(Area::Audio);
    PaletteModel m;
    m.tabs = AreaTabTitles();
    m.recentTab = rec;
    m.items = {Item(L"stop", L"Stop recording", AreaTab(Area::Record), true), Item(L"region", L"Capture region", cap),
               Item(L"ocr", L"Capture text (OCR)", cap), Item(L"meetings", L"Meetings", aud),
               Item(L"settings", L"Settings", -1), Item(L"recent:a.png", L"a.png", rec), Item(L"recent:b.mp4", L"b.mp4", rec)};
    // Pinned on top of every tab, once.
    for (int t = 0; t < kAreaTabs; ++t) {
        const auto k = Keys(m, m.Rows(L"", t));
        CHECK(!k.empty() && k[0] == L"stop" && std::count(k.begin(), k.end(), L"stop") == 1);
    }
    CHECK((Keys(m, m.Rows(L"", cap)) == std::vector<std::wstring>{L"stop", L"region", L"ocr"}));
    // Recent: commands in the order run (search-only ones included, vanished ones skipped), then the files.
    m.mru = {L"meetings", L"gone", L"settings", L"ocr"};
    CHECK((Keys(m, m.Rows(L"", rec)) ==
           std::vector<std::wstring>{L"stop", L"meetings", L"settings", L"ocr", L"recent:a.png", L"recent:b.mp4"}));
    // A search spans every tab, the search-only items included, pinned first; tabs with no match fade.
    m.mru.clear();
    CHECK(Keys(m, m.Rows(L"settings", cap)) == std::vector<std::wstring>{L"settings"});
    CHECK((m.Dimmed(L"settings") == std::set<int>{0, 1, 2, 3, 4}));
    CHECK((m.Dimmed(L"meet") == std::set<int>{rec, cap, AreaTab(Area::Record), AreaTab(Area::Prompts)}));
    CHECK(Keys(m, m.Rows(L"recording", cap)).front() == L"stop");
    // The tab's name is searchable.
    const auto k = Keys(m, m.Rows(L"audio meet", rec));
    CHECK(k.size() == 1 && k[0] == L"meetings");
    // Recent lights when a recently run command matches.
    m.mru = {L"ocr"};
    CHECK(!m.Dimmed(L"ocr").count(rec));
    CHECK(m.Dimmed(L"meet").count(rec));
}

ATHER_TEST(palette_opens_on_the_tab_of_the_last_command) {
    PaletteModel m;
    m.tabs = AreaTabTitles();
    m.recentTab = AreaTab(Area::Recent);
    m.items = {Item(L"region", L"Capture region", AreaTab(Area::Capture)), Item(L"gif", L"Record GIF", AreaTab(Area::Record)),
               Item(L"settings", L"Settings", -1), Item(L"recent:a.png", L"a.png", AreaTab(Area::Recent))};
    CHECK_EQ(m.OpenTab(), AreaTab(Area::Capture));  // first launch: Capture, never an empty Recent
    m.mru = {L"settings", L"gif"};                   // a search-only command doesn't choose
    CHECK_EQ(m.OpenTab(), AreaTab(Area::Record));
    m.mru = {L"recent:a.png"};
    CHECK_EQ(m.OpenTab(), AreaTab(Area::Recent));
}

}  // namespace ather
