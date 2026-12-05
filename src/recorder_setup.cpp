#include "recorder_setup.h"

#include <dwmapi.h>
#include <objbase.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>

#include "meeting_store.h"
#include "meetings_window.h"
#include "neo_collector.h"
#include "output.h"
#include "selftest.h"

namespace ather {

namespace {

constexpr wchar_t kClass[] = L"AtherRecorderSetup";
constexpr UINT_PTR kWaitTimer = 1;

enum class Hit { None, Primary, Secondary, Row };

struct Button {
    RECT r{};
    Hit hit = Hit::None;
    int row = -1;
};

class Setup {
public:
    HWND hwnd = nullptr;
    float s = 1;
    bool snapshot = false;
    RecorderSetupStep step = RecorderSetupStep::Ready;
    std::vector<NeoFound> found;
    int chosen = 0;
    std::wstring name, serial, problemTitle, problemDetail, takeId;
    double started = 0;
    bool receiving = false;
    int generation = 0;  // results of an older search or connection are dropped
    std::shared_ptr<NeoLink> link;
    std::vector<Button> buttons;
    HFONT fTitle = nullptr, fBody = nullptr, fBold = nullptr, fSmall = nullptr, fIcon = nullptr;
    int hover = -1;

    int S(double v) const { return (int)std::lround(v * s); }

    void Fonts() {
        FreeFonts();
        fTitle = MakeFont(S(19), FW_SEMIBOLD);
        fBody = MakeFont(S(13));
        fBold = MakeFont(S(13.5), FW_SEMIBOLD);
        fSmall = MakeFont(S(11.5));
        fIcon = MakeFont(S(16), FW_NORMAL, L"Segoe Fluent Icons");
    }
    void FreeFonts() {
        for (HFONT* f : {&fTitle, &fBody, &fBold, &fSmall, &fIcon, &smallIcon})
            if (*f) {
                DeleteObject(*f);
                *f = nullptr;
            }
    }

    void Invalidate() {
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
    }

    // ---------- what it does ----------

    void Search() {
        const int gen = ++generation;
        found.clear();
        step = RecorderSetupStep::Searching;
        Invalidate();
        if (snapshot) return;
        if (!link) link = std::make_shared<NeoLink>();
        auto l = link;
        std::thread([l, gen] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const NeoError ready = NeoLink::Ready();
            std::vector<NeoFound> list;
            if (ready == NeoError::None)
                list = l->Scan(6, [gen](const std::vector<NeoFound>& sofar) {
                    RunOnUi([gen, sofar] {
                        if (Setup* w = Instance(); w && w->generation == gen && w->step == RecorderSetupStep::Searching) {
                            w->found = sofar;
                            w->Invalidate();
                        }
                    });
                });
            RunOnUi([gen, ready, list] {
                Setup* w = Instance();
                if (!w || w->generation != gen) return;
                w->found = list;
                w->chosen = 0;
                if (ready == NeoError::NoBluetooth) {
                    w->Problem(L"This PC has no Bluetooth LE", NeoErrorText(ready));
                } else if (ready == NeoError::BluetoothOff) {
                    w->Problem(L"Bluetooth is off", L"Turn Bluetooth on in Settings › Bluetooth & devices, then try again.");
                } else if (list.empty()) {
                    w->Problem(L"No Boya Notra Neo found", L"Check the list above, press the Record button once to wake it, and try again.");
                } else {
                    w->step = RecorderSetupStep::Pick;
                    w->Invalidate();
                }
            });
            CoUninitialize();
        }).detach();
    }

    void Problem(const std::wstring& title, const std::wstring& detail) {
        problemTitle = title;
        problemDetail = detail;
        step = RecorderSetupStep::Problem;
        Invalidate();
    }

