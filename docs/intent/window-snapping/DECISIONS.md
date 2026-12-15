# Window Snapping: Decisions Made on Your Behalf

You asked (2026-12-15) for Ather Screenshot to have Magnet's features, and to build, validate, merge and publish without
asking. These are the calls I made for you: what I chose, why, and how to change it. The spec is [prompt.md](prompt.md);
your prompt is in [log.md](log.md).

## Scope

**D1. The Mac app only.**
- **Why:** Magnet is a Mac app, and Windows 11 has Snap built in. The Windows build stays at 0.0.2.16.

**D2. The same model as Magnet: a grid, areas and trigger areas.**
- A layout is a rectangle on a 24 × 12 grid (12 × 24 on portrait displays), with its own places to drop a window.
- **Why:** it's what Magnet 3 uses, so a Magnet setup carries over exactly. Positions, trigger areas and shortcuts were
  taken as facts from the copy on your Mac; no code or artwork.
- **One difference:** Magnet's trigger area for Center Two Thirds lies a little above the bottom edge. Here the drag has to
  touch an edge first, so dropping a window near the bottom of the screen doesn't snap it by accident.

**D3. Left out: iCloud sync and "keep on top".**
- iCloud needs an entitlement that an ad-hoc signed app can't have. Layouts are one file you can save and open instead.
- Keeping other apps' windows on top is switched off in Magnet too, and macOS has no public way to do it.

## Shortcuts

**D4. Arrows, ↩, C and ⌫ on ⌃⌥ as in Magnet; the letters on ⌃⌥⇧.**
- **Why:** ⌃⌥U, K, E, G and T already upload, open the palette, annotate, record a GIF and read text. Nothing you use today
  changed.
- **Change it:** Window layouts… › Setup › **Use Magnet's shortcuts…** switches to Magnet's exact keys and moves those five
  captures to ⌃⌥⇧.

**D5. On by default, quiet until Accessibility is allowed.**
- You already allow it for QuickPrompts, so it works as soon as the update is in. For someone who doesn't, no shortcut is
  taken and no prompt appears.
- **Change it:** Settings › Windows.

**D6. A capture's or prompt's shortcut wins over a layout's.** The layouts window shows which shortcut is taken, and by what.

## Living with others

**D7. Paused while Magnet or another window manager runs.**
- **Why:** two of them would move every window twice. Magnet is set to open at login on your Mac but wasn't running, so
  after a restart these layouts pause until you quit it. The layouts window says so and has a Quit button.
- **What I didn't do:** quit, uninstall or change Magnet, or import its setup for you. That's one click:
  Window layouts… › Setup › **Import from Magnet…**

**D8. When macOS tiles the same drag, the layout wins, and ⌥ leaves the window to macOS.**
- macOS 15 and later tile windows dragged to an edge (you have that turned off) or dragged with ⌥. If both react to one
  drop, the window is put in its layout after macOS is done, and a notice says where to turn macOS's off.

**D9. Dragging is followed with event monitors that only listen,** not an event tap.
- **Why:** an event tap needs the Input Monitoring permission too, and can slow a drag down. Trade-off: the pointer can't be
  held at an edge between two displays.

## Additions (you asked for anything that makes it richer)

**D10.** A gap between windows; how close to an edge a drag snaps; apps to leave alone; ready-made columns, sixths and
eighths; the layouts in the ⌘K palette (a new Windows tab, so ⌘1–6); `AtherScreenshot snap <layout>` and
`atherscreenshot://snap` links (links ask first, as before); and two tools for AI agents, `list_window_layouts` and
`arrange_window`, which are good for testing a game at an exact size.

## Testing and release

**D11. A live check is part of the app: `--snap-check`.** Unit tests can't move another app's window. It opens test windows
over a plain backdrop, posts real mouse and key events and measures where the windows land. It waits until the Mac is idle
and only presses on its own windows.

**D12. Build 0.0.2.17, Mac only.** The version people see stays 0.0.2.
