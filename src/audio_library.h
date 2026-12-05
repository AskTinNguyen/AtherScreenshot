#pragma once
// The audio gallery (AudioLibrary.swift): every meeting, opened audio file and voice-recorder recording as a library you
// can label, star, rename, filter and sort, as the capture gallery does for images and videos. Tags and stars live in
// each meeting's meeting.json (so they travel with its folder); filters and sorting are pure functions over the list.
// Pure C++ (tested without Windows).
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "meeting.h"

namespace ather {

enum class AudioSource { Meeting, Recorder, Imported };
const wchar_t* AudioSourceLabel(AudioSource s);  // Recorded meetings, Voice recorder, Opened files
AudioSource SourceOf(const Meeting& m);
inline bool Starred(const Meeting& m) { return m.rating > 0; }
inline bool HasTranscript(const Meeting& m) { return !m.lines.empty(); }
inline bool HasSummary(const Meeting& m) { return m.summary && !m.summary->Empty(); }

enum class AudioPeriod { Any, Today, Week, Month, Year };
const wchar_t* AudioPeriodLabel(AudioPeriod p);
bool PeriodContains(AudioPeriod p, double created, double now);

enum class AudioLength { Any, Short, Medium, Long };
const wchar_t* AudioLengthLabel(AudioLength l);
bool LengthContains(AudioLength l, double seconds);

struct AudioFilter {
    std::wstring text;
    std::vector<std::wstring> tags;  // has all of these (any case)
    bool untagged = false;
    int minRating = 0;  // 1…5: at least that many stars
    std::set<AudioSource> sources;  // empty: any
    AudioPeriod period = AudioPeriod::Any;
    AudioLength length = AudioLength::Any;
    std::optional<bool> transcribed, summarized, edited, cleaned;

    bool operator==(const AudioFilter&) const = default;
    bool Empty() const { return *this == AudioFilter{}; }
    // Anything set besides the search text.
    bool HasConstraints() const;
    bool Matches(const Meeting& m, double now) const;

    struct Chip {
        std::wstring label;
        std::function<void(AudioFilter&)> clear;
    };
    // The filters set, as short labels for the chips under the search field, each with how to clear it.
    std::vector<Chip> Chips() const;
};

enum class AudioSort { Newest, Oldest, Title, Longest, Shortest, Rating };
const wchar_t* AudioSortLabel(AudioSort s);
const wchar_t* AudioSortKey(AudioSort s);  // newest… (the Mac's AudioGallerySort values)
AudioSort AudioSortFromKey(const std::wstring& key);
constexpr int kAudioSorts = 6;

namespace audio_library {
std::vector<Meeting> Apply(const std::vector<Meeting>& meetings, const AudioFilter& f, AudioSort sort, double now);
// Every tag in use with how many meetings have it, most used first. Spellings that differ only in case count as one
// tag, shown as it was first written.
std::vector<std::pair<std::wstring, int>> AllTags(const std::vector<Meeting>& meetings);
// Trimmed, without a leading "#", no empties, no repeats (any case), in the order given.
std::vector<std::wstring> CleanTags(const std::vector<std::wstring>& raw);
// Typed text to tags: commas separate them ("client, pricing call").
std::vector<std::wstring> ParseTags(const std::wstring& text);
// A new title from a batch-rename template: {n} its number in the batch (zero-padded to the batch size), {name} its
// current title, {date} the day it was recorded (2026-12-05), {length} how long it is (12m, 1h 05m).
std::wstring Renamed(const std::wstring& tmpl, const Meeting& m, int n, int total);
// Finder-like order: case-insensitive, numbers by value ("Call 2" before "Call 10").
bool NaturalLess(const std::wstring& a, const std::wstring& b);
}  // namespace audio_library

// The list's selection for batch actions: a plain click selects (and opens) one, Ctrl adds or removes, Shift selects the
// run from the open one.
struct AudioPicker {
    std::set<std::wstring> picked;
    std::wstring open;  // the meeting shown
    void Pick(const std::vector<Meeting>& list, const std::wstring& id, bool ctrl, bool shift);
    // What batch actions apply to: the picked that are listed (in list order), or else the open one.
    std::vector<std::wstring> Targets(const std::vector<Meeting>& list) const;
};

}  // namespace ather
