#include "audio_library.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <cwctype>
#include <map>

namespace ather {
namespace {

std::tm Local(double t) {
    const std::time_t tt = (std::time_t)std::floor(t);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    return tm;
}

bool HasTag(const Meeting& m, const std::wstring& t) {
    const std::wstring lt = LowerText(t);
    for (const auto& x : m.tags)
        if (LowerText(x) == lt) return true;
    return false;
}

}  // namespace

const wchar_t* AudioSourceLabel(AudioSource s) {
    switch (s) {
        case AudioSource::Meeting: return L"Recorded meetings";
        case AudioSource::Recorder: return L"Voice recorder";
        case AudioSource::Imported: return L"Opened files";
    }
    return L"";
}

AudioSource SourceOf(const Meeting& m) { return m.fromRecorder ? AudioSource::Recorder : m.imported ? AudioSource::Imported : AudioSource::Meeting; }

const wchar_t* AudioPeriodLabel(AudioPeriod p) {
    switch (p) {
        case AudioPeriod::Any: return L"Any time";
        case AudioPeriod::Today: return L"Today";
        case AudioPeriod::Week: return L"Last 7 days";
        case AudioPeriod::Month: return L"Last 30 days";
        case AudioPeriod::Year: return L"Last 12 months";
    }
    return L"";
}

bool PeriodContains(AudioPeriod p, double created, double now) {
    switch (p) {
        case AudioPeriod::Any: return true;
        case AudioPeriod::Today: {
            const std::tm a = Local(created), b = Local(now);
            return a.tm_year == b.tm_year && a.tm_yday == b.tm_yday;
        }
        case AudioPeriod::Week: return created >= now - 7 * 86400.0;
        case AudioPeriod::Month: return created >= now - 30 * 86400.0;
        case AudioPeriod::Year: {
            std::tm b = Local(now);
            b.tm_year -= 1;
            b.tm_isdst = -1;
            return created >= (double)std::mktime(&b);
        }
    }
    return true;
}

const wchar_t* AudioLengthLabel(AudioLength l) {
    switch (l) {
        case AudioLength::Any: return L"Any length";
        case AudioLength::Short: return L"Under 5 min";
        case AudioLength::Medium: return L"5–30 min";
        case AudioLength::Long: return L"Over 30 min";
    }
    return L"";
}

bool LengthContains(AudioLength l, double s) {
    switch (l) {
        case AudioLength::Any: return true;
        case AudioLength::Short: return s < 300;
        case AudioLength::Medium: return s >= 300 && s <= 1800;
        case AudioLength::Long: return s > 1800;
    }
    return true;
}

bool AudioFilter::HasConstraints() const {
    AudioFilter f = *this;
    f.text.clear();
    return !f.Empty();
}

bool AudioFilter::Matches(const Meeting& m, double now) const {
    for (const auto& t : tags)
        if (!HasTag(m, t)) return false;
    if (untagged && !m.tags.empty()) return false;
    if (m.rating < minRating) return false;
    if (!sources.empty() && !sources.count(SourceOf(m))) return false;
    if (!PeriodContains(period, m.created, now)) return false;
    if (!LengthContains(length, m.duration)) return false;
    if (transcribed && HasTranscript(m) != *transcribed) return false;
    if (summarized && HasSummary(m) != *summarized) return false;
    if (edited && m.cuts.empty() == *edited) return false;
    if (cleaned && m.cleanSound != *cleaned) return false;
    const std::wstring q = LowerText(text);
    if (!TrimText(q).empty()) {
        const std::wstring hay = m.SearchText();
        for (size_t a = 0; a < q.size();) {
            size_t b = q.find(L' ', a);
            if (b == std::wstring::npos) b = q.size();
            if (b > a && hay.find(q.substr(a, b - a)) == std::wstring::npos) return false;
            a = b + 1;
        }
    }
    return true;
}

std::vector<AudioFilter::Chip> AudioFilter::Chips() const {
    std::vector<Chip> out;
    if (minRating > 0) out.push_back({std::wstring((size_t)minRating, L'★') + (minRating < 5 ? L"+" : L""), [](AudioFilter& f) { f.minRating = 0; }});
    for (const auto& t : tags)
        out.push_back({L"#" + t, [t](AudioFilter& f) {
                           const std::wstring lt = LowerText(t);
                           f.tags.erase(std::remove_if(f.tags.begin(), f.tags.end(), [&](const std::wstring& x) { return LowerText(x) == lt; }), f.tags.end());
                       }});
    if (untagged) out.push_back({L"Untagged", [](AudioFilter& f) { f.untagged = false; }});
    for (AudioSource s : {AudioSource::Meeting, AudioSource::Recorder, AudioSource::Imported})
        if (sources.count(s)) out.push_back({AudioSourceLabel(s), [s](AudioFilter& f) { f.sources.erase(s); }});
    if (period != AudioPeriod::Any) out.push_back({AudioPeriodLabel(period), [](AudioFilter& f) { f.period = AudioPeriod::Any; }});
    if (length != AudioLength::Any) out.push_back({AudioLengthLabel(length), [](AudioFilter& f) { f.length = AudioLength::Any; }});
    if (transcribed) out.push_back({*transcribed ? L"Transcribed" : L"No transcript", [](AudioFilter& f) { f.transcribed.reset(); }});
    if (summarized) out.push_back({*summarized ? L"Summarized" : L"No summary", [](AudioFilter& f) { f.summarized.reset(); }});
    if (edited) out.push_back({*edited ? L"Edited" : L"Not edited", [](AudioFilter& f) { f.edited.reset(); }});
    if (cleaned) out.push_back({*cleaned ? L"Cleaned-up sound" : L"Original sound", [](AudioFilter& f) { f.cleaned.reset(); }});
    return out;
}

const wchar_t* AudioSortLabel(AudioSort s) {
    switch (s) {
        case AudioSort::Newest: return L"Newest first";
        case AudioSort::Oldest: return L"Oldest first";
        case AudioSort::Title: return L"Title (A–Z)";
        case AudioSort::Longest: return L"Longest first";
        case AudioSort::Shortest: return L"Shortest first";
        case AudioSort::Rating: return L"Most stars first";
    }
    return L"";
}

const wchar_t* AudioSortKey(AudioSort s) {
    switch (s) {
        case AudioSort::Newest: return L"newest";
        case AudioSort::Oldest: return L"oldest";
        case AudioSort::Title: return L"title";
        case AudioSort::Longest: return L"longest";
        case AudioSort::Shortest: return L"shortest";
        case AudioSort::Rating: return L"rating";
    }
    return L"newest";
}

AudioSort AudioSortFromKey(const std::wstring& key) {
    for (int i = 0; i < kAudioSorts; ++i)
        if (key == AudioSortKey((AudioSort)i)) return (AudioSort)i;
    return AudioSort::Newest;
}

namespace audio_library {

bool NaturalLess(const std::wstring& a, const std::wstring& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (iswdigit(a[i]) && iswdigit(b[j])) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && iswdigit(a[i2])) ++i2;
            while (j2 < b.size() && iswdigit(b[j2])) ++j2;
            std::wstring x = a.substr(i, i2 - i), y = b.substr(j, j2 - j);
            x.erase(0, std::min(x.find_first_not_of(L'0'), x.size()));
            y.erase(0, std::min(y.find_first_not_of(L'0'), y.size()));
            if (x.size() != y.size()) return x.size() < y.size();
            if (x != y) return x < y;
            i = i2;
            j = j2;
            continue;
        }
        const std::wstring ca = LowerText(std::wstring(1, a[i])), cb = LowerText(std::wstring(1, b[j]));
        if (ca != cb) return ca < cb;
        ++i;
        ++j;
    }
    return a.size() - i < b.size() - j;
}

