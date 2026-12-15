# Window Snapping: Findings

Discoveries that may change the intent. The worker adds entries; the orchestrator resolves them.

<!--
## F-<n> (<YYYY-MM-DD>, rev <r>) | blocking: yes | no | status: open | accepted | rejected

**Found:** <what, with evidence>
**Proposed amendment:** <the change to prompt.md>
**Resolution:** <decision and resulting rev, filled by the orchestrator>
-->

## F-1 (2026-12-15, rev 1) | blocking: no | status: accepted

**Found:** In the first live runs macOS tiled the dragged windows although its edge tiling is off on this Mac. The check itself
caused it: a mouse event posted without modifiers takes those of the last shortcut posted (⌃⌥⌫), and macOS tiles windows
dragged with ⌥. Some early passes were macOS's doing, shown by a control run with snapping off.
**Proposed amendment:** none; the check sets the modifiers, and tests ⌥ and "both tiling" on purpose.
**Resolution:** accepted. ⌥ leaves a window to macOS, and when both tile one drop the layout wins (DECISIONS D8).

## F-2 (2026-12-15, rev 1) | blocking: no | status: accepted

**Found:** A drag fast enough to leave the title bar before its first event found no window, or the one behind. Thirds and
"maximize" failed this way.
**Resolution:** the window is looked up when the button goes down.
