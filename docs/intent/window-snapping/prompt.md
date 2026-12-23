# Window Snapping: Arrange Windows Like Magnet (Mac)

- Rev: 1
- Status: completed
- Area: macOS
- Owner: AskTinNguyen
- Skill: `none`
- Branch: `intent/window-snapping`
- Started: 2026-12-15

## Goal

Ather Screenshot arranges windows the way Magnet does (L-1): drag a window to an edge or corner, press a shortcut, or pick
from a menu, and it takes that part of the screen. What "the way Magnet does" means was taken from Magnet 3.0.7's website,
App Store page and the default command list of the copy installed on the owner's Mac (positions, shortcuts and trigger
areas only; no code or artwork).

## Non-Goals

- **Windows.** Magnet is a Mac app, and Windows 11 has Snap built in.
- **iCloud sync.** It needs an entitlement an ad-hoc signed app can't have. Layouts are one JSON file that can be exported
  and imported instead.
- **Keeping other apps' windows on top.** It's switched off in Magnet too, and macOS has no public way to do it.

## Decisions

Made on the owner's behalf (L-1); the reasons are in [DECISIONS.md](DECISIONS.md).

- **D1: same grid.** A layout is a rectangle on a 24 × 12 grid (12 × 24 on portrait displays), with its own trigger areas.
- **D2: shortcuts.** Arrows, ↩, C and ⌫ are on ⌃⌥ as in Magnet. The letters are on ⌃⌥⇧, because ⌃⌥U, K, E, G and T already
  capture, record or open the palette. One click switches to Magnet's exact keys and moves those five to ⌃⌥⇧.
- **D3: Magnet's setup comes along.** "Import from Magnet" brings in the layouts, shortcuts and trigger areas.
- **D4: never two at once.** While Magnet or another window manager runs, snapping stands aside and says so.
- **D5: nothing happens without Accessibility.** No shortcut is taken and no prompt appears until the person allows it.
- **D6: additions.** Gaps between windows, per-app exclusions, ready-made column and sixth layouts, the palette, the command
  line, `atherscreenshot://snap` links and AI-agent tools.
- **D7: version.** Mac build 0.0.2.17. Windows stays at 0.0.2.16.

## Acceptance

- A1: Every Magnet default position (halves, quarters, thirds, two-thirds, maximize; landscape and portrait) lands on the right rectangle, tiles without overlaps or cracks, and honours gaps. Proof: gate: mac (WindowSnapTests).
- A2: Dragging to edges and corners previews and snaps per Magnet's trigger areas, including the sliding bottom edge. Proof: gate: mac for the zones; live check of real drags.
- A3: Center, restore, next and previous display work, and dragging a snapped window away gives it its size back. Proof: gate: mac for the arithmetic; live check.
- A4: Shortcuts, the menu bar submenu, the green-button menu and the palette all run layouts. Proof: live check and snapshot.
- A5: Layouts can be added, edited, reordered, removed, exported and imported, with their own area, trigger areas and shortcut. Proof: gate: mac and snapshot.
- A6: A Magnet setup imports, including custom layouts and shortcuts. Proof: gate: mac on a made-up file; live import of the owner's.
- A7: Snapping stands aside for another window manager, for excluded apps and without Accessibility. Proof: gate: mac.
- A8: The command line, links and AI agents can arrange windows; links and untrusted apps still ask first. Proof: gate: mac and live check.
- A9: The whole suite passes and nothing existing changed its shortcut. Proof: gate: mac.

## Constraints

- No third-party dependencies and no private API.
- Don't stop the owner's running copy. Never commit the owner's screen: proofs are made over a plain backdrop.

## Changelog

- rev 1 (2026-12-15): created from L-1.
