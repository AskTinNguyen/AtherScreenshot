#pragma once
#include "common.h"
#include "palette_model.h"

namespace ather {

struct PaletteOptions {
    std::wstring placeholder;  // empty: "Search commands…"
    // When set, typed text that matches no item exactly is offered as "<createLabel> “text”" (e.g. a new tag).
    std::wstring createLabel;
    std::function<void(std::wstring text)> onCreate;
    // Tabs (the main palette only): titles, which one lists recently run items, and the recently run keys. Other
    // palettes pass none and keep their items' order. `onRan` gets an item's key when it is run from the palette.
    std::vector<std::wstring> tabs;
    int recentTab = -1;
    std::vector<std::wstring> mru;
    std::function<void(const std::wstring& key)> onRan;
};

// Raycast-style launcher. Fuzzy search, ↑/↓, Enter, Esc; Ctrl+K toggles it closed.
// Calling while visible hides it (toggle). `onPick` runs after the palette is hidden.
void ShowPalette(std::vector<PaletteItem> items, std::function<void(int id)> onPick, const PaletteOptions& options = {});
// Same window as a single-line text prompt: Enter submits the text, Esc cancels.
void ShowTextPrompt(const std::wstring& message, const std::wstring& initial, std::function<void(std::wstring)> onSubmit);
void HidePalette(bool restoreFocus);
bool PaletteVisible();
// The palette drawn offscreen at 100% (tests and snapshots): the rows shown for `query` on `tab` (-1: the opening tab).
BitmapPtr PaletteSnapshot(std::vector<PaletteItem> items, const PaletteOptions& options, const std::wstring& query, int tab = -1,
                          std::vector<std::wstring>* rows = nullptr);

}  // namespace ather
