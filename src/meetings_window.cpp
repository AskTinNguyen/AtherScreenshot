#include "meetings_window.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>

#include "meeting_audio.h"
#include "meeting_store.h"
#include "meeting_transcribe.h"
#include "meetings_model.h"
#include "output.h"
#include "palette.h"
#include "selftest.h"
#include "toast.h"
#include "videoio.h"

#pragma comment(lib, "dwmapi")

namespace ather {
namespace {

constexpr wchar_t kClass[] = L"AtherScreenshotMeetings";
constexpr UINT WM_PLAYER = WM_APP + 41, WM_STORE = WM_APP + 42;
constexpr int kSearchId = 101, kNotesId = 102;
constexpr UINT_PTR kTickTimer = 1, kNotesTimer = 2, kBusyTimer = 3;
constexpr COLORREF kCutText = RGB(98, 98, 92), kDim = RGB(70, 70, 66);

// DIP sizes.
constexpr int kSidebar = 280, kRowH = 58, kHeaderH = 84, kWaveH = 84, kTransportH = 48, kTabsH = 38, kToolbarH = 40, kStatusH = 28,
              kPad = 22;

MeetingsWindowHost g_host;

enum class Hit {
    None, Row, OpenAudio, Record, Title, Export, More, Wave, Back, Play, Forward, PlayEdit, Trim, TabTranscript, TabNotes, CleanUp, Cut,
    Undo, Redo, Word, LineHead, Transcribe
};

struct Hot {
    RECT r;
    Hit hit;
    int index;
};

struct Box {
    RECT r;  // content coordinates (y from the top of the transcript)
    int word;
};

struct Head {
    RECT r;
    int line;
};

void Worker(std::function<void()> fn) {
    std::thread([fn = std::move(fn)] {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        fn();
        if (SUCCEEDED(hr)) CoUninitialize();
    }).detach();
}

class Win {
public:
    HWND hwnd = nullptr, search = nullptr, notes = nullptr;
    WNDPROC editProc = nullptr;
    HBRUSH raisedBrush = nullptr, bgBrush = nullptr;
    float s = 1;
    HFONT fUi = nullptr, fSmall = nullptr, fBold = nullptr, fTitle = nullptr, fIcon = nullptr, fHead = nullptr, fBig = nullptr;
    bool snapshot = false;

    MeetingsEditor ed;
    std::vector<Meeting> list;
    std::wstring selected, query;
    int listScroll = 0, textScroll = 0;
    MeetingsTab tab = MeetingsTab::Transcript;
    std::unique_ptr<VideoPlayer> player;
    std::wstring playerPath;
    bool playing = false, skipCuts = true, follow = true;
    double time = 0;
    std::vector<float> peaks;
    int peaksGen = 0;
    std::wstring working;
    std::vector<Hot> hots;
    std::vector<Box> boxes;
    std::vector<Head> heads;
    int contentH = 0, layoutW = -1;
    bool layoutDirty = true, dragging = false, settingNotes = false;
    int listener = 0;
    RECT content{}, wave{};

    int S(int v) const { return Px(s, v); }

    void Fonts() {
        for (HFONT f : {fUi, fSmall, fBold, fTitle, fIcon, fHead, fBig})
            if (f) DeleteObject(f);
        fUi = MakeFont(S(14));
        fSmall = MakeFont(S(12));
        fBold = MakeFont(S(13), FW_SEMIBOLD);
        fTitle = MakeFont(S(20), FW_SEMIBOLD);
        fIcon = MakeFont(S(15), FW_NORMAL, L"Segoe Fluent Icons");
        fHead = MakeFont(S(12), FW_SEMIBOLD);
        fBig = MakeFont(S(15), FW_SEMIBOLD);
        if (search) SendMessageW(search, WM_SETFONT, (WPARAM)fUi, TRUE);
        if (notes) SendMessageW(notes, WM_SETFONT, (WPARAM)fUi, TRUE);
        layoutDirty = true;
    }

    void FreeFonts() {
        for (HFONT f : {fUi, fSmall, fBold, fTitle, fIcon, fHead, fBig})
            if (f) DeleteObject(f);
        fUi = fSmall = fBold = fTitle = fIcon = fHead = fBig = nullptr;
    }

    const Meeting* Open() const { return ed.Current() ? &*ed.Current() : nullptr; }
    bool Busy() const { return Open() && MeetingTranscribing(Open()->id); }

    void Invalidate() {
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
    }

    // ---------- the list ----------

    void RecomputeList() {
        auto& store = MeetingStore::Shared();
        list = TrimText(query).empty() ? store.All() : store.Search(query);
    }

    void Select(const std::wstring& id) {
        StopPlayer();
        selected = id;
        ed.Load(id.empty() ? std::nullopt : MeetingStore::Shared().Find(id));
        if (!ed.Open()) selected.clear();
        time = 0;
        textScroll = 0;
        ed.status.clear();
        peaks.clear();
        layoutDirty = true;
        SetNotesText();
        OpenPlayer();
        ScrollListTo(selected);
        Invalidate();
    }

    void ScrollListTo(const std::wstring& id) {
        if (!hwnd) return;
        RECT rc;
        GetClientRect(hwnd, &rc);
        const int top = S(96), h = RectH(rc) - top;
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].id == id) {
                const int y = (int)i * S(kRowH);
                if (y < listScroll) listScroll = y;
                if (y + S(kRowH) > listScroll + h) listScroll = y + S(kRowH) - h;
            }
    }

    void StoreChanged() {
        RecomputeList();
        auto m = selected.empty() ? std::nullopt : MeetingStore::Shared().Find(selected);
        if (!m) {
            Select(list.empty() ? std::wstring() : list.front().id);
            return;
        }
        const size_t before = ed.Words().size();
        ed.Refresh(*m);
        if (ed.Words().size() != before) layoutDirty = true;
        layoutDirty = true;  // a speaker renamed, a transcript arrived
        if (!playing && PlayablePath(*m) != playerPath) OpenPlayer();
        Invalidate();
    }

    // ---------- playback ----------

    void OpenPlayer() {
        player.reset();
        playerPath.clear();
        playing = false;
        const Meeting* m = Open();
        if (!m || snapshot) return;
        const std::wstring path = PlayablePath(*m);
        if (!FileExists(path)) return;
        player = VideoPlayer::Open(path, hwnd, WM_PLAYER, nullptr);
        playerPath = path;
        if (player) player->SetRate(1);
        // The waveform, drawn when it's read (a slower, older read never wins).
        const int gen = ++peaksGen;
        Worker([path, gen] {
            std::vector<float> read;
            double secs = 0;
            if (!FilePeaks(path, 1200, &read, &secs)) return;
            RunOnUi([gen, read]() mutable {
                Win* w = Instance();
                if (w && w->peaksGen == gen) {
                    w->peaks = std::move(read);
                    w->Invalidate();
                }
            });
        });
    }

    void StopPlayer() {
        if (player && playing) player->Pause();
        playing = false;
        if (hwnd) KillTimer(hwnd, kTickTimer);
    }

    double Duration() const { return Open() ? Open()->duration : 0; }

    void Seek(double t) {
        const double d = Duration();
        time = std::max(0.0, d > 0 ? std::min(t, d) : t);
        if (player) player->Seek(time);
        Invalidate();
    }

    void TogglePlay() {
        if (!player) {
            ed.status = Open() ? L"There's no audio to play yet." : L"";
            Invalidate();
            return;
        }
        if (playing) {
            StopPlayer();
            Invalidate();
            return;
        }
        if (time >= Duration() - 0.05) Seek(0);
        if (skipCuts)
            if (auto end = ed.SkipCut(time)) Seek(*end);
        player->Play();
        playing = true;
        SetTimer(hwnd, kTickTimer, 33, nullptr);
        Invalidate();
    }

    void Tick() {
        if (!player || !playing) return;
        const double t = player->Now();
        if (skipCuts)
            if (auto end = ed.SkipCut(t)) {
                if (*end >= Duration() - 0.01) {
                    StopPlayer();
                    time = Duration();
                } else {
                    player->Seek(*end);
                    time = *end;
                }
                Invalidate();
                return;
            }
        time = t;
        if (!player->Playing() || player->Failed()) StopPlayer();
        if (follow) FollowPlayhead();
        Invalidate();
    }

    void FollowPlayhead() {
        const auto& words = ed.Words();
        for (const auto& b : boxes) {
            if (b.word >= (int)words.size() || !ed.IsCurrent(words[b.word], time, true)) continue;
            const int h = RectH(content);
            if (b.r.top < textScroll + S(10) || b.r.bottom > textScroll + h - S(10)) textScroll = std::max(0, std::min((int)b.r.top - h / 3, contentH - h));
            return;
        }
    }

    // ---------- notes ----------

    void SetNotesText() {
        if (!notes) return;
        settingNotes = true;
        const std::wstring t = Open() ? Open()->notes : L"";
        std::wstring crlf;
        for (wchar_t c : t) {
            if (c == L'\n') crlf += L'\r';
            if (c != L'\r') crlf += c;
        }
        SetWindowTextW(notes, crlf.c_str());
        settingNotes = false;
    }

