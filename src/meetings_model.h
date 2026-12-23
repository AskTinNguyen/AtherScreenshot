#pragma once
// The Meetings window's editor (MeetingsModel in MeetingsWindow.swift), without any window: the open meeting's words,
// the selection, cuts with undo and redo, trimming, clean-up, which cut playback skips, and notes that are saved to the
// meeting they were typed in. Pure C++ (tested without Windows); the window draws it and plays the audio.
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "meeting.h"

namespace ather {

class MeetingsEditor {
public:
    struct Word {
        int line = 0, index = 0;
        TimedWord word;
        bool cut = false;
    };

    // Where an edited meeting goes (the store). Called on every cut, undo and redo.
    std::function<void(const Meeting&)> save;
    // Notes are saved a moment after typing stops: to the meeting typed in, even if another is open by then.
    std::function<void(const std::wstring& id, const std::wstring& notes)> saveNotes;

    // Opens a meeting (or none): the selection, undo and pending notes of the last one are settled first.
    void Load(const std::optional<Meeting>& m);
    // The same meeting changed on disk (transcript arrived, renamed): the selection stays while it still fits.
    void Refresh(const Meeting& m);
    const std::optional<Meeting>& Current() const { return meeting_; }
    bool Open() const { return meeting_.has_value(); }

    const std::vector<Word>& Words() const { return words_; }
    const std::vector<int>& LineStart() const { return lineStart_; }
    std::pair<int, int> WordRange(int line) const;  // [first, last+1)
    const std::vector<meeting_edit::Span>& Spans() const { return spans_; }

    // Selection: word indexes, -1 for none.
    int anchor = -1, focus = -1;
    std::optional<std::pair<int, int>> Selection() const;
    bool SelectionIsCut() const;
    // A click on word i (shift extends from the anchor); returns where to play from.
    double Click(int i, bool shift);
    std::optional<double> SelectLine(int line);
    // The selected words' audio: the first's start to the last's end, or on to the next word in the same line (up to
    // 0.3 s), so the pause after a cut word goes too.
    std::optional<std::pair<double, double>> SelectedSpan() const;

    // ⌫: cuts the selection, or restores it when all of it is cut. The selection moves past a new cut.
    void DeleteSelection();
    void RestoreAll();
    void TrimStart(double t);
    void TrimEnd(double t);
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    void Undo();
    void Redo();
    // Clean up: filler words, repeats, long pauses (`rms`: loudness per 20 ms of the playable audio).
    void CleanUp(bool fillers, bool repeats, bool pauses, const std::vector<float>& rms);

    // Playback: while playing with "Play the edit" on, a time inside a cut jumps to its end.
    std::optional<double> SkipCut(double t) const;
    // The line being played, or -1.
    int CurrentLine(double t) const;
    bool IsCurrent(const Word& w, double t, bool started) const;

    // Notes typed now; FlushNotes saves them (the window calls it 0.6 s after the last key, and before switching).
    void SetNotes(const std::wstring& text);
    void FlushNotes();
    bool NotesPending() const { return pendingNotes_.has_value(); }

    std::wstring status;  // the last action, for the status bar ("Cut 1.2 s", "Undone")

private:
    void Rebuild();
    void Edit(const std::wstring& name, const std::function<void(Meeting&)>& change);

    std::optional<Meeting> meeting_;
    std::vector<Word> words_;
    std::vector<int> lineStart_;
    std::vector<meeting_edit::Span> spans_;
    std::vector<std::vector<MeetingCut>> undo_, redo_;
    std::optional<std::pair<std::wstring, std::wstring>> pendingNotes_;  // (meeting id, text)
};

// "Removed 3 filler words, 1 repeat · 1.9 s shorter"
std::wstring CleanupStatus(const meeting_edit::CleanupResult& r, bool fillers, bool repeats, bool pauses);

}  // namespace ather