    void Connect() {
        if (chosen < 0 || chosen >= (int)found.size() || snapshot) return;
        const uint64_t address = found[(size_t)chosen].address;
        const int gen = ++generation;
        step = RecorderSetupStep::Connecting;
        Invalidate();
        const bool wasCollecting = NeoHasDevice() && NeoCollecting();
        NeoStop(false);  // one connection to a recorder at a time
        link.reset();    // the scanning link; the connection gets its own
        std::thread([gen, address, wasCollecting] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto l = std::make_shared<std::unique_ptr<NeoLink>>(std::make_unique<NeoLink>());
            NeoError err = NeoError::None;
            const bool ok = (*l)->Connect(address, 20, &err);
            RunOnUi([gen, ok, l, wasCollecting] {
                Setup* w = Instance();
                if (!ok || !w || w->generation != gen) {
                    if (wasCollecting) NeoStart(true);  // the recorder set up before goes on as it was
                    if (w && w->generation == gen)
                        w->Problem(L"Couldn't connect to it",
                                   L"Close the Boya app on your phone (or turn the phone's Bluetooth off): the Neo talks to one device at a time. "
                                   L"Then try again.");
                    return;
                }
                w->name = (*l)->name.empty() ? L"Boya Notra Neo" : (*l)->name;
                w->serial = (*l)->serial;
                w->started = NowSeconds();
                NeoAdopt(std::move(*l));  // this PC's recorder from now on, collecting through this connection
                w->step = RecorderSetupStep::Test;
                SetTimer(w->hwnd, kWaitTimer, 500, nullptr);
                w->Invalidate();
            });
            CoUninitialize();
        }).detach();
    }

    // The test step: a recording that arrived after connecting, for up to 600 s.
    void Tick() {
        if (step != RecorderSetupStep::Test) {
            KillTimer(hwnd, kWaitTimer);
            return;
        }
        const bool r = NeoCurrentPhase() == NeoPhase::Receiving;
        if (r != receiving) {
            receiving = r;
            Invalidate();
        }
        if (NeoLastTakeTime() >= started && !NeoLastTakeId().empty()) {
            takeId = NeoLastTakeId();
            step = RecorderSetupStep::Done;
            KillTimer(hwnd, kWaitTimer);
            Invalidate();
        } else if (NowSeconds() - started > 600) {
            step = RecorderSetupStep::Done;
            KillTimer(hwnd, kWaitTimer);
            Invalidate();
        }
    }

    void Click(Hit h, int row) {
        switch (step) {
            case RecorderSetupStep::Ready:
            case RecorderSetupStep::Problem:
                if (h == Hit::Primary) Search();
                if (h == Hit::Secondary) DestroyWindow(hwnd);
                break;
            case RecorderSetupStep::Pick:
                if (h == Hit::Row) chosen = row;
                if (h == Hit::Primary) Connect();
                if (h == Hit::Secondary) Search();
                Invalidate();
                break;
            case RecorderSetupStep::Test:
                if (h == Hit::Secondary) {
                    step = RecorderSetupStep::Done;
                    Invalidate();
                }
                break;
            case RecorderSetupStep::Done:
                if (h == Hit::Secondary && !takeId.empty()) ShowMeetingsWindow(takeId);
                if (h == Hit::Primary || h == Hit::Secondary) DestroyWindow(hwnd);
                break;
            default: break;
        }
    }

    static Setup* Instance();

    // ---------- drawing ----------