    void NotesTyped() {
        if (settingNotes || !notes) return;
        const int n = GetWindowTextLengthW(notes);
        std::wstring t((size_t)n + 1, L'\0');
        GetWindowTextW(notes, t.data(), n + 1);
        t.resize((size_t)n);
        t.erase(std::remove(t.begin(), t.end(), L'\r'), t.end());
        ed.SetNotes(t);
        SetTimer(hwnd, kNotesTimer, 600, nullptr);
    }

    // ---------- actions ----------

    void SetWorking(const std::wstring& w) {
        working = w;
        Invalidate();
    }

    void Rename() {
        const Meeting* m = Open();
        if (!m) return;
        const std::wstring id = m->id;
        ShowTextPrompt(L"Rename  ·  Enter renames, Esc keeps the current name", m->title,
                       [id](std::wstring t) { MeetingStore::Shared().Rename(id, t); });
    }

    void RenameSpeaker(Speaker sp) {
        const Meeting* m = Open();
        if (!m) return;
        const std::wstring id = m->id;
        const std::wstring msg = L"Name for “" + m->Name(sp) + L"”  ·  " +
                                 (sp == Speaker::Me ? L"shown for what the microphone recorded" : L"shown for what the system audio recorded (everyone else)");
        ShowTextPrompt(msg, m->Name(sp), [id, sp](std::wstring t) {
            MeetingStore::Shared().Update(id, [&](Meeting& x) { x.names[std::wstring(sp == Speaker::Me ? L"me" : L"others")] = TrimText(t); });
        });
    }

    void Reveal(const Meeting& m) { RevealInExplorer({FileExists(m.AudioPath()) ? m.AudioPath() : m.folder}); }

