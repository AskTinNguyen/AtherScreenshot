#include "meetings_model.h"

#include <algorithm>
#include <cstdio>

namespace ather {
namespace {

std::wstring Seconds1(double s) {
    wchar_t b[32];
    swprintf(b, 32, L"%.1f", s);
    return b;
}

std::wstring Plural(int n, const wchar_t* one) { return std::to_wstring(n) + L" " + one + (n == 1 ? L"" : L"s"); }

}  // namespace

std::wstring CleanupStatus(const meeting_edit::CleanupResult& r, bool fillers, bool repeats, bool pauses) {
    std::vector<std::wstring> parts;
    if (fillers) parts.push_back(Plural(r.fillers, L"filler word"));
    if (repeats) parts.push_back(Plural(r.repeats, L"repeat"));
    if (pauses) parts.push_back(Plural(r.pauses, L"long pause"));
    std::wstring s = L"Removed ";
    for (size_t i = 0; i < parts.size(); ++i) s += (i ? L", " : L"") + parts[i];
    return s + L" · " + Seconds1(r.saved) + L" s shorter";
}

void MeetingsEditor::Load(const std::optional<Meeting>& m) {
    FlushNotes();
    anchor = focus = -1;
    undo_.clear();
    redo_.clear();
    status.clear();
    meeting_ = m;
    Rebuild();
}

void MeetingsEditor::Refresh(const Meeting& m) {
    if (!meeting_ || meeting_->id != m.id) return Load(m);
    // Notes still being typed win over the copy on disk.
    const std::wstring notes = meeting_->notes;
    meeting_ = m;
    if (pendingNotes_ && pendingNotes_->first == m.id) meeting_->notes = notes;
    Rebuild();
}

void MeetingsEditor::Rebuild() {
    words_.clear();
    lineStart_.clear();
    spans_ = meeting_ ? meeting_edit::Merged(meeting_->cuts) : std::vector<meeting_edit::Span>{};
    if (meeting_) {
        for (size_t li = 0; li < meeting_->lines.size(); ++li) {
            const auto& l = meeting_->lines[li];
            lineStart_.push_back((int)words_.size());
            std::vector<TimedWord> ws = l.words;
            if (ws.empty()) ws.push_back({l.start, l.end, l.text});
            for (size_t wi = 0; wi < ws.size(); ++wi) words_.push_back({(int)li, (int)wi, ws[wi], meeting_edit::IsCut(ws[wi], spans_)});
        }
    }
    const int n = (int)words_.size();
    if (anchor >= n || focus >= n) anchor = focus = -1;
}

std::pair<int, int> MeetingsEditor::WordRange(int line) const {
    if (line < 0 || line >= (int)lineStart_.size()) return {0, 0};
    return {lineStart_[line], line + 1 < (int)lineStart_.size() ? lineStart_[line + 1] : (int)words_.size()};
}

std::optional<std::pair<int, int>> MeetingsEditor::Selection() const {
    const int n = (int)words_.size();
    if (anchor < 0 || focus < 0 || anchor >= n || focus >= n) return std::nullopt;
    return std::make_pair(std::min(anchor, focus), std::max(anchor, focus));
}

bool MeetingsEditor::SelectionIsCut() const {
    const auto r = Selection();
    if (!r) return false;
    for (int i = r->first; i <= r->second; ++i)
        if (!words_[i].cut) return false;
    return true;
}

double MeetingsEditor::Click(int i, bool shift) {
    if (i < 0 || i >= (int)words_.size()) return 0;
    if (shift && anchor >= 0) {
        focus = i;
    } else {
        anchor = focus = i;
    }
    return words_[i].word.start;
}

std::optional<double> MeetingsEditor::SelectLine(int line) {
    const auto [a, b] = WordRange(line);
    if (b <= a) return std::nullopt;
    anchor = a;
    focus = b - 1;
    return words_[a].word.start;
}

std::optional<std::pair<double, double>> MeetingsEditor::SelectedSpan() const {
    const auto r = Selection();
    if (!r) return std::nullopt;
    const auto& a = words_[r->first].word;
    const auto& b = words_[r->second].word;
    double end = b.end;
    const int next = r->second + 1;
    if (next < (int)words_.size() && words_[next].line == words_[r->second].line)
        end = std::max(end, std::min(words_[next].word.start, b.end + 0.3));
    return std::make_pair(a.start, end);
}

void MeetingsEditor::Edit(const std::wstring& name, const std::function<void(Meeting&)>& change) {
    if (!meeting_) return;
    undo_.push_back(meeting_->cuts);
    redo_.clear();
    change(*meeting_);
    if (save) save(*meeting_);
    Rebuild();
    status = name;
}

void MeetingsEditor::DeleteSelection() {
    const auto span = SelectedSpan();
    if (!span) return;
    const auto [s, e] = *span;
    if (SelectionIsCut()) {
        Edit(L"Restored " + meeting_format::Clock(s) + L"–" + meeting_format::Clock(e), [&](Meeting& m) { meeting_edit::Restore(m, s, e); });
        return;
    }
    const auto r = Selection();
    Edit(L"Cut " + Seconds1(e - s) + L" s", [&](Meeting& m) { meeting_edit::Cut(m, s, e); });
    if (r && r->second + 1 < (int)words_.size()) anchor = focus = r->second + 1;
}

void MeetingsEditor::RestoreAll() {
    Edit(L"Restored everything", [](Meeting& m) { m.cuts.clear(); });
}

void MeetingsEditor::TrimStart(double t) {
    Edit(L"Trimmed the start to " + meeting_format::Clock(t), [&](Meeting& m) {
        m.cuts.erase(std::remove_if(m.cuts.begin(), m.cuts.end(), [](const MeetingCut& c) { return c.reason == CutReason::Trim && c.start < 0.01; }),
                     m.cuts.end());
        meeting_edit::Cut(m, 0, t, CutReason::Trim);
    });
}

void MeetingsEditor::TrimEnd(double t) {
    Edit(L"Trimmed the end from " + meeting_format::Clock(t), [&](Meeting& m) {
        m.cuts.erase(std::remove_if(m.cuts.begin(), m.cuts.end(), [](const MeetingCut& c) { return c.reason == CutReason::Trim && c.start > 0.01; }),
                     m.cuts.end());
        meeting_edit::Cut(m, t, m.duration, CutReason::Trim);
    });
}

void MeetingsEditor::Undo() {
    if (!meeting_ || undo_.empty()) return;
    redo_.push_back(meeting_->cuts);
    meeting_->cuts = undo_.back();
    undo_.pop_back();
    if (save) save(*meeting_);
    Rebuild();
    status = L"Undone";
}

void MeetingsEditor::Redo() {
    if (!meeting_ || redo_.empty()) return;
    undo_.push_back(meeting_->cuts);
    meeting_->cuts = redo_.back();
    redo_.pop_back();
    if (save) save(*meeting_);
    Rebuild();
    status = L"Redone";
}

void MeetingsEditor::CleanUp(bool fillers, bool repeats, bool pauses, const std::vector<float>& rms) {
    meeting_edit::CleanupResult r;
    Edit(L"", [&](Meeting& m) { r = meeting_edit::CleanUp(m, fillers, repeats, pauses, rms); });
    status = CleanupStatus(r, fillers, repeats, pauses);
}

std::optional<double> MeetingsEditor::SkipCut(double t) const { return meeting_edit::CutEnd(t, spans_); }

int MeetingsEditor::CurrentLine(double t) const {
    if (!meeting_) return -1;
    int found = -1;
    for (int i = 0; i < (int)meeting_->lines.size(); ++i)
        if (meeting_->lines[i].start <= t + 0.05) found = i;
    if (found >= 0 && t > meeting_->lines[found].end + 1.0) return -1;
    return found;
}

bool MeetingsEditor::IsCurrent(const Word& w, double t, bool started) const {
    if (!started) return false;
    return t >= w.word.start && t < std::max(w.word.end, w.word.start + 0.12);
}

void MeetingsEditor::SetNotes(const std::wstring& text) {
    if (!meeting_ || meeting_->notes == text) return;
    meeting_->notes = text;
    pendingNotes_ = std::make_pair(meeting_->id, text);
}

void MeetingsEditor::FlushNotes() {
    if (!pendingNotes_) return;
    const auto p = std::move(*pendingNotes_);
    pendingNotes_.reset();
    if (saveNotes) saveNotes(p.first, p.second);
}

}  // namespace ather
