#pragma once
#include "common.h"

namespace ather {

class Settings;

struct SettingsUiHotkey {
    std::wstring key, title, defaultValue;
};

// A row with a button (the AI apps to connect): its label and hint, the button's text, and what it does.
struct SettingsUiAction {
    std::wstring label, hint, button;
    std::function<void()> press;  // nullptr: the button shows a state only
};

struct SettingsUiHost {
    Settings* settings = nullptr;
    HICON icon = nullptr;
    std::vector<SettingsUiHotkey> hotkeys;
    std::function<void()> changed;                                  // a value was written: reload quietly
    std::function<void(bool)> suspendHotkeys;                       // while recording a new shortcut
    std::function<std::wstring(const std::wstring&)> hotkeyStatus;  // "" or why a shortcut isn't active
    std::function<bool()> getStartup;
    std::function<void(bool)> setStartup;
    std::function<void()> openQuickPrompts;
    // The voice recorder (Boya Notra Neo): its name ("" before one is set up) and status line, setup and forget.
    std::function<std::wstring()> recorderName;
    std::function<std::wstring()> recorderStatus;
    std::function<void()> setUpRecorder;
    std::function<void()> forgetRecorder;
    // Settings › AI agents › Connect your AI apps (asked again after each button press).
    std::function<std::vector<SettingsUiAction>()> agentApps;
};

// Native settings window: search, toggles, choices, inline text/number fields, folder picker and a
// shortcut recorder. Every change is saved immediately (settings.ini stays the storage format).
void ShowSettingsWindow(const SettingsUiHost& host);
// The settings window searched for `query`, painted into a picture without showing it (tests and snapshots), and the
// rows it shows (headers too). Null while the window is open.
BitmapPtr SettingsSnapshot(const SettingsUiHost& host, const std::wstring& query, std::vector<std::wstring>* shown = nullptr);

}  // namespace ather