    bool ConfirmDelete(const Meeting& m) {
        const std::wstring head = L"Move “" + m.title + L"” to the Recycle Bin?";
        TASKDIALOG_BUTTON buttons[] = {{IDYES, L"Move to Recycle Bin"}, {IDNO, L"Cancel"}};
        TASKDIALOGCONFIG c{sizeof(c)};
        c.hwndParent = hwnd;
        c.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
        c.pszWindowTitle = L"Meetings";
        c.pszMainInstruction = head.c_str();
        c.pszContent = L"Its audio, transcript and notes go to the Recycle Bin, where you can put them back.";
        c.cButtons = 2;
        c.pButtons = buttons;
        c.nDefaultButton = IDNO;
        int pressed = IDNO;
        return SUCCEEDED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr)) && pressed == IDYES;
    }

    void Delete(const std::wstring& id) {
        auto m = MeetingStore::Shared().Find(id);
        if (!m || !ConfirmDelete(*m)) return;
        if (id == selected) {
            ed.FlushNotes();
            StopPlayer();
            player.reset();  // let go of the file
            playerPath.clear();
        }
        if (!MeetingStore::Shared().Delete(id)) {
            ed.status = L"Couldn't move it to the Recycle Bin: it's in use (still being saved or transcribed).";
            if (id == selected) OpenPlayer();
        }
        Invalidate();
    }

    void CopyTranscript() {
        const Meeting* m = Open();
        if (!m) return;
        CopyTextToClipboard(hwnd, ExportMarkdown(*m, !m->cuts.empty()));
        ed.status = L"Copied the transcript as Markdown";
        Invalidate();
    }

    void ExportTranscript(MeetingExportKind k, bool edited) {
        const Meeting* m = Open();
        if (!m) return;
        std::wstring name = SanitizeFileName(m->title) + (edited ? L" (edited)" : L"") + L"." + ExportExtension(k);
        std::vector<wchar_t> buf(MAX_PATH * 4, L'\0');
        std::copy(name.begin(), name.end(), buf.begin());
        const std::wstring filter = std::wstring(ExportTitle(k)) + L'\0' + L"*." + ExportExtension(k) + L'\0';
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter.c_str();
        ofn.lpstrFile = buf.data();
        ofn.nMaxFile = (DWORD)buf.size();
        ofn.lpstrInitialDir = m->folder.c_str();
        ofn.lpstrDefExt = ExportExtension(k);
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&ofn)) return;
        const std::wstring path = buf.data();
        ed.status = MeetingStore::Export(*m, k, edited, path) ? L"Saved " + FileNameOf(path) : L"Couldn't save " + FileNameOf(path);
        Invalidate();
    }

    void ExportAudio() {
        const Meeting* m0 = Open();
        if (!m0 || !working.empty()) return;
        const Meeting m = *m0;
        std::vector<std::pair<double, double>> spans;
        for (const auto& k : meeting_edit::Kept(m.duration, meeting_edit::Merged(m.cuts))) spans.push_back({k.start, k.end});
        SetWorking(L"Exporting…");
        const std::wstring src = PlayablePath(m), out = m.EditedAudioPath();
        MeetingStore::UseFolder(m.id, true);
        Worker([m, src, out, spans] {
            std::wstring err;
            const bool ok = ExportSpans(src, spans, out, &err);
            MeetingStore::UseFolder(m.id, false);
            RunOnUi([m, ok, err] {
                Win* w = Instance();
                const Meeting latest = MeetingStore::Shared().Find(m.id).value_or(m);
                if (ok) MeetingStore::Export(latest, MeetingExportKind::Markdown, true, latest.Path(L"edited.md"));
                if (!w) return;
                w->working.clear();
                w->ed.status = ok ? L"Saved edited.m4a (" + meeting_format::Clock(meeting_edit::EditedDuration(m)) + L")" : L"Export failed: " + err;
                if (ok) RevealInExplorer({latest.EditedAudioPath()});
                w->Invalidate();
            });
        });
    }

    void CleanUp(bool fillers, bool repeats, bool pauses) {
        const Meeting* m = Open();
        if (!m || !working.empty()) return;
        if (!pauses) {
            ed.CleanUp(fillers, repeats, false, {});
            Invalidate();
            return;
        }
        SetWorking(L"Cleaning up…");
        const std::wstring id = m->id, path = PlayablePath(*m);
        Worker([id, path, fillers, repeats] {
            std::vector<float> levels;
            FileRms(path, 0.02, &levels);
            RunOnUi([id, fillers, repeats, levels] {
                Win* w = Instance();
                if (!w) return;
                w->working.clear();
                if (w->selected == id) w->ed.CleanUp(fillers, repeats, true, levels);  // not another meeting's levels
                w->Invalidate();
            });
        });
    }

    void TranscribeAgain(const std::wstring& language = {}) {
        const Meeting* m = Open();
        if (!m || Busy()) return;
        TranscribeMeeting(m->id, language);
        Invalidate();
    }

    static Win* Instance();

    // ---------- menus ----------

    int PopupAt(HMENU menu, const RECT& under) {
        POINT p{under.left, under.bottom + S(4)};
        ClientToScreen(hwnd, &p);
        const int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        return id;
    }

    void ExportMenu(const RECT& r) {
        const Meeting* m = Open();
        if (!m) return;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING | (FileExists(PlayablePath(*m)) && working.empty() ? 0 : MF_GRAYED), 10, L"Edited audio (.m4a)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        const MeetingExportKind kinds[] = {MeetingExportKind::Markdown, MeetingExportKind::Text, MeetingExportKind::Srt, MeetingExportKind::Json};
        for (int i = 0; i < 4; ++i) AppendMenuW(menu, MF_STRING, 20 + i, (std::wstring(L"Edited transcript: ") + ExportTitle(kinds[i])).c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 3; ++i) AppendMenuW(menu, MF_STRING, 30 + i, (std::wstring(L"Full transcript: ") + ExportTitle(kinds[i])).c_str());
        const int id = PopupAt(menu, r);
        if (id == 10) ExportAudio();
        if (id >= 20 && id < 24) ExportTranscript(kinds[id - 20], true);
        if (id >= 30 && id < 33) ExportTranscript(kinds[id - 30], false);
    }

    void MoreMenu(const RECT& r) {
        const Meeting* m = Open();
        if (!m) return;
        const bool busy = Busy();
        HMENU menu = CreatePopupMenu(), langs = CreatePopupMenu(), names = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Show in File Explorer");
        AppendMenuW(menu, MF_STRING | (m->lines.empty() ? MF_GRAYED : 0), 2, L"Copy transcript (Markdown)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (busy ? MF_GRAYED : 0), 3, L"Transcribe again");
        const auto& languages = MeetingLanguages();
        for (size_t i = 0; i < languages.size(); ++i)
            if (!languages[i].first.empty()) AppendMenuW(langs, MF_STRING, 100 + (UINT_PTR)i, languages[i].second.c_str());
        AppendMenuW(menu, MF_POPUP | (busy ? MF_GRAYED : 0), (UINT_PTR)langs, L"Transcribe again in");
        const auto tracks = m->Tracks();
        for (size_t i = 0; i < tracks.size(); ++i)
            AppendMenuW(names, MF_STRING, 200 + (UINT_PTR)i, (L"Rename “" + m->Name(tracks[i]) + L"”…").c_str());
        AppendMenuW(menu, MF_POPUP | (tracks.empty() ? MF_GRAYED : 0), (UINT_PTR)names, L"Speaker names");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 4, L"Move to Recycle Bin…");
        const std::wstring id = m->id;
        const int pick = PopupAt(menu, r);
        if (pick == 1) Reveal(*m);
        if (pick == 2) CopyTranscript();
        if (pick == 3) TranscribeAgain();
        if (pick >= 100 && pick < 100 + (int)languages.size()) TranscribeAgain(languages[(size_t)pick - 100].first);
        if (pick >= 200 && pick < 200 + (int)tracks.size()) RenameSpeaker(tracks[(size_t)pick - 200]);
        if (pick == 4) Delete(id);
    }

    void TrimMenu(const RECT& r) {
        const Meeting* m = Open();
        if (!m) return;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Trim start to the playhead");
        AppendMenuW(menu, MF_STRING, 2, L"Trim end from the playhead");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (m->cuts.empty() ? MF_GRAYED : 0), 3, L"Restore everything");
        const int id = PopupAt(menu, r);
        if (id == 1) ed.TrimStart(time);
        if (id == 2) ed.TrimEnd(time);
        if (id == 3) ed.RestoreAll();
        Invalidate();
    }

    void CleanUpMenu(const RECT& r) {
        HMENU menu = CreatePopupMenu();
        const UINT busy = working.empty() ? 0 : MF_GRAYED;
        AppendMenuW(menu, MF_STRING | busy, 1, L"Remove filler words (um, uh…)");
        AppendMenuW(menu, MF_STRING | busy, 2, L"Remove repeated words (“the the”)");
        AppendMenuW(menu, MF_STRING | busy, 3, L"Shorten long pauses (over 1 s)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | busy, 4, L"All of the above");
        const int id = PopupAt(menu, r);
        if (id) CleanUp(id == 1 || id == 4, id == 2 || id == 4, id == 3 || id == 4);
    }

    void RowMenu(int i, POINT screen) {
        if (i < 0 || i >= (int)list.size()) return;
        const Meeting m = list[(size_t)i];
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Rename…");
        AppendMenuW(menu, MF_STRING, 2, L"Show in File Explorer");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 3, L"Move to Recycle Bin…");
        const int id = TrackPopupMenu(menu, TPM_RETURNCMD, screen.x, screen.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (id == 1) {
            if (m.id != selected) Select(m.id);
            Rename();
        }
        if (id == 2) Reveal(m);
        if (id == 3) Delete(m.id);
    }

    // ---------- layout of the transcript ----------

    void LayoutWords(HDC dc, int width) {
        if (!layoutDirty && width == layoutW) return;
        layoutDirty = false;
        layoutW = width;
        boxes.clear();
        heads.clear();
        const Meeting* m = Open();
        int y = S(12);
        if (m) {
            HGDIOBJ old = SelectObject(dc, fUi);
            SIZE space{};
            GetTextExtentPoint32W(dc, L" ", 1, &space);
            const int lh = S(22);
            const auto& words = ed.Words();
            for (size_t li = 0; li < m->lines.size(); ++li) {
                heads.push_back({{0, y, width, y + S(18)}, (int)li});
                y += S(22);
                int x = 0;
                const auto [a, b] = ed.WordRange((int)li);
                for (int i = a; i < b; ++i) {
                    const std::wstring& t = words[(size_t)i].word.text;
                    SIZE sz{};
                    GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
                    if (x > 0 && x + sz.cx > width) {
                        x = 0;
                        y += lh;
                    }
                    boxes.push_back({{x - S(2), y, x + sz.cx + S(2), y + lh}, i});
                    x += sz.cx + space.cx;
                }
                y += lh + S(12);
            }
            SelectObject(dc, old);
        }
        contentH = y;
    }

    int WordAt(POINT p) const {
        if (!PtInRect(&content, p)) return -1;
        const POINT c{p.x - content.left, p.y - content.top + textScroll};
        int best = -1, bestD = INT_MAX;
        for (const auto& b : boxes) {
            if (c.y < b.r.top || c.y >= b.r.bottom) continue;
            if (c.x >= b.r.left && c.x < b.r.right) return b.word;
            const int d = c.x < b.r.left ? b.r.left - c.x : c.x - b.r.right;
            if (d < bestD) bestD = d, best = b.word;
        }
        return best;
    }

    // ---------- painting ----------

    void AddHot(const RECT& r, Hit h, int i = 0) { hots.push_back({r, h, i}); }

    void Text(HDC dc, const std::wstring& t, RECT r, HFONT f, COLORREF c, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
        SelectObject(dc, f);
        SetTextColor(dc, c);
        DrawTextW(dc, t.c_str(), (int)t.size(), &r, flags | DT_NOPREFIX);
    }

    int TextW(HDC dc, const std::wstring& t, HFONT f) {
        SelectObject(dc, f);
        SIZE sz{};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        return sz.cx;
    }

    // A pill button; returns its rect. `x` is its left edge (or right edge when `fromRight`).
    RECT Button(HDC dc, int x, int y, const std::wstring& label, Hit hit, bool fromRight = false, bool enabled = true, bool accent = false,
                bool icon = false) {
        const int w = TextW(dc, label, icon ? fIcon : fBold) + S(icon ? 18 : 24), h = S(30);
        RECT r{fromRight ? x - w : x, y, fromRight ? x : x + w, y + h};
        FillRounded(dc, r, S(8), accent ? theme::kSelected : theme::kBgRaised, accent ? RGB(120, 150, 20) : theme::kBorder);
        Text(dc, label, r, icon ? fIcon : fBold, enabled ? theme::kText : kDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (enabled) AddHot(r, hit);
        return r;
    }

    void Paint(HDC dc, int W, int H) {
        hots.clear();
        SetBkMode(dc, TRANSPARENT);
        FillSolid(dc, {0, 0, W, H}, theme::kBg);
        PaintSidebar(dc, H);
        const RECT right{S(kSidebar), 0, W, H};
        if (!Open())
            PaintEmpty(dc, right);
        else
            PaintDetail(dc, right);
    }

    void PaintSidebar(HDC dc, int H) {
        const int w = S(kSidebar);
        FillSolid(dc, {0, 0, w, H}, theme::kSurface);
        FillSolid(dc, {w - 1, 0, w, H}, theme::kBorder);
        const RECT box{S(14), S(14), w - S(14), S(44)};
        FillRounded(dc, box, S(8), theme::kBgRaised, theme::kBorder);
        if (snapshot || !search) {
            RECT t{box.left + S(10), box.top, box.right - S(8), box.bottom};
            Text(dc, query.empty() ? L"Search titles and transcripts" : query, t, fUi, query.empty() ? theme::kMuted : theme::kText);
        }
        RECT open{S(14), S(52), w - S(14), S(84)};
        Text(dc, L"\xE710", {open.left + S(4), open.top, open.left + S(26), open.bottom}, fIcon, theme::kAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        Text(dc, L"Open audio to edit…", {open.left + S(32), open.top, open.right, open.bottom}, fBold, theme::kText);
        AddHot(open, Hit::OpenAudio);
        FillSolid(dc, {S(14), S(90), w - S(14), S(91)}, theme::kBorder);
        const int top = S(96);
        HRGN clip = CreateRectRgn(0, top, w - 1, H);
        SelectClipRgn(dc, clip);
        if (list.empty()) {
            Text(dc, query.empty() ? L"No meetings yet" : L"Nothing matches", {S(22), top + S(10), w - S(14), top + S(40)}, fUi, theme::kMuted);
        }
        for (size_t i = 0; i < list.size(); ++i) {
            const int y = top + (int)i * S(kRowH) - listScroll;
            if (y + S(kRowH) < top || y > H) continue;
            const Meeting& m = list[i];
            RECT row{S(8), y + S(2), w - S(8), y + S(kRowH) - S(2)};
            const bool sel = m.id == selected;
            if (sel) {
                FillRounded(dc, row, S(8), theme::kSelected);
                FillRounded(dc, {row.left, row.top + S(10), row.left + S(3), row.bottom - S(10)}, S(2), theme::kAccent);
            }
            AddHot(row, Hit::Row, (int)i);
            Text(dc, m.title, {row.left + S(14), row.top + S(7), row.right - S(10), row.top + S(27)}, fBold, theme::kText,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            std::wstring sub = meeting_format::DateTime(m.created) + L" · " + meeting_format::Length(m.duration);
            if (MeetingTranscribing(m.id))
                sub += L" · transcribing…";
            else if (m.transcript == TranscriptState::Failed)
                sub += L" · not transcribed";
            Text(dc, sub, {row.left + S(14), row.top + S(28), row.right - S(10), row.top + S(46)}, fSmall, theme::kMuted,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        SelectClipRgn(dc, nullptr);
        DeleteObject(clip);
    }

    void PaintEmpty(HDC dc, const RECT& r) {
        content = wave = {};
        const std::wstring key = g_host.hotkey ? g_host.hotkey(L"RecordMeeting") : L"";
        const std::wstring how = L"During a Zoom, Meet, Teams or Slack call, press " + (key.empty() ? std::wstring(L"Record meeting") : key) +
                                 L" to record its sound: everyone else and you, on separate tracks. You get a transcript that says who spoke "
                                 L"and the moments you marked, all made on this PC.";
        const int cw = std::min(RectW(r) - S(80), S(520)), cx = r.left + (RectW(r) - cw) / 2, cy = (r.top + r.bottom) / 2 - S(90);
        Text(dc, L"\xE720", {cx, cy, cx + cw, cy + S(40)}, MakeIconFont(28), theme::kAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        Text(dc, L"Record a meeting, or open audio to edit", {cx, cy + S(48), cx + cw, cy + S(74)}, fBig, theme::kText,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RECT t{cx, cy + S(82), cx + cw, cy + S(160)};
        Text(dc, how, t, fUi, theme::kMuted, DT_CENTER | DT_WORDBREAK);
        const int bw1 = TextW(dc, L"Record a meeting", fBold) + S(24), bw2 = TextW(dc, L"Open audio to edit…", fBold) + S(24);
        const int bx = r.left + (RectW(r) - bw1 - bw2 - S(10)) / 2, by = cy + S(170);
        RECT rec = Button(dc, bx, by, L"Record a meeting", Hit::Record, false, true, true);
        Button(dc, rec.right + S(10), by, L"Open audio to edit…", Hit::OpenAudio);
    }

    HFONT iconBig_ = nullptr;
    HFONT MakeIconFont(int px) {
        if (!iconBig_) iconBig_ = MakeFont(S(px), FW_NORMAL, L"Segoe Fluent Icons");
        return iconBig_;
    }

    void PaintDetail(HDC dc, const RECT& r) {
        const Meeting& m = *Open();
        const int x0 = r.left + S(kPad), x1 = r.right - S(kPad);
        // Header: title (click to rename), what it is, Export and More.
        RECT more = Button(dc, x1, S(20), L"\xE712", Hit::More, true, true, false, true);
        RECT exp = Button(dc, more.left - S(8), S(20), L"Export", Hit::Export, true);
        RECT title{x0, S(14), exp.left - S(16), S(44)};
        Text(dc, m.title, title, fTitle, theme::kText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        title.right = std::min(title.right, title.left + TextW(dc, m.title, fTitle));
        AddHot(title, Hit::Title);
        int x = x0;
        auto part = [&](const std::wstring& t, COLORREF c) {
            Text(dc, t, {x, S(48), x1, S(68)}, fSmall, c);
            x += TextW(dc, t, fSmall);
        };
        part(meeting_format::DateTime(m.created) + L"  ·  " + meeting_format::Clock(m.duration), theme::kMuted);
        if (!m.cuts.empty() && meeting_edit::SavedSeconds(m) > 0.05) part(L"  → " + meeting_format::Clock(meeting_edit::EditedDuration(m)) + L" edited", theme::kAccent);
        part(L"  ·  " + m.SourcesLabel(), theme::kMuted);
        if (!m.markers.empty()) part(L"  ·  ⚑ " + std::to_wstring(m.markers.size()), theme::kAccent);
        if (m.imported) part(L"  ·  opened from a file", theme::kMuted);

        // Waveform.
        wave = {x0, S(kHeaderH), x1, S(kHeaderH + kWaveH)};
        PaintWave(dc, m, wave);
        AddHot(wave, Hit::Wave);

        // Transport.
        const int ty = S(kHeaderH + kWaveH + 8);
        RECT back = Button(dc, x0, ty + S(4), L"−15", Hit::Back);
        RECT play{back.right + S(10), ty, back.right + S(10) + S(38), ty + S(38)};
        FillRounded(dc, play, S(19), player ? theme::kAccent : theme::kBgRaised);
        Text(dc, playing ? L"\xE769" : L"\xE768", play, fIcon, player ? theme::kOnAccent : kDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHot(play, Hit::Play);
        RECT fwd = Button(dc, play.right + S(10), ty + S(4), L"+15", Hit::Forward);
        Text(dc, meeting_format::Clock(time) + L" / " + meeting_format::Clock(m.duration), {fwd.right + S(14), ty, fwd.right + S(200), ty + S(38)}, fUi,
             theme::kTextDim);
        RECT trim = Button(dc, x1, ty + S(4), L"Trim", Hit::Trim, true);
        const int lw = TextW(dc, L"Play the edit", fSmall);
        RECT toggle{trim.left - S(16) - lw - S(36), ty + S(4), trim.left - S(16), ty + S(34)};
        RECT knob{toggle.left, toggle.top + S(7), toggle.left + S(28), toggle.top + S(23)};
        FillRounded(dc, knob, S(8), skipCuts ? theme::kAccent : theme::kBgRaised, skipCuts ? CLR_INVALID : theme::kBorder);
        const int kx = skipCuts ? knob.right - S(14) : knob.left + S(2);
        FillRounded(dc, {kx, knob.top + S(2), kx + S(12), knob.bottom - S(2)}, S(6), skipCuts ? theme::kOnAccent : theme::kMuted);
        Text(dc, L"Play the edit", {knob.right + S(8), toggle.top, toggle.right, toggle.bottom}, fSmall, theme::kTextDim);
        AddHot(toggle, Hit::PlayEdit);

        // Tabs.
        const int tby = S(kHeaderH + kWaveH + kTransportH + 4);
        int tx = x0;
        const std::pair<const wchar_t*, Hit> tabs[] = {{L"Transcript", Hit::TabTranscript}, {L"Notes", Hit::TabNotes}};
        for (int i = 0; i < 2; ++i) {
            const bool on = (int)tab == i;
            RECT t{tx, tby, tx + TextW(dc, tabs[i].first, fBold) + S(22), tby + S(30)};
            if (on) FillRounded(dc, t, S(7), theme::kBgRaised);
            Text(dc, tabs[i].first, t, on ? fBold : fUi, on ? theme::kText : theme::kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            AddHot(t, tabs[i].second);
            tx = t.right + S(4);
        }
        FillSolid(dc, {x0, tby + S(kTabsH) - 2, x1, tby + S(kTabsH) - 1}, theme::kBorder);

        int top = tby + S(kTabsH);
        const int bottom = r.bottom - S(kStatusH);
        if (tab == MeetingsTab::Transcript) {
            if (m.transcript == TranscriptState::Done && !m.lines.empty()) {
                PaintToolbar(dc, x0, x1, top + S(6));
                top += S(kToolbarH) + S(4);
            }
            content = {x0, top, x1, bottom};
            PaintTranscript(dc, m, content);
        } else {
            content = {x0, top + S(8), x1, bottom - S(8)};
            if (snapshot || !notes) {
                FillRounded(dc, content, S(8), theme::kSurface, theme::kBorder);
                RECT t{content.left + S(12), content.top + S(10), content.right - S(12), content.bottom - S(10)};
                Text(dc, m.notes.empty() ? L"Notes for this meeting…" : m.notes, t, fUi, m.notes.empty() ? theme::kMuted : theme::kText,
                     DT_LEFT | DT_TOP | DT_WORDBREAK);
            } else {
                FillRounded(dc, content, S(8), theme::kSurface, theme::kBorder);
            }
        }
        PaintStatus(dc, m, {r.left, bottom, r.right, r.bottom});
    }

    void PaintWave(HDC dc, const Meeting& m, const RECT& w) {
        FillRounded(dc, w, S(8), theme::kSurface, theme::kBorder);
        const RECT in{w.left + S(8), w.top + S(8), w.right - S(8), w.bottom - S(8)};
        const double d = std::max(0.001, m.duration);
        auto X = [&](double t) { return in.left + (int)std::lround(std::clamp(t / d, 0.0, 1.0) * RectW(in)); };
        for (const auto& sp : ed.Spans()) FillSolid(dc, {X(sp.start), in.top, std::max(X(sp.end), X(sp.start) + 1), in.bottom}, RGB(48, 30, 28));
        const int mid = (in.top + in.bottom) / 2, half = RectH(in) / 2;
        if (peaks.empty()) {
            FillSolid(dc, {in.left, mid, in.right, mid + 1}, kDim);
        } else {
            const int step = std::max(2, S(3)), bw = std::max(1, step - 1);
            const int n = std::max(1, RectW(in) / step);
            for (int i = 0; i < n; ++i) {
                const size_t a = (size_t)((double)i / n * (double)peaks.size()), b = std::max(a + 1, (size_t)((double)(i + 1) / n * (double)peaks.size()));
                float p = 0;
                for (size_t k = a; k < b && k < peaks.size(); ++k) p = std::max(p, peaks[k]);
                const double t = ((double)i + 0.5) / n * d;
                const int h = std::max(1, (int)(p * (float)half * 0.92f));
                const bool cut = meeting_edit::IsCut(t, ed.Spans());
                const COLORREF c = cut ? RGB(90, 60, 56) : t <= time ? theme::kAccent : RGB(128, 128, 120);
                const int x = in.left + i * step;
                FillSolid(dc, {x, mid - h, x + bw, mid + h}, c);
            }
        }
        for (const auto& mk : m.markers) {
            const int x = X(mk.time);
            FillSolid(dc, {x, in.top - S(4), x + std::max(1, S(2)), in.bottom + S(4)}, theme::kAccent);
        }
        if (time > 0 || playing) {
            const int x = X(time);
            FillSolid(dc, {x - std::max(1, S(1)), w.top + S(2), x + std::max(1, S(1)), w.bottom - S(2)}, theme::kText);
        }
    }

    void PaintToolbar(HDC dc, int x0, int x1, int y) {
        RECT c = Button(dc, x0, y, L"Clean up", Hit::CleanUp, false, working.empty(), true);
        const bool sel = ed.Selection().has_value();
        RECT cut = Button(dc, c.right + S(8), y, ed.SelectionIsCut() ? L"Restore" : L"Cut", Hit::Cut, false, sel);
        RECT u = Button(dc, cut.right + S(8), y, L"\xE7A7", Hit::Undo, false, ed.CanUndo(), false, true);
        Button(dc, u.right + S(6), y, L"\xE7A6", Hit::Redo, false, ed.CanRedo(), false, true);
        Text(dc, L"Click a word to play from it · Shift+click to select · Delete cuts", {x0, y, x1, y + S(30)}, fSmall, theme::kMuted,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    void Placeholder(HDC dc, const RECT& r, const std::wstring& title, const std::wstring& text, const wchar_t* action) {
        const int cw = std::min(RectW(r) - S(40), S(460)), cx = r.left + (RectW(r) - cw) / 2, cy = r.top + std::max(S(30), RectH(r) / 2 - S(70));
        Text(dc, title, {cx, cy, cx + cw, cy + S(24)}, fBig, theme::kText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RECT t{cx, cy + S(30), cx + cw, cy + S(100)};
        Text(dc, text, t, fSmall, theme::kMuted, DT_CENTER | DT_WORDBREAK);
        if (action) {
            const int bw = TextW(dc, action, fBold) + S(24);
            Button(dc, r.left + (RectW(r) - bw) / 2, cy + S(100), action, Hit::Transcribe);
        }
    }

    void PaintTranscript(HDC dc, const Meeting& m, const RECT& r) {
        const bool busy = Busy();
        switch (m.transcript) {
            case TranscriptState::Done:
                if (m.lines.empty())
                    return Placeholder(dc, r, L"No speech was recognized",
                                       L"The recording may be silent, or in another language: pick it in Settings › Meetings and choose "
                                       L"Transcribe again.",
                                       L"Transcribe again");
                break;
            case TranscriptState::Failed: return Placeholder(dc, r, L"Not transcribed", m.transcriptError.value_or(L""), L"Transcribe again");
            case TranscriptState::Running:
            case TranscriptState::Pending:
                return Placeholder(dc, r, busy ? L"Transcribing on this PC…" : L"Waiting to transcribe…",
                                   L"The transcript appears here when it's ready. It's made on this PC and never leaves it.",
                                   busy ? nullptr : L"Transcribe now");
            case TranscriptState::None:
                return Placeholder(dc, r, L"Not transcribed yet", L"Transcripts are made on this PC and never leave it.", L"Transcribe");
        }
        LayoutWords(dc, RectW(r));
        textScroll = std::clamp(textScroll, 0, std::max(0, contentH - RectH(r)));
        HRGN clip = CreateRectRgn(r.left, r.top, r.right, r.bottom);
        SelectClipRgn(dc, clip);
        const auto& words = ed.Words();
        const auto sel = ed.Selection();
        const int cur = playing || time > 0 ? ed.CurrentLine(time) : -1;
        const int dy = r.top - textScroll;
        for (const auto& h : heads) {
            if (h.r.bottom + dy < r.top || h.r.top + dy > r.bottom) continue;
            const MeetingLine& line = m.lines[(size_t)h.line];
            const std::wstring who = m.Name(line.speaker);
            RECT hr{r.left + h.r.left, h.r.top + dy, r.left + h.r.right, h.r.bottom + dy};
            if (h.line == cur) FillSolid(dc, {hr.left - S(10), hr.top + S(2), hr.left - S(7), hr.bottom + S(24)}, theme::kAccent);
            Text(dc, who, hr, fHead, line.speaker == Speaker::Me ? theme::kAccent : RGB(140, 190, 255));
            const int ww = TextW(dc, who, fHead);
            Text(dc, meeting_format::Clock(line.start), {hr.left + ww + S(10), hr.top, hr.right, hr.bottom}, fSmall, theme::kMuted);
            RECT hot{hr.left, hr.top, hr.left + ww + S(60), hr.bottom};
            AddHot(hot, Hit::LineHead, h.line);
        }
        SelectObject(dc, fUi);
        for (const auto& b : boxes) {
            if (b.r.bottom + dy < r.top || b.r.top + dy > r.bottom) continue;
            const auto& w = words[(size_t)b.word];
            RECT br{r.left + b.r.left, b.r.top + dy, r.left + b.r.right, b.r.bottom + dy};
            const bool inSel = sel && b.word >= sel->first && b.word <= sel->second;
            if (inSel) FillRounded(dc, {br.left, br.top + S(1), br.right, br.bottom - S(1)}, S(4), RGB(64, 74, 30));
            const bool current = ed.IsCurrent(w, time, playing || time > 0);
            const COLORREF c = w.cut ? kCutText : current ? theme::kAccent : theme::kText;
            RECT tr{br.left + S(2), br.top, br.right, br.bottom};
            Text(dc, w.word.text, tr, fUi, c);
            if (w.cut) {
                const int my = (br.top + br.bottom) / 2 + S(1);
                FillSolid(dc, {br.left + S(2), my, br.right - S(2), my + std::max(1, S(1))}, kCutText);
            }
        }
        SelectClipRgn(dc, nullptr);
        DeleteObject(clip);
    }

    void PaintStatus(HDC dc, const Meeting& m, const RECT& r) {
        FillSolid(dc, r, theme::kSurface);
        FillSolid(dc, {r.left, r.top, r.right, r.top + 1}, theme::kBorder);
        const std::wstring left = !working.empty() ? working : Busy() ? L"Transcribing on this PC…" : ed.status;
        RECT lr{r.left + S(kPad), r.top, r.right - S(kPad), r.bottom};
        Text(dc, left, lr, fSmall, theme::kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (m.transcript == TranscriptState::Done)
            Text(dc, L"transcript.json is kept up to date for AI agents", lr, fSmall, RGB(105, 105, 98), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    // ---------- input ----------

    const Hot* HotAt(POINT p) const {
        for (auto it = hots.rbegin(); it != hots.rend(); ++it)
            if (PtInRect(&it->r, p)) return &*it;
        return nullptr;
    }

    void Click(POINT p, bool shift) {
        const Hot* h = HotAt(p);
        if (!h) {
            if (tab == MeetingsTab::Transcript && PtInRect(&content, p)) {
                const int i = WordAt(p);
                if (i >= 0) WordDown(i, shift);
            }
            return;
        }
        const Hot hot = *h;
        switch (hot.hit) {
            case Hit::Row:
                if (hot.index < (int)list.size() && list[(size_t)hot.index].id != selected) Select(list[(size_t)hot.index].id);
                break;
            case Hit::OpenAudio: OpenAudioToEdit(hwnd); break;
            case Hit::Record:
                if (g_host.record) g_host.record();
                break;
            case Hit::Title: Rename(); break;
            case Hit::Export: ExportMenu(hot.r); break;
            case Hit::More: MoreMenu(hot.r); break;
            case Hit::Wave: {
                const double d = Duration();
                const int l = wave.left + S(8), w = RectW(wave) - S(16);
                if (w > 0) Seek(std::clamp((double)(p.x - l) / w, 0.0, 1.0) * d);
                dragging = true;
                SetCapture(hwnd);
                break;
            }
            case Hit::Back: Seek(time - 15); break;
            case Hit::Forward: Seek(time + 15); break;
            case Hit::Play: TogglePlay(); break;
            case Hit::PlayEdit: skipCuts = !skipCuts; break;
            case Hit::Trim: TrimMenu(hot.r); break;
            case Hit::TabTranscript: SetTab(MeetingsTab::Transcript); break;
            case Hit::TabNotes: SetTab(MeetingsTab::Notes); break;
            case Hit::CleanUp: CleanUpMenu(hot.r); break;
            case Hit::Cut: ed.DeleteSelection(); break;
            case Hit::Undo: ed.Undo(); break;
            case Hit::Redo: ed.Redo(); break;
            case Hit::LineHead:
                if (auto t = ed.SelectLine(hot.index)) Seek(*t);
                break;
            case Hit::Transcribe: TranscribeAgain(); break;
            default: break;
        }
        Invalidate();
    }

    void WordDown(int i, bool shift) {
        ed.status.clear();
        Seek(ed.Click(i, shift));
        dragging = true;
        SetCapture(hwnd);
        SetFocus(hwnd);
    }

    void Drag(POINT p) {
        if (!dragging) return;
        if (GetCapture() != hwnd) {
            dragging = false;
            return;
        }
        if (wave.right > wave.left && PtInRect(&wave, {wave.left + 1, p.y}) && ed.anchor < 0) {
            const int l = wave.left + S(8), w = RectW(wave) - S(16);
            if (w > 0) Seek(std::clamp((double)(p.x - l) / w, 0.0, 1.0) * Duration());
            return;
        }
        const int i = WordAt(p);
        if (i >= 0 && ed.anchor >= 0 && i != ed.focus) {
            ed.focus = i;
            Invalidate();
        }
    }

    void SetTab(MeetingsTab t) {
        tab = t;
        Layout();
        if (t == MeetingsTab::Notes && notes) SetFocus(notes);
        Invalidate();
    }

    bool Key(WPARAM k) {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        if (ctrl && k == 'F') {
            if (search) SetFocus(search);
            return true;
        }
        if (ctrl && k == 'O') {
            OpenAudioToEdit(hwnd);
            return true;
        }
        if (!Open()) return false;
        switch (k) {
            case VK_SPACE: TogglePlay(); return true;
            case VK_DELETE:
            case VK_BACK: ed.DeleteSelection(); break;
            case 'Z':
                if (!ctrl) return false;
                shift ? ed.Redo() : ed.Undo();
                break;
            case 'Y':
                if (!ctrl) return false;
                ed.Redo();
                break;
            case 'C':
                if (!ctrl) return false;
                CopySelection();
                break;
            case VK_ESCAPE: ed.anchor = ed.focus = -1; break;
            case VK_LEFT:
            case VK_RIGHT: {
                const int n = (int)ed.Words().size();
                if (!n) return false;
                const int from = ed.focus >= 0 ? ed.focus : 0;
                const int to = std::clamp(from + (k == VK_RIGHT ? 1 : -1), 0, n - 1);
                Seek(ed.Click(to, shift));
                EnsureWordVisible(to);
                break;
            }
            case VK_HOME: Seek(0); break;
            default: return false;
        }
        Invalidate();
        return true;
    }

    void CopySelection() {
        const auto sel = ed.Selection();
        if (!sel) return CopyTranscript();
        std::vector<std::wstring> ws;
        for (int i = sel->first; i <= sel->second; ++i) ws.push_back(ed.Words()[(size_t)i].word.text);
        CopyTextToClipboard(hwnd, meeting_edit::Join(ws));
        ed.status = L"Copied the selected words";
    }

    void EnsureWordVisible(int word) {
        for (const auto& b : boxes)
            if (b.word == word) {
                const int h = RectH(content);
                if (b.r.top < textScroll) textScroll = b.r.top - S(10);
                if (b.r.bottom > textScroll + h) textScroll = b.r.bottom - h + S(10);
            }
    }

    void Wheel(POINT screen, int delta) {
        POINT p = screen;
        ScreenToClient(hwnd, &p);
        const int step = -delta * S(60) / WHEEL_DELTA;
        if (p.x < S(kSidebar)) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            const int h = RectH(rc) - S(96);
            listScroll = std::clamp(listScroll + step, 0, std::max(0, (int)list.size() * S(kRowH) - h));
        } else if (tab == MeetingsTab::Transcript) {
            textScroll = std::clamp(textScroll + step, 0, std::max(0, contentH - RectH(content)));
            follow = !playing;  // scrolling while playing stops following until play starts again
        }
        Invalidate();
    }

    void Layout() {
        if (!hwnd) return;
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (search) MoveWindow(search, S(24), S(20), S(kSidebar) - S(48), S(20), TRUE);
        if (notes) {
            const int x0 = S(kSidebar) + S(kPad), x1 = rc.right - S(kPad);
            const int top = S(kHeaderH + kWaveH + kTransportH + 4 + kTabsH) + S(8), bottom = rc.bottom - S(kStatusH) - S(8);
            MoveWindow(notes, x0 + S(12), top + S(10), std::max(10, x1 - x0 - S(24)), std::max(10, bottom - top - S(20)), TRUE);
            ShowWindow(notes, tab == MeetingsTab::Notes && Open() ? SW_SHOW : SW_HIDE);
        }
        layoutDirty = true;
        Invalidate();
    }

    LRESULT Proc(UINT m, WPARAM w, LPARAM l);
};

Win* g_win = nullptr;
Win* Win::Instance() { return g_win; }

LRESULT CALLBACK EditSubclass(HWND h, UINT m, WPARAM w, LPARAM l) {
    Win* win = g_win;
    if (win && m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) {
            if (h == win->search && GetWindowTextLengthW(h) > 0) {
                SetWindowTextW(h, L"");
            } else {
                SetFocus(win->hwnd);
            }
            return 0;
        }
        if (h == win->search && (w == VK_RETURN || w == VK_DOWN)) {
            if (!win->list.empty()) win->Select(win->list.front().id);
            SetFocus(win->hwnd);
            return 0;
        }
    }
    if (m == WM_CHAR && win && h == win->search && (w == VK_RETURN || w == VK_ESCAPE)) return 0;  // no beep
    return CallWindowProcW(win ? win->editProc : DefWindowProcW, h, m, w, l);
}

LRESULT Win::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_PLAYER: return 0;
        case WM_STORE: StoreChanged(); return 0;
        case WM_TIMER:
            if (w == kTickTimer) Tick();
            if (w == kNotesTimer) {
                KillTimer(hwnd, kNotesTimer);
                ed.FlushNotes();
            }
            if (w == kBusyTimer && (Busy() || !working.empty())) Invalidate();
            return 0;
        case WM_COMMAND:
            if (LOWORD(w) == kSearchId && HIWORD(w) == EN_CHANGE) {
                const int n = GetWindowTextLengthW(search);
                std::wstring t((size_t)n + 1, L'\0');
                GetWindowTextW(search, t.data(), n + 1);
                t.resize((size_t)n);
                query = t;
                listScroll = 0;
                RecomputeList();
                Invalidate();
            }
            if (LOWORD(w) == kNotesId && HIWORD(w) == EN_CHANGE) NotesTyped();
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetTextColor(dc, theme::kText);
            const bool isSearch = (HWND)l == search;
            SetBkColor(dc, isSearch ? theme::kBgRaised : theme::kSurface);
            return (LRESULT)(isSearch ? raisedBrush : bgBrush);
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            if (GetFocus() != hwnd) SetFocus(hwnd);
            Click({GET_X_LPARAM(l), GET_Y_LPARAM(l)}, (w & MK_SHIFT) != 0);
            return 0;
        }
        case WM_MOUSEMOVE: Drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
        case WM_LBUTTONUP:
            if (dragging) {
                dragging = false;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED: dragging = false; return 0;
        case WM_RBUTTONUP: {
            const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            const Hot* h = HotAt(p);
            if (h && h->hit == Hit::Row) {
                POINT sp = p;
                ClientToScreen(hwnd, &sp);
                RowMenu(h->index, sp);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: Wheel({GET_X_LPARAM(l), GET_Y_LPARAM(l)}, GET_WHEEL_DELTA_WPARAM(w)); return 0;
        case WM_KEYDOWN:
            if (Key(w)) return 0;
            break;
        case WM_SYSKEYDOWN:
            if (w == VK_LEFT || w == VK_RIGHT) {
                Seek(time + (w == VK_LEFT ? -15 : 15));
                return 0;
            }
            break;
        case WM_DROPFILES: {
            const auto files = DroppedFiles((HANDLE)w);
            DragFinish((HDROP)w);
            for (const auto& f : files) ImportAudio(f, [](const std::wstring& id) {
                    if (!id.empty() && g_win) g_win->Select(id);
                });
            return 0;
        }
        case WM_SIZE:
            if (w != SIZE_MINIMIZED) Layout();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(l);
            mmi->ptMinTrackSize = {S(860), S(560)};
            return 0;
        }
        case WM_DPICHANGED: {
            s = HIWORD(w) / 96.f;
            if (iconBig_) DeleteObject(iconBig_);
            iconBig_ = nullptr;
            Fonts();
            const RECT* r = reinterpret_cast<const RECT*>(l);
            SetWindowPos(hwnd, nullptr, r->left, r->top, RectW(*r), RectH(*r), SWP_NOZORDER | SWP_NOACTIVATE);
            Layout();
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (RectW(rc) > 0 && RectH(rc) > 0) {
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, RectW(rc), RectH(rc));
                HGDIOBJ old = SelectObject(mem, bmp);
                Paint(mem, RectW(rc), RectH(rc));
                BitBlt(dc, 0, 0, RectW(rc), RectH(rc), mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: {
            KillTimer(hwnd, kNotesTimer);
            ed.FlushNotes();
            StopPlayer();
            player.reset();
            MeetingStore::Shared().RemoveListener(listener);
            WINDOWPLACEMENT wp{sizeof(wp)};
            if (GetWindowPlacement(hwnd, &wp)) {
                const std::wstring ini = SupportFolder() + L"\\meetings.ini";
                RECT r = wp.rcNormalPosition;
                MONITORINFO mi{sizeof(mi)};
                if (GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi))
                    OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
                wchar_t v[96];
                swprintf_s(v, L"%ld,%ld,%ld,%ld,%d", r.left, r.top, r.right, r.bottom, wp.showCmd == SW_SHOWMAXIMIZED ? 1 : 0);
                WritePrivateProfileStringW(L"Window", L"Placement", v, ini.c_str());
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, m, w, l);
}

LRESULT CALLBACK MeetingsProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* win = static_cast<Win*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        win->hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)win);
    }
    auto* win = reinterpret_cast<Win*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!win) return DefWindowProcW(h, m, w, l);
    if (m == WM_NCDESTROY) {
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        win->FreeFonts();
        if (win->iconBig_) DeleteObject(win->iconBig_);
        DeleteObject(win->raisedBrush);
        DeleteObject(win->bgBrush);
        if (g_win == win) g_win = nullptr;
        delete win;
        return DefWindowProcW(h, m, w, l);
    }
    return win->Proc(m, w, l);
}

void SetupEditor(Win* win) {
    win->ed.save = [](const Meeting& m) { MeetingStore::Shared().Save(m); };
    win->ed.saveNotes = [](const std::wstring& id, const std::wstring& t) { MeetingStore::Shared().Update(id, [&](Meeting& x) { x.notes = t; }); };
}

bool Create(Win* win) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = MeetingsProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_host.icon;
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }
    POINT pt;
    GetCursorPos(&pt);
    win->s = DpiScaleAt(pt);
    win->Fonts();
    const RECT work = MonitorRectAt(pt, true);
    int w = std::min(win->S(1180), (int)(RectW(work) * 0.92)), h = std::min(win->S(760), (int)(RectH(work) * 0.92));
    int x = work.left + (RectW(work) - w) / 2, y = work.top + (RectH(work) - h) / 2;
    bool maximized = false;
    const std::wstring ini = SupportFolder() + L"\\meetings.ini";
    wchar_t place[96] = {};
    GetPrivateProfileStringW(L"Window", L"Placement", L"", place, 96, ini.c_str());
    RECT saved{};
    int mx = 0;
    if (swscanf_s(place, L"%ld,%ld,%ld,%ld,%d", &saved.left, &saved.top, &saved.right, &saved.bottom, &mx) == 5 && RectW(saved) > 200 &&
        RectH(saved) > 150 && MonitorFromRect(&saved, MONITOR_DEFAULTTONULL)) {
        x = saved.left;
        y = saved.top;
        w = RectW(saved);
        h = RectH(saved);
        maximized = mx != 0;
    }
    if (!CreateWindowExW(WS_EX_ACCEPTFILES, kClass, L"Meetings — Ather Screenshot", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, h, nullptr,
                         nullptr, GetModuleHandleW(nullptr), win))
        return false;
    HWND hwnd = win->hwnd;
    if (const UINT dpi = GetDpiForWindow(hwnd); dpi && std::fabs(dpi / 96.f - win->s) > 0.01f) {
        win->s = dpi / 96.f;
        win->Fonts();
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF cap = theme::kBg;
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &cap, sizeof(cap));
    win->raisedBrush = CreateSolidBrush(theme::kBgRaised);
    win->bgBrush = CreateSolidBrush(theme::kSurface);
    auto makeEdit = [&](int id, DWORD style) {
        HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | style, 0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(e, WM_SETFONT, (WPARAM)win->fUi, TRUE);
        WNDPROC old = (WNDPROC)SetWindowLongPtrW(e, GWLP_WNDPROC, (LONG_PTR)EditSubclass);
        if (!win->editProc) win->editProc = old;
        return e;
    };
    win->search = makeEdit(kSearchId, ES_AUTOHSCROLL | WS_VISIBLE);
    win->notes = makeEdit(kNotesId, ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL);
    SendMessageW(win->search, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search titles and transcripts");
    SendMessageW(win->notes, EM_SETCUEBANNER, TRUE, (LPARAM)L"Notes for this meeting…");
    SendMessageW(win->notes, EM_SETLIMITTEXT, 200000, 0);
    win->listener = MeetingStore::Shared().AddListener([hwnd](const std::wstring&) { PostMessageW(hwnd, WM_STORE, 0, 0); });
    SetTimer(hwnd, kBusyTimer, 1000, nullptr);
    win->Layout();
    ShowWindow(hwnd, maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    ForceForeground(hwnd);
    SetFocus(hwnd);
    return true;
}

const wchar_t kAudioFilter[] =
    L"Audio and video\0*.m4a;*.mp3;*.wav;*.aac;*.flac;*.wma;*.ogg;*.opus;*.mp4;*.mov;*.m4v;*.mkv;*.webm;*.wmv;*.avi;*.3gp\0All files\0*.*\0";

double FileCreated(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return NowSeconds();
    const FILETIME& f = a.ftCreationTime.dwHighDateTime ? a.ftCreationTime : a.ftLastWriteTime;
    const ULONGLONG t = ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime;
    return t > 116444736000000000ULL ? (double)(t - 116444736000000000ULL) / 1e7 : NowSeconds();
}

std::wstring Stem(const std::wstring& path) {
    std::wstring n = FileNameOf(path);
    const size_t dot = n.rfind(L'.');
    return dot == std::wstring::npos || dot == 0 ? n : n.substr(0, dot);
}

}  // namespace

void SetMeetingsWindowHost(MeetingsWindowHost host) { g_host = std::move(host); }

void ShowMeetingsWindow(const std::wstring& select) {
    if (!g_win) {
        auto* w = new Win();
        g_win = w;
        SetupEditor(w);
        w->RecomputeList();
        if (!Create(w)) {
            g_win = nullptr;
            w->FreeFonts();
            delete w;
            return;
        }
        w->Select(!select.empty() ? select : w->list.empty() ? std::wstring() : w->list.front().id);
        return;
    }
    if (IsIconic(g_win->hwnd)) ShowWindow(g_win->hwnd, SW_RESTORE);
    ForceForeground(g_win->hwnd);
    if (!select.empty() && select != g_win->selected) {
        g_win->RecomputeList();
        g_win->Select(select);
    }
    SetFocus(g_win->hwnd);
}

bool MeetingsWindowVisible() { return g_win && IsWindowVisible(g_win->hwnd); }

void OpenAudioToEdit(HWND owner) {
    const auto files = PickFiles(owner ? owner : g_win ? g_win->hwnd : nullptr, std::wstring(kAudioFilter, sizeof(kAudioFilter) / sizeof(wchar_t) - 1), true,
                                 L"Choose audio (or a video) to transcribe and edit");
    if (files.empty()) return;
    ShowMeetingsWindow();
    for (const auto& f : files) ImportAudio(f, [](const std::wstring& id) {
            if (!id.empty() && g_win) g_win->Select(id);
        });
}

bool ImportAudioFile(const std::wstring& path, const std::wstring& folder, bool transcribe, Meeting* out, std::wstring* error) {
    AudioFileReader probe;
    if (!probe.Open(path)) {
        if (error) *error = L"It has no sound Windows can read.";
        return false;
    }
    Meeting m;
    m.id = NewUuid();
    m.title = Stem(path);
    if (TrimText(m.title).empty()) m.title = L"Audio";
    m.created = FileCreated(path);
    m.duration = probe.Duration();
    m.hasOthers = true;
    m.imported = true;
    m.transcript = transcribe ? TranscriptState::Pending : TranscriptState::None;
    m.folder = folder;
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    double secs = 0;
    if (!MixFiles({path}, m.AudioPath(), error, &secs)) {
        RemoveDirectoryW(folder.c_str());
        return false;
    }
    if (secs > 0) m.duration = secs;
    if (!MeetingStore::Write(m)) {
        if (error) *error = L"Can't write meeting.json in " + folder + L".";
        return false;
    }
    *out = m;
    return true;
}

void ImportAudio(const std::wstring& path, std::function<void(const std::wstring& id)> done) {
    auto& store = MeetingStore::Shared();
    const std::wstring name = FileNameOf(path);
    if (store.Root().empty()) {
        ShowToast(L"Couldn't open " + name, L"There's no captures folder to keep meetings in.", nullptr, nullptr, 7000);
        if (done) done({});
        return;
    }
    const bool transcribe = g_host.transcribeImports ? g_host.transcribeImports() : true;
    const std::wstring folder = store.UniqueFolder(MeetingFolderName(FileCreated(path), Stem(path)));
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);  // taken, so a second import at once picks another name
    ShowToast(L"Opening " + name + L"…", L"Its sound is copied into Meetings and transcribed on this PC.", nullptr, nullptr, 4000);
    Worker([path, folder, name, transcribe, done] {
        Meeting m;
        std::wstring err;
        const bool ok = ImportAudioFile(path, folder, transcribe, &m, &err);
        RunOnUi([ok, m, err, name, transcribe, done] {
            if (!ok) {
                ShowToast(L"Couldn't open " + name, err, nullptr, nullptr, 7000);
                if (done) done({});
                return;
            }
            MeetingStore::Shared().Save(m);
            if (done) done(m.id);
            if (transcribe) TranscribeMeeting(m.id);
        });
    });
}

BitmapPtr MeetingsWindowSnapshot(const std::wstring& select, int width, int height, float scale, const std::vector<float>& peaks,
                                 MeetingsTab tab, const std::function<void(MeetingsEditor&, double*, std::wstring*)>& setup) {
    Win w;
    w.snapshot = true;
    w.s = scale;
    w.Fonts();
    w.RecomputeList();
    w.selected = select;
    w.ed.Load(select.empty() ? std::nullopt : MeetingStore::Shared().Find(select));
    w.peaks = peaks;
    w.tab = tab;
    if (setup) setup(w.ed, &w.time, &w.ed.status);
    auto bmp = Bitmap::Create(width, height);
    {
        MemDC dc(bmp->Handle());
        w.Paint(dc, width, height);
    }
    for (int i = 0, n = bmp->Width() * bmp->Height(); i < n; ++i) bmp->Bits()[i] |= 0xFF000000;
    w.FreeFonts();
    if (w.iconBig_) DeleteObject(w.iconBig_);
    return bmp;
}


// ---------- tests ----------

namespace {

std::vector<TimedWord> SnapWords(const std::wstring& text, double start, double step = 0.36) {
    std::vector<TimedWord> out;
    size_t i = 0;
    for (size_t a = 0; a <= text.size();) {
        size_t b = text.find(L' ', a);
        if (b == std::wstring::npos) b = text.size();
        if (b > a) {
            out.push_back({start + (double)i * step, start + (double)i * step + step * 0.85, text.substr(a, b - a)});
            ++i;
        }
        a = b + 1;
    }
    return out;
}

// The Mac's demo meeting (MeetingSnapshotTests.demoMeeting), without the summary Windows doesn't make.
Meeting DemoMeeting(const std::wstring& root) {
    Meeting m;
    m.id = NewUuid();
    m.title = L"Q1 launch sync";
    m.created = 1764927660;
    m.duration = 47 * 60 + 12;
    m.app = L"Zoom";
    m.hasOthers = m.hasYou = true;
    m.transcript = TranscriptState::Done;
    std::vector<TimedWord> me, others;
    auto add = [](std::vector<TimedWord>& v, const std::vector<TimedWord>& w) { v.insert(v.end(), w.begin(), w.end()); };
    add(others, SnapWords(L"Morning everyone. Let's start with the launch date, we said February third if QA signs off.", 2));
    add(me, SnapWords(L"So um I think we can still make February third. Design has two onboarding screens left to polish.", 12));
    add(others, SnapWords(L"Marketing needs the final build by the twentieth for the press kit, uh, so that's tight.", 27.5));
    add(me, SnapWords(L"Then let's cut export presets from the Q1 release and ship them in the point release.", 33));
    add(others, SnapWords(L"Agreed. I'll update the roadmap today and book a demo dry run for next Thursday.", 45));
    m.lines = meeting_transcript::Merge(me, others);
    m.markers = {{NewUuid(), 14.2, L"Launch date"}, {NewUuid(), 36.5, L"Cut presets"}};
    m.names[L"others"] = L"Linh";
    meeting_edit::Cut(m, 12, 12.3);
    m.folder = root + L"\\snap-" + m.id;
    return m;
}

std::vector<float> FakePeaks(int n = 1200) {
    std::vector<float> p;
    for (int i = 0; i < n; ++i) {
        const double x = i;
        const double speech = 0.55 + 0.35 * std::sin(x / 7) * std::sin(x / 31);
        const double gap = (i % 97 < 9) || (i > 360 && i < 390) ? 0.06 : 1.0;
        p.push_back((float)std::max(0.04, std::min(1.0, speech * gap + 0.08 * std::sin(x * 1.7))));
    }
    return p;
}

// A blank picture is one colour all over.
bool Drawn(const Bitmap& b) {
    const uint32_t first = b.Bits()[0];
    int differ = 0;
    for (int i = 0, n = b.Width() * b.Height(); i < n; i += 7) differ += b.Bits()[i] != first;
    return differ > 1000;
}

}  // namespace

// The window drawn with a meeting open (transcript with a selection and a cut, the notes) and with no meetings at all
// (MeetingSnapshotTests testMeetingsWindow, testMeetingsEmpty).
ATHER_TEST(meetings_window_snapshots) {
    auto& store = MeetingStore::Shared();
    const std::wstring before = store.Root(), captures = test::TempDir();
    store.SetCapturesFolder(captures);
    const auto empty = MeetingsWindowSnapshot({}, 1180, 780, 1, {}, MeetingsTab::Transcript);
    CHECK(empty && Drawn(*empty));
    Meeting m = DemoMeeting(store.Root());
    CHECK(store.Save(m));
    m.notes = L"Ask Linh about the press kit timeline.\nDry run: Thursday 10:00.";
    std::wstring status;
    const auto transcript = MeetingsWindowSnapshot(m.id, 1180, 780, 1, FakePeaks(), MeetingsTab::Transcript,
                                                   [&](MeetingsEditor& ed, double* time, std::wstring* st) {
                                                       CHECK(ed.Open() && ed.Words().size() > 40);
                                                       *time = 33.1;
                                                       for (size_t i = 0; i < ed.Words().size(); ++i)
                                                           if (ed.Words()[i].word.text == L"two") {
                                                               ed.anchor = (int)i;
                                                               ed.focus = (int)i + 2;
                                                               break;
                                                           }
                                                       *st = L"Removed 3 filler words, 1 repeat · 1.9 s shorter";
                                                       status = *st;
                                                   });
    CHECK(transcript && Drawn(*transcript) && transcript->Width() == 1180);
    CHECK(!status.empty());
    store.Update(m.id, [&](Meeting& x) { x.notes = m.notes; });
    const auto notesPic = MeetingsWindowSnapshot(m.id, 1180, 780, 1, FakePeaks(), MeetingsTab::Notes);
    CHECK(notesPic && Drawn(*notesPic));
    // Waiting for a transcript, and one that failed, draw their own pages.
    store.Update(m.id, [](Meeting& x) {
        x.transcript = TranscriptState::Failed;
        x.transcriptError = L"Windows has no speech recognizer for Vietnamese on this PC.";
    });
    const auto failed = MeetingsWindowSnapshot(m.id, 1180, 780, 1.5f, FakePeaks(), MeetingsTab::Transcript);
    CHECK(failed && failed->Width() == 1180 && Drawn(*failed));
    wchar_t out[MAX_PATH];
    if (GetEnvironmentVariableW(L"ATHER_TEST_OUT", out, MAX_PATH)) {
        CHECK(SavePng(*transcript, std::wstring(out) + L"\\ui-meetings-transcript.png"));
        CHECK(SavePng(*notesPic, std::wstring(out) + L"\\ui-meetings-notes.png"));
        CHECK(SavePng(*empty, std::wstring(out) + L"\\ui-meetings-empty.png"));
    }
    store.SetCapturesFolder(before.size() > 9 ? before.substr(0, before.size() - 9) : captures);  // Root() ends in \Meetings
}

// Any audio file opens as a meeting: its sound mixed into meeting.m4a, imported, waiting for its transcript when asked.
ATHER_TEST(meetings_open_audio_as_a_meeting) {
    const std::wstring dir = test::TempDir();
    std::vector<int16_t> pcm;
    for (int i = 0; i < 2 * 16000; ++i) pcm.push_back((int16_t)(9000 * std::sin(2 * 3.14159265358979 * 440 * i / 16000.0)));
    const std::wstring wav = dir + L"\\Voice memo.wav";
    CHECK(WriteWav16(wav, pcm, 16000, false));
    Meeting m;
    std::wstring err;
    CHECK(ImportAudioFile(wav, dir + L"\\Meetings\\memo", true, &m, &err));
    CHECK(m.imported && m.hasOthers && !m.hasYou && m.title == L"Voice memo");
    CHECK(m.transcript == TranscriptState::Pending);
    CHECK_NEAR(m.duration, 2.0, 0.15);
    CHECK(FileExists(m.AudioPath()) && FileExists(m.JsonPath()));
    const auto back = MeetingStore::Read(m.folder);
    CHECK(back && back->imported && back->id == m.id);
    CHECK_EQ(PlayablePath(m), m.AudioPath());
    Meeting none;
    CHECK(ImportAudioFile(wav, dir + L"\\Meetings\\memo2", false, &none, nullptr) && none.transcript == TranscriptState::None);
    // Not sound at all: a clear failure, and no folder left behind.
    const std::wstring junk = dir + L"\\notes.m4a";
    WriteFileAtomically(junk, "not audio");
    err.clear();
    CHECK(!ImportAudioFile(junk, dir + L"\\Meetings\\junk", true, &m, &err) && !err.empty());
    CHECK(!DirExists(dir + L"\\Meetings\\junk"));
}

}  // namespace ather