std::vector<Meeting> Apply(const std::vector<Meeting>& meetings, const AudioFilter& f, AudioSort sort, double now) {
    std::vector<Meeting> list;
    for (const auto& m : meetings)
        if (f.Empty() || f.Matches(m, now)) list.push_back(m);
    auto by = [&](auto less) { std::stable_sort(list.begin(), list.end(), less); };
    switch (sort) {
        case AudioSort::Newest: by([](const Meeting& a, const Meeting& b) { return a.created > b.created; }); break;
        case AudioSort::Oldest: by([](const Meeting& a, const Meeting& b) { return a.created < b.created; }); break;
        case AudioSort::Title: by([](const Meeting& a, const Meeting& b) { return NaturalLess(a.title, b.title); }); break;
        case AudioSort::Longest:
            by([](const Meeting& a, const Meeting& b) { return a.duration != b.duration ? a.duration > b.duration : a.created > b.created; });
            break;
        case AudioSort::Shortest:
            by([](const Meeting& a, const Meeting& b) { return a.duration != b.duration ? a.duration < b.duration : a.created > b.created; });
            break;
        case AudioSort::Rating:
            by([](const Meeting& a, const Meeting& b) { return a.rating != b.rating ? a.rating > b.rating : a.created > b.created; });
            break;
    }
    return list;
}