    void Text(HDC dc, const std::wstring& t, RECT r, HFONT f, COLORREF c, UINT flags = DT_LEFT | DT_TOP | DT_WORDBREAK) {
        SelectObject(dc, f);
        SetTextColor(dc, c);
        DrawTextW(dc, t.c_str(), -1, &r, flags | DT_NOPREFIX);
    }
    int TextHeight(HDC dc, const std::wstring& t, int width, HFONT f) {
        SelectObject(dc, f);
        RECT r{0, 0, width, 0};
        DrawTextW(dc, t.c_str(), -1, &r, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        return r.bottom;
    }

    void AddButton(HDC dc, const std::wstring& label, RECT r, Hit h, bool accent, bool enabled = true) {
        FillRounded(dc, r, S(8), accent ? theme::kAccent : theme::kBgRaised, accent ? theme::kAccent : theme::kBorder);
        Text(dc, label, r, fBold, !enabled ? theme::kMuted : accent ? theme::kOnAccent : theme::kText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (enabled) buttons.push_back({r, h, -1});
    }

    // Buttons bottom right: the primary on the right.
    void Footer(HDC dc, int w, int h, const std::wstring& primary, const std::wstring& secondary, bool primaryEnabled = true) {
        const int bh = S(34), y = h - S(24) - bh;
        int x = w - S(28);
        auto width = [&](const std::wstring& t) {
            SelectObject(dc, fBold);
            SIZE sz{};
            GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
            return sz.cx + S(36);
        };
        if (!primary.empty()) {
            const int bw = width(primary);
            AddButton(dc, primary, {x - bw, y, x, y + bh}, Hit::Primary, true, primaryEnabled);
            x -= bw + S(10);
        }
        if (!secondary.empty()) {
            const int bw = width(secondary);
            AddButton(dc, secondary, {x - bw, y, x, y + bh}, Hit::Secondary, false);
        }
    }

    // One line with an icon in front.
    int Check(HDC dc, int x, int y, int w, wchar_t icon, const std::wstring& t) {
        Text(dc, std::wstring(1, icon), {x, y, x + S(24), y + S(22)}, fIcon, theme::kAccent, DT_LEFT | DT_TOP | DT_SINGLELINE);
        const int th = TextHeight(dc, t, w - S(34), fBody);
        Text(dc, t, {x + S(34), y, x + w, y + th}, fBody, theme::kText);
        return y + std::max(th, S(22)) + S(12);
    }

    void Bars(HDC dc, int x, int bottom, int bars) {
        for (int i = 0; i < 4; ++i) {
            const int bh = S(5 + i * 3);
            const RECT b{x + i * S(6), bottom - bh, x + i * S(6) + S(4), bottom};
            FillRounded(dc, b, S(1), i < bars ? theme::kAccent : theme::kBorder);
        }
    }

    void Paint(HDC dc, int w, int h) {
        buttons.clear();
        RECT all{0, 0, w, h};
        HBRUSH bg = CreateSolidBrush(theme::kBg);
        FillRect(dc, &all, bg);
        DeleteObject(bg);
        SetBkMode(dc, TRANSPARENT);
        const int pad = S(28);
        int y = S(24);
        Text(dc, L"Connect your Boya Notra Neo", {pad, y, w - pad, y + S(28)}, fTitle, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
        y += S(30);
        Text(dc, L"Its recordings come to this PC over Bluetooth and open in Meetings.", {pad, y, w - pad, y + S(20)}, fBody, theme::kMuted,
             DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        y += S(34);
        // The stepper: Get ready → Pick yours → Test.
        const int current = step == RecorderSetupStep::Ready || step == RecorderSetupStep::Searching || step == RecorderSetupStep::Problem ? 0
                            : step == RecorderSetupStep::Pick || step == RecorderSetupStep::Connecting                             ? 1
                                                                                                                                   : 2;
        const wchar_t* steps[] = {L"Get ready", L"Pick yours", L"Test"};
        int x = pad;
        for (int i = 0; i < 3; ++i) {
            const RECT dot{x, y, x + S(20), y + S(20)};
            const bool done = i < current || step == RecorderSetupStep::Done;
            FillRounded(dc, dot, S(10), i <= current || done ? theme::kAccent : theme::kBgRaised, i <= current || done ? theme::kAccent : theme::kBorder);
            if (done) {
                Text(dc, L"\xE73E", dot, SmallIcon(), theme::kOnAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);  // a check mark
            } else {
                Text(dc, std::to_wstring(i + 1), dot, fSmall, i <= current ? theme::kOnAccent : theme::kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            Text(dc, steps[i], {x + S(26), y, x + S(120), y + S(20)}, i == current ? fBold : fBody, i == current ? theme::kText : theme::kMuted,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            x += S(140);
        }
        y += S(40);
        HPEN pen = CreatePen(PS_SOLID, 1, theme::kBorder);
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, pad, y, nullptr);
        LineTo(dc, w - pad, y);
        SelectObject(dc, old);
        DeleteObject(pen);
        y += S(22);
        const int cw = w - 2 * pad;

        switch (step) {
            case RecorderSetupStep::Ready:
                y = Check(dc, pad, y, cw, L'\xE7E8', L"Turn the recorder on and keep it near this PC.");
                y = Check(dc, pad, y, cw, L'\xE88E', L"Unplug its USB cable: on USB it switches Bluetooth off.");
                y = Check(dc, pad, y, cw, L'\xE8EA', L"Close the Boya app on your phone, or turn the phone's Bluetooth off. The Neo talks to one device at a time.");
                Footer(dc, w, h, L"Find my recorder", L"Cancel");
                break;
            case RecorderSetupStep::Searching:
                Text(dc, found.empty() ? L"Looking for Boya Notra Neo recorders…" : L"Found " + std::to_wstring(found.size()) + L". Still looking…",
                     {pad, y, w - pad, y + S(22)}, fBold, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(34);
                PaintList(dc, pad, y, cw, false);
                break;
            case RecorderSetupStep::Pick: {
                Text(dc, found.size() == 1 ? L"Found your recorder." : L"Found " + std::to_wstring(found.size()) + L" recorders. Which one is yours?",
                     {pad, y, w - pad, y + S(22)}, fBold, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(26);
                if (found.size() > 1) {
                    const std::wstring hint = L"The closest is at the top. Not sure? Hold yours right next to this PC and scan again.";
                    const int th = TextHeight(dc, hint, cw, fSmall);
                    Text(dc, hint, {pad, y, w - pad, y + th}, fSmall, theme::kMuted);
                    y += th + S(8);
                }
                y += S(6);
                PaintList(dc, pad, y, cw, true);
                Footer(dc, w, h, L"Use this recorder", L"Scan again", chosen >= 0);
                break;
            }
            case RecorderSetupStep::Connecting:
                Text(dc, L"Connecting…", {pad, y, w - pad, y + S(22)}, fBold, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                Text(dc, L"Keep the recorder near this PC.", {pad, y + S(26), w - pad, y + S(46)}, fBody, theme::kMuted, DT_LEFT | DT_TOP | DT_SINGLELINE);
                break;
            case RecorderSetupStep::Test: {
                Text(dc, L"Connected to " + (name.empty() ? std::wstring(L"Boya Notra Neo") : name), {pad, y, w - pad, y + S(22)}, fBold, theme::kText,
                     DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(24);
                if (!serial.empty()) {
                    Text(dc, L"Serial " + serial, {pad, y, w - pad, y + S(18)}, fSmall, theme::kMuted, DT_LEFT | DT_TOP | DT_SINGLELINE);
                    y += S(20);
                }
                y += S(14);
                Text(dc, L"Now make a short test recording on it:", {pad, y, w - pad, y + S(22)}, fBold, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(32);
                const wchar_t* steps3[] = {L"Hold the Record button until it vibrates once.", L"Say a few words.",
                                           L"Hold the Record button until it vibrates twice."};
                for (int i = 0; i < 3; ++i) {
                    const RECT n{pad, y, pad + S(22), y + S(22)};
                    FillRounded(dc, n, S(11), theme::kBgRaised, theme::kBorder);
                    Text(dc, std::to_wstring(i + 1), n, fSmall, theme::kText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    Text(dc, steps3[i], {pad + S(34), y + S(2), w - pad, y + S(24)}, fBody, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                    y += S(32);
                }
                y += S(10);
                Text(dc, receiving ? L"Receiving it…" : L"Waiting for the recording…", {pad, y, w - pad, y + S(20)}, fBody,
                     receiving ? theme::kAccent : theme::kMuted, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(26);
                Text(dc, L"The serial number on the back should match, if you want to be sure it's yours.", {pad, y, w - pad, y + S(36)}, fSmall,
                     theme::kMuted);
                Footer(dc, w, h, L"", L"Skip the test");
                break;
            }
            case RecorderSetupStep::Done:
                Text(dc, !takeId.empty() ? L"It works: your test recording is in Meetings." : L"You're set up.", {pad, y, w - pad, y + S(26)}, fTitle,
                     theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(42);
                y = Check(dc, pad, y, cw, L'\xE896',
                          L"While Ather Screenshot is running, each recording you stop on the Neo lands in Meetings, transcribed on this PC.");
                y = Check(dc, pad, y, cw, L'\xE7C9', L"Want the Boya app back? Pause the recorder in the Meetings window or with the palette.");
                y = Check(dc, pad, y, cw, L'\xE72E', L"Only this recorder: other Neos nearby are left alone.");
                Footer(dc, w, h, L"Done", takeId.empty() ? L"" : L"Open the recording");
                break;
            case RecorderSetupStep::Problem: {
                Text(dc, problemTitle, {pad, y, w - pad, y + S(24)}, fBold, theme::kText, DT_LEFT | DT_TOP | DT_SINGLELINE);
                y += S(28);
                const int th = TextHeight(dc, problemDetail, cw, fBody);
                Text(dc, problemDetail, {pad, y, w - pad, y + th}, fBody, theme::kMuted);
                y += th + S(18);
                if (!found.empty()) PaintList(dc, pad, y, cw, false);
                Footer(dc, w, h, L"Try again", L"Cancel");
                break;
            }
        }
    }

    HFONT smallIcon = nullptr;
    HFONT SmallIcon() {
        if (!smallIcon) smallIcon = MakeFont(S(11), FW_NORMAL, L"Segoe Fluent Icons");
        return smallIcon;
    }

    void PaintList(HDC dc, int x, int y, int w, bool pickable) {
        const int rh = S(52);
        for (size_t i = 0; i < found.size() && i < 4; ++i) {
            const RECT r{x, y, x + w, y + rh - S(6)};
            const bool on = pickable && (int)i == chosen;
            FillRounded(dc, r, S(9), on ? theme::kSelected : theme::kSurface, on ? theme::kAccent : theme::kBorder);
            Text(dc, L"Boya Notra Neo", {r.left + S(14), r.top + S(6), r.right - S(80), r.top + S(24)}, fBold, theme::kText,
                 DT_LEFT | DT_TOP | DT_SINGLELINE);
            if (i == 0 && found.size() > 1) {
                SelectObject(dc, fBold);
                SIZE sz{};
                GetTextExtentPoint32W(dc, L"Boya Notra Neo", 14, &sz);
                const RECT badge{r.left + S(22) + sz.cx, r.top + S(8), r.left + S(22) + sz.cx + S(56), r.top + S(24)};
                FillRounded(dc, badge, S(8), theme::kAccent);
                Text(dc, L"Closest", badge, fSmall, theme::kOnAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            Text(dc, neo::DistanceLabel(found[i].rssi), {r.left + S(14), r.top + S(26), r.right - S(80), r.bottom}, fSmall, theme::kMuted,
                 DT_LEFT | DT_TOP | DT_SINGLELINE);
            Bars(dc, r.right - S(40), r.top + S(30), found[i].Bars());
            if (pickable) buttons.push_back({r, Hit::Row, (int)i});
            y += rh;
        }
    }

    ~Setup() {
        FreeFonts();
        if (smallIcon) DeleteObject(smallIcon);
    }
};

Setup* g_setup = nullptr;
Setup* Setup::Instance() { return g_setup; }

LRESULT CALLBACK SetupProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Setup* w = g_setup;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            if (w) w->Paint(mem, rc.right, rc.bottom);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONUP: {
            if (!w) break;
            const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            for (const auto& b : w->buttons)
                if (PtInRect(&b.r, p)) {
                    w->Click(b.hit, b.row);
                    break;
                }
            return 0;
        }
        case WM_SETCURSOR:
            if (w && LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(h, &p);
                for (const auto& b : w->buttons)
                    if (PtInRect(&b.r, p)) {
                        SetCursor(LoadCursorW(nullptr, IDC_HAND));
                        return TRUE;
                    }
            }
            break;
        case WM_KEYDOWN:
            if (!w) break;
            if (wp == VK_ESCAPE) DestroyWindow(h);
            if (wp == VK_RETURN) w->Click(Hit::Primary, -1);
            if (w->step == RecorderSetupStep::Pick && (wp == VK_UP || wp == VK_DOWN) && !w->found.empty()) {
                w->chosen = std::clamp(w->chosen + (wp == VK_DOWN ? 1 : -1), 0, (int)std::min<size_t>(w->found.size(), 4) - 1);
                w->Invalidate();
            }
            return 0;
        case WM_TIMER:
            if (w && wp == kWaitTimer) w->Tick();
            return 0;
        case WM_DPICHANGED: {
            if (w) {
                w->s = HIWORD(wp) / 96.f;
                w->Fonts();
            }
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_DESTROY:
            if (w) {
                ++w->generation;  // a search or connection still running reports to nobody
                KillTimer(h, kWaitTimer);
                g_setup = nullptr;
                delete w;
            }
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

void ShowRecorderSetup() {
    if (g_setup && g_setup->hwnd) {
        ShowWindow(g_setup->hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(g_setup->hwnd);
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = SetupProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }
    auto* w = new Setup();
    g_setup = w;
    POINT pt;
    GetCursorPos(&pt);
    const UINT dpi = GetDpiForSystem();
    w->s = dpi / 96.f;
    w->Fonts();
    const int ww = w->S(520), wh = w->S(500);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    const int x = (mi.rcWork.left + mi.rcWork.right - ww) / 2, y = (mi.rcWork.top + mi.rcWork.bottom - wh) / 2;
    w->hwnd = CreateWindowExW(0, kClass, L"Connect your voice recorder", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, x, y, ww, wh,
                              nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!w->hwnd) {
        g_setup = nullptr;
        delete w;
        return;
    }
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(w->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    if (const UINT d = GetDpiForWindow(w->hwnd); d && d != dpi) {
        w->s = d / 96.f;
        w->Fonts();
    }
    // The client area at 520×500.
    RECT rc{0, 0, w->S(520), w->S(500)};
    AdjustWindowRectExForDpi(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0, GetDpiForWindow(w->hwnd));
    SetWindowPos(w->hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(w->hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(w->hwnd);
}

BitmapPtr RecorderSetupSnapshot(RecorderSetupStep step, const std::vector<NeoFound>& found, float scale) {
    Setup w;
    w.snapshot = true;
    w.s = scale;
    w.Fonts();
    w.step = step;
    w.found = found;
    w.name = L"Boya Notra Neo";
    w.serial = L"BN2412000731";
    w.problemTitle = L"No Boya Notra Neo found";
    w.problemDetail = L"Check the list above, press the Record button once to wake it, and try again.";
    if (step == RecorderSetupStep::Done) w.takeId = L"x";
    const int width = w.S(520), height = w.S(500);
    auto bmp = Bitmap::Create(width, height);
    {
        MemDC dc(bmp->Handle());
        w.Paint(dc, width, height);
    }
    for (int i = 0, n = bmp->Width() * bmp->Height(); i < n; ++i) bmp->Bits()[i] |= 0xFF000000;
    return bmp;
}

// Each step drawn (RecorderSnapshot on the Mac); written to ATHER_TEST_OUT as ui-recorder-<step>.png.
ATHER_TEST(recorder_setup_snapshots) {
    const std::vector<NeoFound> found{{0xA1, -48}, {0xB2, -71}, {0xC3, -86}};
    const std::pair<RecorderSetupStep, const wchar_t*> steps[] = {
        {RecorderSetupStep::Ready, L"ready"}, {RecorderSetupStep::Pick, L"pick"}, {RecorderSetupStep::Test, L"test"},
        {RecorderSetupStep::Done, L"done"},   {RecorderSetupStep::Problem, L"problem"}};
    wchar_t out[MAX_PATH];
    const bool save = GetEnvironmentVariableW(L"ATHER_TEST_OUT", out, MAX_PATH) > 0;
    for (const auto& [step, name] : steps) {
        const auto pic = RecorderSetupSnapshot(step, step == RecorderSetupStep::Problem ? std::vector<NeoFound>{} : found, 1);
        CHECK(pic && pic->Width() == 520 && pic->Height() == 500);
        // Something lime (a button or the stepper) was drawn.
        bool lime = false;
        for (int i = 0, n = pic->Width() * pic->Height(); i < n && !lime; ++i) lime = (pic->Bits()[i] & 0xFFFFFF) == 0xD4FF00;
        CHECK(lime);
        if (pic && save) CHECK(SavePng(*pic, std::wstring(out) + L"\\ui-recorder-" + name + L".png"));
    }
    CHECK(RecorderSetupSnapshot(RecorderSetupStep::Pick, found, 1.5f)->Width() == 780);
}

}  // namespace ather
