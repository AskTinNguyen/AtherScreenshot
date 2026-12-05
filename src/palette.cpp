#include "palette.h"

#include <windowsx.h>

#include "logo.h"

#include <algorithm>
#include <cwctype>
#include <set>

namespace ather {
namespace {

constexpr wchar_t kClass[] = L"AtherScreenshotPalette";
constexpr int kWidth = 640, kInputH = 56, kTabH = 40, kRowH = 42, kMaxRows = 8, kPad = 8, kFooterH = 32, kEmptyH = 64;
constexpr COLORREF kPinnedIcon = RGB(255, 92, 80);  // a pinned row stops or steers something running
constexpr UINT_PTR kCaretTimer = 1;
constexpr wchar_t kIconFont[] = L"Segoe Fluent Icons";

struct State {
    HWND hwnd = nullptr;
    PaletteModel model;  // items, tabs and the recently run keys
    std::vector<PaletteMatch> results;
    std::set<int> dimmed;  // tabs with nothing matching the search
    int tab = 0;
    std::wstring query;
    int sel = 0, scroll = 0;
    POINT lastMouse{-1, -1};
    bool caretOn = true, hiding = false;
    std::function<void(int)> onPick;
    PaletteOptions opt;
    // text-prompt mode
    bool prompt = false;
    std::wstring promptMessage;
    std::function<void(std::wstring)> onSubmit;
    HWND prevForeground = nullptr;
    float scale = 0;
    HFONT fInput = nullptr, fTitle = nullptr, fHint = nullptr, fIcon = nullptr, fIconBig = nullptr,
          fFooter = nullptr, fBrand = nullptr, fTab = nullptr;
} g;

int S(int v) { return Px(g.scale, v); }
bool Tabbed() { return !g.prompt && !g.model.tabs.empty(); }
bool Searching() { return !PaletteModel::Words(g.query).empty(); }

void Filter() {
    g.results.clear();
    g.dimmed.clear();
    g.sel = g.scroll = 0;
    if (g.prompt) return;  // a text prompt has no list
    g.results = g.model.Rows(g.query, g.tab);
    g.dimmed = g.model.Dimmed(g.query);
    if (g.opt.onCreate && Searching()) {  // offer the typed text itself unless an item already has that name
        std::wstring typed = g.query;
        while (!typed.empty() && iswspace(typed.back())) typed.pop_back();
        while (!typed.empty() && iswspace(typed.front())) typed.erase(0, 1);
        const bool exists = std::any_of(g.model.items.begin(), g.model.items.end(),
                                        [&](const PaletteItem& it) { return _wcsicmp(it.title.c_str(), typed.c_str()) == 0; });
        if (!typed.empty() && !exists) g.results.insert(g.results.begin(), PaletteMatch{-1, 0, {}});
    }
}

// ---- layout & paint ----

int VisibleRows() { return std::min<int>((int)g.results.size(), kMaxRows); }
int TabsTop() { return S(kInputH) + 1; }
int ListTop() { return TabsTop() + (Tabbed() ? S(kTabH) : 0); }
int ListH() { return g.results.empty() ? S(kEmptyH) : VisibleRows() * S(kRowH) + 2 * S(kPad); }
int TotalH() { return ListTop() + ListH() + S(kFooterH); }

void RebuildFonts() {
    for (HFONT* f : {&g.fInput, &g.fTitle, &g.fHint, &g.fIcon, &g.fIconBig, &g.fFooter, &g.fBrand, &g.fTab})
        if (*f) DeleteObject(*f);
    g.fInput = MakeFont(S(18));
    g.fTitle = MakeFont(S(14));
    g.fHint = MakeFont(S(12));
    g.fFooter = MakeFont(S(12));
    g.fBrand = MakeEyebrowFont(S(11));
    g.fTab = MakeFont(S(13), FW_SEMIBOLD);
    g.fIcon = MakeFont(S(16), FW_NORMAL, kIconFont);
    g.fIconBig = MakeFont(S(18), FW_NORMAL, kIconFont);
}

void Resize() {
    SetWindowPos(g.hwnd, nullptr, 0, 0, S(kWidth), TotalH(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void EnsureVisible() {
    if (g.sel < g.scroll) g.scroll = g.sel;
    if (g.sel >= g.scroll + kMaxRows) g.scroll = g.sel - kMaxRows + 1;
}

void DrawHighlighted(HDC dc, const std::wstring& t, const std::vector<int>& pos, int x, int y, int right,
                     bool selected) {
    RECT clip{x, y - S(4), right, y + S(30)};
    std::vector<bool> matched(t.size());
    for (int p : pos) matched[p] = true;
    size_t i = 0;
    while (i < t.size() && x < right) {
        const bool hit = matched[i];
        size_t j = i;
        while (j < t.size() && matched[j] == hit) ++j;
        SetTextColor(dc, hit ? theme::kAccent : (selected ? theme::kText : theme::kTextDim));
        ExtTextOutW(dc, x, y, ETO_CLIPPED, &clip, t.c_str() + i, (UINT)(j - i), nullptr);
        SIZE sz{};
        GetTextExtentPoint32W(dc, t.c_str() + i, (int)(j - i), &sz);
        x += sz.cx;
        i = j;
    }
}

// The tab strip's pills, left to right (measured with the tab font selected in `dc`).
std::vector<RECT> TabRects(HDC dc) {
    std::vector<RECT> r;
    HGDIOBJ old = SelectObject(dc, g.fTab);
    int x = S(14);
    const int top = TabsTop() + S(6), bottom = TabsTop() + S(kTabH) - S(6);
    for (const auto& t : g.model.tabs) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        r.push_back({x, top, x + sz.cx + S(20), bottom});
        x += sz.cx + S(20) + S(4);
    }
    SelectObject(dc, old);
    return r;
}

void DrawTabs(HDC dc, const RECT& rc) {
    const auto rects = TabRects(dc);
    SelectObject(dc, g.fTab);
    const bool searching = Searching();
    for (size_t i = 0; i < rects.size(); ++i) {
        const bool selected = !searching && (int)i == g.tab, dim = g.dimmed.count((int)i) > 0;
        if (selected) FillRounded(dc, rects[i], S(7), theme::kSelected, theme::kBorder);
        SetTextColor(dc, selected ? theme::kAccent : dim ? theme::kBorder : searching ? theme::kText : theme::kMuted);
        RECT t = rects[i];
        DrawTextW(dc, g.model.tabs[i].c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }
    // Ctrl+1…5 jump to a tab: the hint sits at the strip's right end.
    SelectObject(dc, g.fHint);
    SetTextColor(dc, theme::kBorder);
    RECT hr{rects.empty() ? 0 : rects.back().right, TabsTop(), rc.right - S(16), TabsTop() + S(kTabH)};
    DrawTextW(dc, L"Ctrl+1…5", -1, &hr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    FillSolid(dc, {0, TabsTop() + S(kTabH) - 1, rc.right, TabsTop() + S(kTabH)}, theme::kBorder);
}

void Paint(HDC hdc, RECT rc) {
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bb = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bb);
    HGDIOBJ oldFont = SelectObject(dc, g.fInput);
    FillSolid(dc, rc, theme::kSurface);
    SetBkMode(dc, TRANSPARENT);

    // Search input
    const int ih = S(kInputH);
    SelectObject(dc, g.fIconBig);
    SetTextColor(dc, theme::kMuted);
    RECT ir{S(18), 0, S(18) + S(24), ih};
    DrawTextW(dc, L"\xE721", 1, &ir, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    SelectObject(dc, g.fInput);
    const int tx = S(54);
    RECT qr{tx, 0, rc.right - S(18), ih};
    int caretX = tx;
    if (g.query.empty()) {
        SetTextColor(dc, theme::kMuted);
        DrawTextW(dc, g.prompt ? L"Type a name…" : g.opt.placeholder.empty() ? L"Search commands…" : g.opt.placeholder.c_str(), -1, &qr,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    } else {
        SIZE sz{};
        GetTextExtentPoint32W(dc, g.query.c_str(), (int)g.query.size(), &sz);
        bool overflow = sz.cx > RectW(qr) - S(4);
        SetTextColor(dc, theme::kText);
        DrawTextW(dc, g.query.c_str(), (int)g.query.size(), &qr,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (overflow ? DT_RIGHT : DT_LEFT));
        caretX = overflow ? qr.right : tx + sz.cx;
    }
    if (g.caretOn) FillSolid(dc, {caretX + 1, ih / 2 - S(11), caretX + 1 + std::max(1, S(2)), ih / 2 + S(11)}, theme::kAccent);
    FillSolid(dc, {0, ih, rc.right, ih + 1}, theme::kBorder);
    if (Tabbed()) DrawTabs(dc, rc);

    // Results
    const int top = ListTop() + S(kPad), rowH = S(kRowH);
    if (g.results.empty()) {
        SelectObject(dc, g.fTitle);
        SetTextColor(dc, theme::kMuted);
        RECT er{0, ListTop(), rc.right, ListTop() + ListH()};
        const std::wstring msg = g.prompt ? g.promptMessage : (Tabbed() && !Searching()) ? L"Nothing here yet" : L"No matching commands";
        DrawTextW(dc, msg.c_str(), -1, &er, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    for (int r = 0; r < VisibleRows(); ++r) {
        const int idx = g.scroll + r;
        if (idx >= (int)g.results.size()) break;
        const PaletteMatch& m = g.results[idx];
        PaletteItem created;
        if (m.item < 0) created = {-1, g.opt.createLabel + L" “" + g.query + L"”", L"↵", L"", 0xE710};
        const PaletteItem& it = m.item < 0 ? created : g.model.items[m.item];
        const bool selected = idx == g.sel;
        RECT row{S(kPad), top + r * rowH, rc.right - S(kPad), top + (r + 1) * rowH};
        const int cy = (row.top + row.bottom) / 2;
        if (selected) {
            FillRounded(dc, row, S(8), theme::kSelected);
            FillRounded(dc, {row.left, row.top + S(9), row.left + S(3), row.bottom - S(9)}, S(1), theme::kAccent);
        }

        SelectObject(dc, g.fIcon);
        SetTextColor(dc, it.pinned ? kPinnedIcon : selected ? theme::kAccent : theme::kMuted);
        RECT icr{row.left + S(10), row.top, row.left + S(34), row.bottom};
        DrawTextW(dc, &it.icon, 1, &icr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);

        int right = row.right - S(10);
        if (!it.hint.empty()) {
            SelectObject(dc, g.fHint);
            SIZE hs{};
            GetTextExtentPoint32W(dc, it.hint.c_str(), (int)it.hint.size(), &hs);
            RECT pill{right - hs.cx - S(16), cy - S(11), right, cy + S(11)};
            FillRounded(dc, pill, S(5), selected ? theme::kBorder : theme::kBgRaised);
            SetTextColor(dc, selected ? theme::kText : theme::kMuted);
            DrawTextW(dc, it.hint.c_str(), (int)it.hint.size(), &pill, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
            right = pill.left - S(12);
        }
        SelectObject(dc, g.fTitle);
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        DrawHighlighted(dc, it.title, m.pos, row.left + S(44), cy - tm.tmHeight / 2, right, selected);
    }
    if ((int)g.results.size() > kMaxRows) {  // scroll indicator
        int trackTop = top, trackH = kMaxRows * rowH;
        int thumbH = std::max(S(20), trackH * kMaxRows / (int)g.results.size());
        int thumbY = trackTop + (trackH - thumbH) * g.scroll / ((int)g.results.size() - kMaxRows);
        FillSolid(dc, {rc.right - S(4), thumbY, rc.right - S(2), thumbY + thumbH}, theme::kBorder);
    }

    // Footer
    const int fy = rc.bottom - S(kFooterH);
    FillSolid(dc, {0, fy, rc.right, fy + 1}, theme::kBorder);
    SelectObject(dc, g.fFooter);
    SetTextColor(dc, theme::kMuted);
    RECT fr{S(18), fy, rc.right - S(18), rc.bottom};
    DrawTextW(dc, g.prompt ? L"↵ save     esc cancel" : Tabbed() ? L"↑↓ navigate     ↵ run     tab switch tabs     esc close" : L"↑↓ navigate     ↵ run     esc close", -1, &fr,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    // Brand mark: A⁵ + letter-spaced eyebrow, as in the Ather identity.
    SelectObject(dc, g.fBrand);
    SetTextColor(dc, theme::kAccent);
    const std::wstring brand = L"ATHER SCREENSHOT";
    const int spacing = S(2);
    SIZE bs{};
    GetTextExtentPoint32W(dc, brand.c_str(), (int)brand.size(), &bs);
    const int bw = bs.cx + spacing * (int)brand.size();
    RECT br{fr.right - bw, fy, fr.right, rc.bottom};
    DrawSpacedText(dc, brand, br, DT_SINGLELINE | DT_VCENTER | DT_LEFT, spacing);
    const int ls = S(16);
    DrawLogo(dc, {br.left - S(8) - ls, (fy + rc.bottom) / 2 - ls / 2, br.left - S(8), (fy + rc.bottom) / 2 + ls / 2});

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBmp);
    DeleteObject(bb);
    DeleteDC(dc);
}

// ---- behaviour ----

void Refresh(bool refilter) {
    if (refilter) {
        Filter();
        Resize();
    }
    g.caretOn = true;
    SetTimer(g.hwnd, kCaretTimer, 530, nullptr);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void Pick(int idx) {
    if (idx < 0 || idx >= (int)g.results.size()) return;
    if (g.results[idx].item < 0) {
        auto create = g.opt.onCreate;
        std::wstring text = g.query;
        HidePalette(true);
        if (create) create(text);
        return;
    }
    const PaletteItem& item = g.model.items[g.results[idx].item];
    const int id = item.id;
    if (Tabbed() && !item.key.empty()) {
        g.model.mru = PaletteModel::Ran(item.key, g.model.mru);
        if (g.opt.onRan) g.opt.onRan(item.key);
    }
    auto cb = g.onPick;
    HidePalette(true);
    if (cb) cb(id);
}

int RowAt(int y) {
    int top = ListTop() + S(kPad);
    if (y < top) return -1;
    int idx = g.scroll + (y - top) / S(kRowH);
    return idx < g.scroll + VisibleRows() ? idx : -1;
}

void SelectTab(int t) {
    if (!Tabbed() || t < 0 || t >= (int)g.model.tabs.size()) return;
    g.tab = t;
    g.query.clear();
    Refresh(true);
}

int TabAt(POINT p) {
    if (!Tabbed() || p.y < TabsTop() || p.y >= TabsTop() + S(kTabH)) return -1;
    HDC dc = GetDC(g.hwnd);
    const auto rects = TabRects(dc);
    ReleaseDC(g.hwnd, dc);
    for (size_t i = 0; i < rects.size(); ++i)
        if (p.x >= rects[i].left && p.x < rects[i].right) return (int)i;
    return -1;
}

void Move(int delta) {
    int n = (int)g.results.size();
    if (!n) return;
    g.sel = ((g.sel + delta) % n + n) % n;
    EnsureVisible();
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void PasteText() {
    if (!OpenClipboard(g.hwnd)) return;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            for (; *p && g.query.size() < 200; ++p)
                if (*p >= 32) g.query += *p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    Refresh(true);
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) HidePalette(false);
            return 0;
        case WM_KEYDOWN: {
            const bool ctrl = GetKeyState(VK_CONTROL) < 0;
            switch (w) {
                case VK_ESCAPE:
                    if (!g.query.empty() && !g.prompt) {
                        g.query.clear();
                        Refresh(true);
                    } else {
                        HidePalette(true);
                    }
                    return 0;
                case VK_RETURN:
                    if (g.prompt) {
                        auto cb = std::move(g.onSubmit);
                        std::wstring text = g.query;
                        HidePalette(true);
                        if (cb) cb(text);
                    } else {
                        Pick(g.sel);
                    }
                    return 0;
                case VK_UP: Move(-1); return 0;
                case VK_DOWN: Move(1); return 0;
                case VK_TAB: {
                    const int d = GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
                    const int n = (int)g.model.tabs.size();
                    if (Tabbed() && g.query.empty()) SelectTab(((g.tab + d) % n + n) % n);  // Tab switches tabs
                    else Move(d);
                    return 0;
                }
                case VK_PRIOR: Move(-std::min(g.sel, kMaxRows)); return 0;
                case VK_NEXT: Move(std::min((int)g.results.size() - 1 - g.sel, kMaxRows)); return 0;
                case VK_BACK:
                    if (g.query.empty()) return 0;
                    if (ctrl) {
                        size_t p = g.query.find_last_not_of(L' ');
                        p = p == std::wstring::npos ? 0 : g.query.find_last_of(L' ', p);
                        g.query.erase(p == std::wstring::npos ? 0 : p + 1);
                    } else {
                        g.query.pop_back();
                    }
                    Refresh(true);
                    return 0;
                case 'K':
                    if (ctrl) HidePalette(true);
                    return 0;
                case 'V':
                    if (ctrl) PasteText();
                    return 0;
                case 'J':
                case 'N':
                    if (ctrl) Move(1);
                    return 0;
                case 'P':
                    if (ctrl) Move(-1);
                    return 0;
            }
            if (ctrl && w >= '1' && w <= '9') SelectTab((int)w - '1');  // Ctrl+1…5 jump to a tab
            return 0;
        }
        case WM_CHAR:
            if (w >= 32 && w != 127 && GetKeyState(VK_CONTROL) >= 0 && g.query.size() < 200) {
                g.query += (wchar_t)w;
                Refresh(true);
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (p.x == g.lastMouse.x && p.y == g.lastMouse.y) return 0;  // ignore synthetic moves after scrolling
            g.lastMouse = p;
            int r = RowAt(p.y);
            if (r >= 0 && r != g.sel) {
                g.sel = r;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (const int t = TabAt({GET_X_LPARAM(l), GET_Y_LPARAM(l)}); t >= 0) {
                SelectTab(t);
                return 0;
            }
            int r = RowAt(GET_Y_LPARAM(l));
            if (r >= 0) Pick(r);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int maxScroll = std::max(0, (int)g.results.size() - kMaxRows);
            g.scroll = std::clamp(g.scroll + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1), 0, maxScroll);
            g.sel = std::clamp(g.sel, g.scroll, g.scroll + kMaxRows - 1);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_TIMER:
            if (w == kCaretTimer) {
                g.caretOn = !g.caretOn;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            Paint(dc, rc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_DPICHANGED: return 0;  // we size ourselves for the target monitor
    }
    return DefWindowProcW(h, m, w, l);
}

void EnsureWindow() {
    if (g.hwnd) return;
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    g.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"AtherScreenshot", WS_POPUP, 0, 0, 1, 1,
                             nullptr, nullptr, wc.hInstance, nullptr);
    PrepareChromeless(g.hwnd, true);
    ExcludeFromCapture(g.hwnd);  // never appears in captures or recordings
}

void Present();

}  // namespace

void ShowPalette(std::vector<PaletteItem> items, std::function<void(int)> onPick, const PaletteOptions& options) {
    EnsureWindow();
    if (IsWindowVisible(g.hwnd)) {
        HidePalette(true);
        return;
    }
    g.prompt = false;
    g.onSubmit = nullptr;
    g.model = PaletteModel{std::move(items), options.tabs, options.mru, options.recentTab};
    g.tab = g.model.OpenTab();
    g.onPick = std::move(onPick);
    g.opt = options;
    g.query.clear();
    Present();
}

void ShowTextPrompt(const std::wstring& message, const std::wstring& initial, std::function<void(std::wstring)> onSubmit) {
    EnsureWindow();
    if (IsWindowVisible(g.hwnd)) HidePalette(false);
    g.prompt = true;
    g.promptMessage = message;
    g.onSubmit = std::move(onSubmit);
    g.model = {};
    g.onPick = nullptr;
    g.opt = {};
    g.query = initial;
    Present();
}

namespace {
void Present() {
    HWND fg = GetForegroundWindow();
    g.prevForeground = (fg && fg != g.hwnd) ? fg : nullptr;  // may be our own editor window
    Filter();

    POINT pt;
    GetCursorPos(&pt);
    float s = DpiScaleAt(pt);
    if (s != g.scale) {
        g.scale = s;
        RebuildFonts();
    }
    RECT mon = MonitorRectAt(pt, true);
    int w = S(kWidth);
    SetWindowPos(g.hwnd, HWND_TOPMOST, mon.left + (RectW(mon) - w) / 2, mon.top + RectH(mon) / 5, w, TotalH(),
                 SWP_NOACTIVATE);
    GetCursorPos(&g.lastMouse);
    ScreenToClient(g.hwnd, &g.lastMouse);
    g.caretOn = true;
    SetTimer(g.hwnd, kCaretTimer, 530, nullptr);
    InvalidateRect(g.hwnd, nullptr, FALSE);
    ShowWithoutFlash(g.hwnd, true);
}
}  // namespace

void HidePalette(bool restoreFocus) {
    if (!g.hwnd || !IsWindowVisible(g.hwnd) || g.hiding) return;
    g.hiding = true;
    KillTimer(g.hwnd, kCaretTimer);
    ShowWindow(g.hwnd, SW_HIDE);
    if (restoreFocus && g.prevForeground && IsWindow(g.prevForeground)) SetForegroundWindow(g.prevForeground);
    g.hiding = false;
}

bool PaletteVisible() { return g.hwnd && IsWindowVisible(g.hwnd); }

BitmapPtr PaletteSnapshot(std::vector<PaletteItem> items, const PaletteOptions& options, const std::wstring& query, int tab,
                          std::vector<std::wstring>* rows) {
    if (PaletteVisible()) return nullptr;
    const State saved = g;  // the window keeps its state; the snapshot borrows the drawing code
    g.hwnd = nullptr;
    g.prompt = false;
    g.model = PaletteModel{std::move(items), options.tabs, options.mru, options.recentTab};
    g.opt = options;
    g.tab = tab >= 0 ? tab : g.model.OpenTab();
    g.query = query;
    g.caretOn = false;
    g.scale = 1;
    g.fInput = g.fTitle = g.fHint = g.fIcon = g.fIconBig = g.fFooter = g.fBrand = g.fTab = nullptr;
    RebuildFonts();
    Filter();
    if (rows)
        for (const auto& m : g.results) rows->push_back(m.item < 0 ? L"+" : g.model.items[m.item].title);
    auto img = Bitmap::Create(S(kWidth), TotalH());
    {
        HDC screen = GetDC(nullptr);
        MemDC dc(img->Handle(), screen);
        Paint(dc, {0, 0, img->Width(), img->Height()});
        ReleaseDC(nullptr, screen);
    }
    for (uint32_t* p = img->Bits(), *e = p + (size_t)img->Width() * img->Height(); p < e; ++p) *p |= 0xFF000000u;
    for (HFONT f : {g.fInput, g.fTitle, g.fHint, g.fIcon, g.fIconBig, g.fFooter, g.fBrand, g.fTab}) DeleteObject(f);
    g = saved;
    return img;
}

}  // namespace ather
