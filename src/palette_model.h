#pragma once
// The command palette's logic, apart from how it is drawn (LauncherTests.swift / Launcher.swift on the Mac): which
// rows show for a tab or a search, the pinned rows, dimmed tabs and the tab it opens on. Pure C++: no Windows
// headers, so it is tested on its own.
#include <set>
#include <string>
#include <vector>

namespace ather {

struct PaletteItem {
    int id = 0;
    std::wstring title;
    std::wstring hint;      // right-aligned pill: hotkey, On/Off, a date…
    std::wstring keywords;  // space-separated extra search terms
    wchar_t icon = 0;       // Segoe Fluent Icons glyph
    // Tabbed palettes only (the main one). `key` names the item for the recently-run list: a command's settings key
    // ("CaptureRegion") or "recent:<file name>" for a recent capture, so every row has its own.
    std::wstring key;
    int tab = -1;         // index into the tab titles; -1: on no tab, found by searching
    bool pinned = false;  // on top of every tab (Stop while recording, …)
};

struct PaletteMatch {
    int item = -1;         // index into the items; -1: the "create" row
    int score = 0;
    std::vector<int> pos;  // matched character positions in the title, for highlighting
};

// The palette's tabs (Area in Launcher.swift). `App` has no tab: settings, updates, quit… are found by searching.
enum class Area { Recent, Capture, Record, Audio, Prompts, App };
inline constexpr int kAreaTabs = 5;
inline constexpr int kRecentCommands = 6;  // how many recently run commands the Recent tab lists
inline constexpr int kRecentFiles = 5;     // newest captures on the Recent tab
inline constexpr int kRecentMeetings = 3;  // newest meetings on the Recent tab
const wchar_t* AreaTitle(Area a);
std::vector<std::wstring> AreaTabTitles();  // Recent · Capture · Record · Audio · Prompts & AI
inline int AreaTab(Area a) { return a == Area::App ? -1 : (int)a; }

// What is running right now, for the pinned rows.
struct LauncherContext {
    bool recording = false;     // screen or GIF recording
    bool meeting = false;       // meeting audio recording
    bool neoRecording = false;  // recording on the Neo itself (never background collecting: it runs all the time)
};
enum class Liveness { Normal, Pinned, Hidden };

struct PaletteModel {
    std::vector<PaletteItem> items;
    std::vector<std::wstring> tabs;  // empty: an untabbed palette (pickers), items in the order given
    std::vector<std::wstring> mru;   // keys, most recently run first
    int recentTab = -1;              // the tab that lists recently run items above the items placed on it

    // The tab of the last thing run, else the first tab that isn't Recent.
    int OpenTab() const;
    // The rows for a query on a tab: pinned first, then the tab's items; a search spans every item.
    std::vector<PaletteMatch> Rows(const std::wstring& query, int tab) const;
    // Tabs with nothing matching the search (none when not searching).
    std::set<int> Dimmed(const std::wstring& query) const;

    static std::vector<std::wstring> Words(const std::wstring& query);
    // Higher is better; -1 when a word matches nothing. Each word: fuzzy in the title (start of words and runs
    // score more), or a word prefix of the keywords, hint or tab name. Recently run items get a small boost.
    int Score(const PaletteItem& item, const std::vector<std::wstring>& words, std::vector<int>* pos = nullptr) const;
    // The recently run list after running `key`: moved to the front, at most 12.
    static std::vector<std::wstring> Ran(const std::wstring& key, const std::vector<std::wstring>& mru);

private:
    std::vector<int> RecentRows(int limit) const;
    int MruIndex(const std::wstring& key) const;
};

// Fuzzy match of `q` in `t`: score (-1 if some character is missing) and matched positions.
int FuzzyScore(const std::wstring& q, const std::wstring& t, std::vector<int>* pos);

}  // namespace ather