std::vector<std::pair<std::wstring, int>> AllTags(const std::vector<Meeting>& meetings) {
    std::map<std::wstring, int> count;
    std::map<std::wstring, std::wstring> shown;
    for (const auto& m : meetings) {
        std::set<std::wstring> seen;
        for (const auto& t : m.tags) seen.insert(LowerText(t));
        for (const auto& t : seen) ++count[t];
    }
    for (const auto& m : meetings)
        for (const auto& t : m.tags) shown.emplace(LowerText(t), t);
    std::vector<std::pair<std::wstring, int>> out;
    for (const auto& [k, n] : count) out.push_back({shown.count(k) ? shown[k] : k, n});
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : NaturalLess(a.first, b.first); });
    return out;
}

std::vector<std::wstring> CleanTags(const std::vector<std::wstring>& raw) {
    std::set<std::wstring> seen;
    std::vector<std::wstring> out;
    for (const auto& r : raw) {
        std::wstring t = TrimText(r);
        while (!t.empty() && t[0] == L'#') t.erase(0, 1);
        t = TrimText(t);
        if (t.empty() || !seen.insert(LowerText(t)).second) continue;
        out.push_back(t);
    }
    return out;
}

std::vector<std::wstring> ParseTags(const std::wstring& text) {
    std::vector<std::wstring> parts;
    for (size_t a = 0; a <= text.size();) {
        size_t b = text.find(L',', a);
        if (b == std::wstring::npos) b = text.size();
        parts.push_back(text.substr(a, b - a));
        a = b + 1;
    }
    return CleanTags(parts);
}

std::wstring Renamed(const std::wstring& tmpl, const Meeting& m, int n, int total) {
    const int digits = (int)std::to_wstring(std::max(total, 1)).size();
    std::wstring num = std::to_wstring(n);
    if ((int)num.size() < digits) num.insert(0, (size_t)(digits - (int)num.size()), L'0');
    const long long mins = std::llround(m.duration / 60);
    const std::wstring length = mins >= 60 ? meeting_format::Short(m.duration) : std::to_wstring(std::max(mins, m.duration > 0 ? 1LL : 0LL)) + L"m";
    std::wstring out = tmpl;
    auto replace = [&](const std::wstring& key, const std::wstring& with) {
        for (size_t p = out.find(key); p != std::wstring::npos; p = out.find(key, p + with.size())) out.replace(p, key.size(), with);
    };
    replace(L"{n}", num);
    replace(L"{name}", m.title);
    replace(L"{date}", meeting_format::Day(m.created));
    replace(L"{length}", length);
    return TrimText(out);
}

}  // namespace audio_library

void AudioPicker::Pick(const std::vector<Meeting>& list, const std::wstring& id, bool ctrl, bool shift) {
    auto index = [&](const std::wstring& x) {
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].id == x) return (int)i;
        return -1;
    };
    if (ctrl) {
        if (picked.count(id)) {
            picked.erase(id);
        } else {
            picked.insert(id);
            open = id;
        }
        if (picked.empty() && !open.empty()) picked = {open};
        return;
    }
    const int a = shift && !open.empty() ? index(open) : -1, b = index(id);
    if (a >= 0 && b >= 0) {
        picked.clear();
        for (int i = std::min(a, b); i <= std::max(a, b); ++i) picked.insert(list[(size_t)i].id);
        return;
    }
    picked = {id};
    open = id;
}

std::vector<std::wstring> AudioPicker::Targets(const std::vector<Meeting>& list) const {
    std::vector<std::wstring> out;
    for (const auto& m : list)
        if (picked.count(m.id)) out.push_back(m.id);
    if (out.empty() && !open.empty()) out.push_back(open);
    return out;
}

}  // namespace ather
