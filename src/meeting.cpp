#include "meeting.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <cwctype>
#include <random>
#include <set>

namespace ather {

namespace {

std::wstring Fmt(const wchar_t* f, ...) {
    wchar_t buf[256];
    va_list a;
    va_start(a, f);
#ifdef _WIN32
    _vsnwprintf_s(buf, 256, _TRUNCATE, f, a);
#else
    vswprintf(buf, 256, f, a);
#endif
    va_end(a);
    return buf;
}

std::tm LocalTm(double t) {
    const std::time_t tt = (std::time_t)std::floor(t);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    return tm;
}

const wchar_t* const kMonths[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
const wchar_t* const kDays[] = {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

Json StrArray(const std::vector<std::wstring>& v) {
    Json a = Json::Array();
    for (const auto& s : v) a.Push(Json(s));
    return a;
}
std::vector<std::wstring> ReadStrArray(const Json& j) {
    std::vector<std::wstring> v;
    for (const auto& x : j.Items())
        if (x.IsString()) v.push_back(x.WStr());
    return v;
}
Json Date(double t) { return Json(IsoDate(t)); }
double ReadDate(const Json& j, double def) {
    double t;
    return j.IsString() && ParseIsoDate(j.Str(), &t) ? t : def;
}
std::wstring IdOr(const Json& j) { return j.IsString() && !j.Str().empty() ? j.WStr() : NewUuid(); }

const char* ReasonKey(CutReason r) {
    switch (r) {
        case CutReason::Manual: return "manual";
        case CutReason::Filler: return "filler";
        case CutReason::Repeated: return "repeated";
        case CutReason::Pause: return "pause";
        case CutReason::Trim: return "trim";
    }
    return "manual";
}
bool ReadReason(const std::string& s, CutReason* r) {
    for (CutReason c : {CutReason::Manual, CutReason::Filler, CutReason::Repeated, CutReason::Pause, CutReason::Trim})
        if (s == ReasonKey(c)) return *r = c, true;
    return false;
}
const char* StateKey(TranscriptState s) {
    switch (s) {
        case TranscriptState::None: return "none";
        case TranscriptState::Pending: return "pending";
        case TranscriptState::Running: return "running";
        case TranscriptState::Done: return "done";
        case TranscriptState::Failed: return "failed";
    }
    return "none";
}

Json WordsJson(const std::vector<TimedWord>& words) {
    Json a = Json::Array();
    for (const auto& w : words) {
        Json o = Json::Object();
        o.Set("end", Json(w.end));
        o.Set("start", Json(w.start));
        o.Set("text", Json(w.text));
        a.Push(std::move(o));
    }
    return a;
}

double R3(double v) { return std::round(v * 1000) / 1000; }

bool StartsWithPunctuation(const std::wstring& s) {
    return !s.empty() && std::wstring(L",.;:!?…)'’").find(s[0]) != std::wstring::npos;
}

}  // namespace

const wchar_t* SpeakerLabel(Speaker s) { return s == Speaker::Me ? L"You" : L"Others"; }
const char* SpeakerKey(Speaker s) { return s == Speaker::Me ? "me" : "others"; }

std::wstring NewUuid() {
    static std::mt19937_64 rng{std::random_device{}() ^ (uint64_t)std::time(nullptr)};
    uint8_t b[16];
    for (int i = 0; i < 16; i += 8) {
        const uint64_t r = rng();
        for (int k = 0; k < 8; ++k) b[i + k] = (uint8_t)(r >> (k * 8));
    }
    b[6] = (uint8_t)((b[6] & 0x0F) | 0x40);  // version 4
    b[8] = (uint8_t)((b[8] & 0x3F) | 0x80);  // RFC 4122 variant
    std::wstring s;
    static const wchar_t hex[] = L"0123456789ABCDEF";
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) s += L'-';
        s += hex[b[i] >> 4];
        s += hex[b[i] & 15];
    }
    return s;
}

// ---- text ----

std::wstring LowerText(const std::wstring& s) {
    std::wstring out = s;
#ifdef _WIN32
    if (!out.empty()) CharLowerBuffW(out.data(), (DWORD)out.size());
#else
    for (auto& c : out) c = (wchar_t)towlower(c);
#endif
    return out;
}

std::wstring TrimText(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (iswspace(s[a]) || s[a] == 0xA0)) ++a;
    while (b > a && (iswspace(s[b - 1]) || s[b - 1] == 0xA0)) --b;
    return s.substr(a, b - a);
}

bool IsWordChar(wchar_t c) {
    if (c < 0x80) return iswalnum(c) != 0;
    if (c < 0xC0) return false;                                       // Latin-1 punctuation and symbols
    if (c == 0xD7 || c == 0xF7) return false;                         // × ÷
    if (c >= 0x2000 && c <= 0x2BFF) return false;                     // general punctuation, arrows, symbols
    if ((c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFF0F)) return false;  // CJK punctuation
    return true;
}

// ---- Meeting ----

std::wstring Meeting::Name(Speaker s) const {
    auto it = names.find(s == Speaker::Me ? L"me" : L"others");
    if (it != names.end() && !TrimText(it->second).empty()) return it->second;
    return imported && s == Speaker::Others ? L"Speaker" : SpeakerLabel(s);
}

std::vector<Speaker> Meeting::Tracks() const {
    std::vector<Speaker> t;
    if (hasOthers) t.push_back(Speaker::Others);
    if (hasYou) t.push_back(Speaker::Me);
    return t;
}

std::wstring Meeting::SourcesLabel() const {
    if (hasOthers && hasYou) return (app.empty() ? L"Others" : app) + L" + You";
    if (hasOthers) return app.empty() ? L"Others (system audio)" : app;
    if (hasYou) return L"You (microphone)";
    return L"No sound";
}

std::wstring Meeting::SearchText() const {
    std::wstring s = title + L"\n" + notes + L"\n" + app;
    for (const auto& t : tags) s += L"\n" + t;
    for (const auto& mk : markers) s += L"\n" + mk.label;
    for (const auto& l : lines) s += L"\n" + l.text;
    if (summary) {
        s += L"\n" + summary->overview;
        for (const auto* v : {&summary->keyPoints, &summary->decisions, &summary->actionItems})
            for (const auto& x : *v) s += L"\n" + x;
    }
    return LowerText(s);
}

// ---- JSON ----

Json MeetingToJson(const Meeting& m) {
    Json o = m.extra.IsObject() ? m.extra : Json::Object();
    o.Put("format", Json(m.format));
    o.Put("id", Json(m.id));
    o.Put("title", Json(m.title));
    o.Put("created", Date(m.created));
    o.Put("duration", Json(m.duration));
    o.Put("app", Json(m.app));
    o.Put("hasOthers", Json(m.hasOthers));
    o.Put("hasYou", Json(m.hasYou));
    o.Put("micName", Json(m.micName));
    Json markers = Json::Array();
    for (const auto& k : m.markers) {
        Json x = Json::Object();
        x.Set("id", Json(k.id));
        x.Set("label", Json(k.label));
        x.Set("time", Json(k.time));
        markers.Push(std::move(x));
    }
    o.Put("markers", std::move(markers));
    Json lines = Json::Array();
    for (const auto& l : m.lines) {
        Json x = Json::Object();
        x.Set("end", Json(l.end));
        x.Set("id", Json(l.id));
        x.Set("speaker", Json(SpeakerKey(l.speaker)));
        x.Set("start", Json(l.start));
        x.Set("text", Json(l.text));
        x.Set("words", WordsJson(l.words));
        lines.Push(std::move(x));
    }
    o.Put("lines", std::move(lines));
    o.Put("notes", Json(m.notes));
    if (m.summary) {
        Json s = Json::Object();
        s.Set("actionItems", StrArray(m.summary->actionItems));
        s.Set("created", Date(m.summary->created));
        s.Set("decisions", StrArray(m.summary->decisions));
        s.Set("keyPoints", StrArray(m.summary->keyPoints));
        s.Set("overview", Json(m.summary->overview));
        o.Put("summary", std::move(s));
    } else {
        o.Remove("summary");
    }
    o.Put("transcript", Json(StateKey(m.transcript)));
    auto opt = [&](const char* key, const std::optional<std::wstring>& v) {
        if (v) o.Put(key, Json(*v));
        else o.Remove(key);
    };
    opt("transcriptError", m.transcriptError);
    opt("transcriptEngine", m.transcriptEngine);
    opt("language", m.language);
    opt("summaryError", m.summaryError);
    Json cuts = Json::Array();
    for (const auto& c : m.cuts) {
        Json x = Json::Object();
        x.Set("end", Json(c.end));
        x.Set("id", Json(c.id));
        x.Set("reason", Json(ReasonKey(c.reason)));
        x.Set("start", Json(c.start));
        cuts.Push(std::move(x));
    }
    o.Put("cuts", std::move(cuts));
    Json names = Json::Object();
    for (const auto& [k, v] : m.names) names.Set(ToUtf8(k), Json(v));
    o.Put("names", std::move(names));
    Json outputs = Json::Array();
    for (const auto& x : m.outputs) {
        Json j = Json::Object();
        j.Set("created", Date(x.created));
        j.Set("id", Json(x.id));
        j.Set("kind", Json(x.kind));
        j.Set("text", Json(x.text));
        outputs.Push(std::move(j));
    }
    o.Put("outputs", std::move(outputs));
    o.Put("imported", Json(m.imported));
    o.Put("cleanSound", Json(m.cleanSound));
    o.Put("cleanVersion", Json(m.cleanVersion));
    o.Put("tags", StrArray(m.tags));
    o.Put("rating", Json(m.rating));
    o.SortKeys();
    return o;
}

Meeting MeetingFromJson(const Json& j) {
    static const std::set<std::string> known = {
        "format", "id", "title", "created", "duration", "app", "hasOthers", "hasYou", "micName", "markers", "lines", "notes",
        "summary", "transcript", "transcriptError", "transcriptEngine", "language", "summaryError", "cuts", "names", "outputs",
        "imported", "cleanSound", "cleanVersion", "tags", "rating"};
    Meeting m;
    m.extra = Json::Object();
    for (const auto& [k, v] : j.Members())
        if (!known.count(k)) m.extra.Set(k, v);
    m.format = (int)j["format"].Int(1);
    m.id = j["id"].IsString() && !j["id"].Str().empty() ? j["id"].WStr() : NewUuid();
    m.title = j["title"].IsString() ? j["title"].WStr() : L"Meeting";
    m.created = ReadDate(j["created"], NowSeconds());
    m.duration = j["duration"].Num(0);
    m.app = j["app"].WStr();
    m.hasOthers = j["hasOthers"].Bool(false);
    m.hasYou = j["hasYou"].Bool(false);
    m.micName = j["micName"].WStr();
    for (const auto& x : j["markers"].Items())
        if (x.IsObject()) m.markers.push_back({IdOr(x["id"]), x["time"].Num(0), x["label"].WStr()});
    for (const auto& x : j["lines"].Items()) {
        if (!x.IsObject()) continue;
        MeetingLine l;
        l.id = IdOr(x["id"]);
        l.start = x["start"].Num(0);
        l.end = x["end"].Num(0);
        l.speaker = x["speaker"].Str() == "me" ? Speaker::Me : Speaker::Others;
        l.text = x["text"].WStr();
        for (const auto& w : x["words"].Items())
            if (w.IsObject()) l.words.push_back({w["start"].Num(0), w["end"].Num(0), w["text"].WStr()});
        m.lines.push_back(std::move(l));
    }
    m.notes = j["notes"].WStr();
    if (const Json& s = j["summary"]; s.IsObject()) {
        MeetingSummary sum;
        sum.overview = s["overview"].WStr();
        sum.keyPoints = ReadStrArray(s["keyPoints"]);
        sum.decisions = ReadStrArray(s["decisions"]);
        sum.actionItems = ReadStrArray(s["actionItems"]);
        sum.created = ReadDate(s["created"], m.created);
        m.summary = sum;
    }
    const std::string ts = j["transcript"].Str();
    for (TranscriptState t : {TranscriptState::None, TranscriptState::Pending, TranscriptState::Running, TranscriptState::Done,
                              TranscriptState::Failed})
        if (ts == StateKey(t)) m.transcript = t;
    auto opt = [&](const char* key) -> std::optional<std::wstring> {
        return j[key].IsString() ? std::optional<std::wstring>(j[key].WStr()) : std::nullopt;
    };
    m.transcriptError = opt("transcriptError");
    m.transcriptEngine = opt("transcriptEngine");
    m.language = opt("language");
    m.summaryError = opt("summaryError");
    for (const auto& x : j["cuts"].Items()) {
        if (!x.IsObject()) continue;
        MeetingCut c{IdOr(x["id"]), x["start"].Num(0), x["end"].Num(0), CutReason::Manual};
        ReadReason(x["reason"].Str(), &c.reason);
        m.cuts.push_back(c);
    }
    for (const auto& [k, v] : j["names"].Members())
        if (v.IsString()) m.names[FromUtf8(k)] = v.WStr();
    for (const auto& x : j["outputs"].Items())
        if (x.IsObject()) m.outputs.push_back({IdOr(x["id"]), x["kind"].WStr(), x["text"].WStr(), ReadDate(x["created"], m.created)});
    m.imported = j["imported"].Bool(false);
    m.cleanSound = j["cleanSound"].Bool(false);
    m.cleanVersion = (int)j["cleanVersion"].Int(m.cleanSound ? 1 : 0);
    m.tags = ReadStrArray(j["tags"]);
    m.rating = (int)std::clamp<int64_t>(j["rating"].Int(0), 0, 5);
    return m;
}

std::string MeetingJsonText(const Meeting& m) { return MeetingToJson(m).DumpPretty(); }

// ---- dates ----

std::string IsoDate(double t) {
    const int64_t secs = (int64_t)std::floor(t + 0.5);
    int64_t days = secs >= 0 ? secs / 86400 : (secs - 86399) / 86400;
    const int64_t rem = secs - days * 86400;
    // civil from days (Hinnant)
    days += 719468;
    const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned doe = (unsigned)(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = (int64_t)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned mo = mp < 10 ? mp + 3 : mp - 9;
    y += mo <= 2;
    char buf[40];
    snprintf(buf, sizeof(buf), "%04lld-%02u-%02uT%02d:%02d:%02dZ", (long long)y, mo, d, (int)(rem / 3600), (int)(rem / 60 % 60),
             (int)(rem % 60));
    return buf;
}

bool ParseIsoDate(const std::string& s, double* out) {
    size_t i = 0;
    auto num = [&](int digits, int* v) {
        *v = 0;
        for (int k = 0; k < digits; ++k, ++i) {
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
            *v = *v * 10 + (s[i] - '0');
        }
        return true;
    };
    auto lit = [&](char c) { return i < s.size() && s[i] == c ? (++i, true) : false; };
    int y, mo, d, h, mi, sc;
    if (!num(4, &y) || !lit('-') || !num(2, &mo) || !lit('-') || !num(2, &d) || !(lit('T') || lit('t') || lit(' ')) || !num(2, &h) ||
        !lit(':') || !num(2, &mi) || !lit(':') || !num(2, &sc) || mo < 1 || mo > 12 || d < 1 || d > 31)
        return false;
    double sec = sc;
    if (lit('.')) {
        double scale = 0.1;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') sec += (s[i++] - '0') * scale, scale /= 10;
    }
    double offset = 0;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
        const double sign = s[i++] == '-' ? -1 : 1;
        int oh = 0, om = 0;
        if (!num(2, &oh)) return false;
        lit(':');
        num(2, &om);
        offset = sign * (oh * 3600.0 + om * 60.0);
    } else if (!(lit('Z') || lit('z') || i == s.size())) {
        return false;
    }
    *out = (double)DaysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + sec - offset;
    return true;
}

double NowSeconds() {
    return (double)std::time(nullptr);
}

namespace meeting_format {
std::wstring Clock(double t) {
    const long long s = std::max(0LL, (long long)std::floor(t));
    return s >= 3600 ? Fmt(L"%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60) : Fmt(L"%lld:%02lld", s / 60, s % 60);
}
std::wstring SrtTime(double t) {
    const long long ms = std::max(0LL, (long long)std::llround(t * 1000));
    return Fmt(L"%02lld:%02lld:%02lld,%03lld", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
}
std::wstring Length(double t) {
    const long long s = std::max(0LL, (long long)std::llround(t));
    if (s < 60) return Fmt(L"%lld s", s);
    if (s < 3600) return Fmt(L"%lld min", s / 60);
    return Fmt(L"%lld h %lld min", s / 3600, s / 60 % 60);
}
std::wstring Short(double t) {
    const long long m = std::max(0LL, (long long)std::llround(t / 60));
    if (m < 60) return Fmt(L"%lldm", m);
    return Fmt(L"%lldh %02lldm", m / 60, m % 60);
}
std::wstring FolderStamp(double created) {
    const std::tm tm = LocalTm(created);
    return Fmt(L"%04d-%02d-%02d %02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}
std::wstring DefaultTitle(double created) {
    const std::tm tm = LocalTm(created);
    return Fmt(L"%ls %d %ls, %02d:%02d", kDays[tm.tm_wday % 7], tm.tm_mday, kMonths[tm.tm_mon % 12], tm.tm_hour, tm.tm_min);
}
std::wstring DateTime(double created) {
    const std::tm tm = LocalTm(created);
    return Fmt(L"%d %ls %d, %02d:%02d", tm.tm_mday, kMonths[tm.tm_mon % 12], tm.tm_year + 1900, tm.tm_hour, tm.tm_min);
}
std::wstring Day(double created) {
    const std::tm tm = LocalTm(created);
    return Fmt(L"%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}
}  // namespace meeting_format

std::wstring SanitizeFileName(const std::wstring& s, size_t maxLen) {
    std::wstring out;
    for (wchar_t c : s) out += (c < 32 || std::wstring(L"\\/:*?\"<>|").find(c) != std::wstring::npos) ? L'_' : c;
    if (out.size() > maxLen) out.resize(maxLen);
    size_t a = 0, b = out.size();
    while (a < b && (out[a] == L' ' || out[a] == L'.')) ++a;
    while (b > a && (out[b - 1] == L' ' || out[b - 1] == L'.')) --b;
    return out.substr(a, b - a);
}

std::wstring MeetingFolderName(double created, const std::wstring& title) {
    const std::wstring t = SanitizeFileName(title, 60);
    return meeting_format::FolderStamp(created) + (t.empty() ? L"" : L" " + t);
}

// ---- transcript ----

namespace meeting_transcript {

std::vector<MeetingLine> Lines(std::vector<TimedWord> words, Speaker speaker) {
    std::stable_sort(words.begin(), words.end(), [](const TimedWord& a, const TimedWord& b) { return a.start < b.start; });
    std::vector<MeetingLine> out;
    std::optional<MeetingLine> cur;
    for (const auto& w : words) {
        const std::wstring t = TrimText(w.text);
        if (t.empty()) continue;
        const TimedWord tw{w.start, std::max(w.end, w.start), t};
        if (cur) {
            const double gap = w.start - cur->end;
            const bool sentenceEnd = !cur->text.empty() && std::wstring(L".?!…").find(cur->text.back()) != std::wstring::npos;
            if (gap < 1.2 && !(sentenceEnd && gap >= 0.5) && w.end - cur->start < 30) {
                cur->text += (StartsWithPunctuation(t) ? L"" : L" ") + t;
                cur->end = std::max(cur->end, w.end);
                cur->words.push_back(tw);
                continue;
            }
            out.push_back(std::move(*cur));
        }
        cur = MeetingLine{NewUuid(), w.start, std::max(w.end, w.start), speaker, t, {tw}};
    }
    if (cur) out.push_back(std::move(*cur));
    return out;
}

std::vector<std::wstring> NormalizedWords(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring w;
    for (wchar_t c : LowerText(s)) {
        if (IsWordChar(c)) {
            w += c;
        } else if (!w.empty()) {
            out.push_back(std::move(w));
            w.clear();
        }
    }
    if (!w.empty()) out.push_back(std::move(w));
    return out;
}

double Overlap(const std::wstring& a, const std::wstring& b) {
    const auto wa = NormalizedWords(a);
    const auto vb = NormalizedWords(b);
    const std::set<std::wstring> wb(vb.begin(), vb.end());
    if (wa.empty() || wb.empty()) return 0;
    int hits = 0;
    for (const auto& w : wa) hits += wb.count(w) ? 1 : 0;
    return (double)hits / (double)wa.size();
}

std::vector<MeetingLine> RemoveEcho(const std::vector<MeetingLine>& me, const std::vector<MeetingLine>& others) {
    std::vector<MeetingLine> out;
    for (const auto& line : me) {
        std::wstring nearby;
        bool any = false;
        for (const auto& o : others)
            if (o.start < line.end + 1.5 && o.end > line.start - 1.5) {
                nearby += (any ? L" " : L"") + o.text;
                any = true;
            }
        if (!any || Overlap(line.text, nearby) < 0.6) out.push_back(line);
    }
    return out;
}

std::vector<MeetingLine> Merge(const std::vector<TimedWord>& me, const std::vector<TimedWord>& others) {
    auto o = Lines(others, Speaker::Others);
    auto m = RemoveEcho(Lines(me, Speaker::Me), o);
    o.insert(o.end(), m.begin(), m.end());
    std::stable_sort(o.begin(), o.end(), [](const MeetingLine& a, const MeetingLine& b) {
        if (a.start == b.start) return a.speaker == Speaker::Others && b.speaker != Speaker::Others;
        return a.start < b.start;
    });
    return o;
}

}  // namespace meeting_transcript

// ---- editing ----

namespace meeting_edit {

std::vector<Span> Merged(const std::vector<MeetingCut>& cuts) {
    std::vector<MeetingCut> c;
    for (const auto& x : cuts)
        if (x.end > x.start) c.push_back(x);
    std::stable_sort(c.begin(), c.end(), [](const MeetingCut& a, const MeetingCut& b) { return a.start < b.start; });
    std::vector<Span> out;
    for (const auto& x : c) {
        // A kept sliver under 30 ms between two cuts would overlap its fades: the cuts become one.
        if (!out.empty() && x.start <= out.back().end + 0.03) out.back().end = std::max(out.back().end, x.end);
        else out.push_back({x.start, x.end});
    }
    return out;
}

bool IsCut(double t, const std::vector<Span>& spans) {
    return std::any_of(spans.begin(), spans.end(), [&](const Span& s) { return t >= s.start && t < s.end; });
}
bool IsCut(const TimedWord& w, const std::vector<Span>& spans) { return IsCut((w.start + w.end) / 2, spans); }

std::optional<double> CutEnd(double t, const std::vector<Span>& spans) {
    for (const auto& s : spans)
        if (t >= s.start && t < s.end - 0.005) return s.end;
    return std::nullopt;
}

std::vector<Span> Kept(double duration, const std::vector<Span>& spans) {
    std::vector<Span> out;
    double t = 0;
    for (const auto& s : spans) {
        if (!(s.end > 0 && s.start < duration)) continue;
        if (s.start > t) out.push_back({t, std::min(s.start, duration)});
        t = std::max(t, s.end);
    }
    if (t < duration) out.push_back({t, duration});
    out.erase(std::remove_if(out.begin(), out.end(), [](const Span& s) { return s.end - s.start <= 0.001; }), out.end());
    return out;
}

double EditedTime(double t, const std::vector<Span>& spans) {
    double removed = 0;
    for (const auto& s : spans) {
        if (t >= s.end) removed += s.end - s.start;
        else if (t > s.start) removed += t - s.start;
        else break;
    }
    return t - removed;
}

double EditedDuration(const Meeting& m) { return EditedTime(m.duration, Merged(m.cuts)); }
double SavedSeconds(const Meeting& m) { return std::max(0.0, m.duration - EditedDuration(m)); }

bool Cut(Meeting& m, double start, double end, CutReason reason) {
    const double s = std::max(0.0, start), e = std::min(m.duration > 0 ? m.duration : end, end);
    if (e - s <= 0.01) return false;
    m.cuts.push_back({NewUuid(), s, e, reason});
    return true;
}

void Restore(Meeting& m, double start, double end) {
    std::vector<MeetingCut> out;
    for (const auto& c : m.cuts) {
        if (c.end <= start || c.start >= end) {
            out.push_back(c);
            continue;
        }
        if (c.start < start) out.push_back({NewUuid(), c.start, start, c.reason});
        if (c.end > end) out.push_back({NewUuid(), end, c.end, c.reason});
    }
    m.cuts = std::move(out);
}

void RemoveCuts(Meeting& m, CutReason reason) {
    m.cuts.erase(std::remove_if(m.cuts.begin(), m.cuts.end(), [&](const MeetingCut& c) { return c.reason == reason; }), m.cuts.end());
}

std::wstring Join(const std::vector<std::wstring>& words) {
    std::wstring s;
    for (const auto& w : words) {
        if (!s.empty() && !StartsWithPunctuation(w)) s += L' ';
        s += w;
    }
    return s;
}

std::vector<MeetingLine> EditedLines(const Meeting& m) {
    const auto spans = Merged(m.cuts);
    if (spans.empty()) return m.lines;
    std::vector<MeetingLine> out;
    for (const auto& l : m.lines) {
        const std::vector<TimedWord> words = l.words.empty() ? std::vector<TimedWord>{{l.start, l.end, l.text}} : l.words;
        std::vector<TimedWord> left;
        for (const auto& w : words)
            if (!IsCut(w, spans)) left.push_back(w);
        if (left.empty()) continue;
        MeetingLine e{l.id, EditedTime(left.front().start, spans), EditedTime(left.back().end, spans), l.speaker, L"", {}};
        std::vector<std::wstring> texts;
        for (const auto& w : left) {
            e.words.push_back({EditedTime(w.start, spans), EditedTime(w.end, spans), w.text});
            texts.push_back(w.text);
        }
        e.text = Join(texts);
        out.push_back(std::move(e));
    }
    return out;
}

std::wstring Bare(const std::wstring& w) {
    std::wstring out;
    for (wchar_t c : LowerText(w))
        if (IsWordChar(c) || c == L'\'') out += c;
    return out;
}

bool IsFiller(const std::wstring& word) {
    static const std::set<std::wstring> fillers = {L"um", L"umm", L"ummm", L"uh", L"uhh", L"uhm", L"erm", L"er", L"err",
                                                   L"ah", L"ahh", L"hmm", L"hm", L"mm", L"mmm", L"mhm", L"eh"};
    return fillers.count(Bare(word)) > 0;
}

std::vector<MeetingCut> FillerCuts(const Meeting& m) {
    std::vector<MeetingCut> out;
    for (const auto& l : m.lines)
        for (size_t i = 0; i < l.words.size(); ++i) {
            const auto& w = l.words[i];
            if (!IsFiller(w.text)) continue;
            const double next = i + 1 < l.words.size() ? l.words[i + 1].start : w.end + 0.15;
            out.push_back({NewUuid(), w.start, std::max(w.end, std::min(next, w.end + 0.25)), CutReason::Filler});
        }
    return out;
}

std::vector<MeetingCut> RepeatCuts(const Meeting& m) {
    std::vector<MeetingCut> out;
    for (const auto& l : m.lines) {
        for (size_t i = 0; i + 1 < l.words.size(); ++i) {
            const auto& a = l.words[i];
            const auto& b = l.words[i + 1];
            const std::wstring w = Bare(a.text);
            if (w.empty() || w != Bare(b.text) || b.start - a.end >= 0.8 || IsFiller(w)) continue;
            out.push_back({NewUuid(), a.start, b.start, CutReason::Repeated});
        }
    }
    return out;
}

float SilenceThreshold(const std::vector<float>& rms) {
    if (rms.empty()) return 0.01f;
    std::vector<float> sorted = rms;
    std::sort(sorted.begin(), sorted.end());
    const float floor = sorted[std::min(sorted.size() - 1, sorted.size() / 10)];
    return std::min(0.0316f, std::max(0.00316f, floor * 3));
}

std::vector<MeetingCut> PauseCuts(const std::vector<float>& rms, double window, double minPause, double keep, std::optional<float> threshold) {
    const float th = threshold ? *threshold : SilenceThreshold(rms);
    std::vector<MeetingCut> out;
    int runStart = -1;
    auto close = [&](int end) {
        if (runStart < 0) return;
        const double a = runStart * window, b = end * window;
        if (b - a >= minPause) out.push_back({NewUuid(), a + keep / 2, b - keep / 2, CutReason::Pause});
        runStart = -1;
    };
    for (int i = 0; i < (int)rms.size(); ++i) {
        if (rms[i] < th) {
            if (runStart < 0) runStart = i;
        } else {
            close(i);
        }
    }
    close((int)rms.size());
    return out;
}

CleanupResult CleanUp(Meeting& m, bool fillers, bool repeats, bool pauses, const std::vector<float>& rms, double minPause, double keep) {
    const double before = EditedDuration(m);
    CleanupResult r;
    if (fillers) {
        RemoveCuts(m, CutReason::Filler);
        const auto c = FillerCuts(m);
        r.fillers = (int)c.size();
        m.cuts.insert(m.cuts.end(), c.begin(), c.end());
    }
    if (repeats) {
        RemoveCuts(m, CutReason::Repeated);
        const auto c = RepeatCuts(m);
        r.repeats = (int)c.size();
        m.cuts.insert(m.cuts.end(), c.begin(), c.end());
    }
    if (pauses) {
        RemoveCuts(m, CutReason::Pause);
        for (const auto& c : PauseCuts(rms, 0.02, minPause, keep))
            if (c.end <= m.duration + 0.05) {
                m.cuts.push_back(c);
                ++r.pauses;
            }
    }
    r.saved = std::max(0.0, before - EditedDuration(m));
    return r;
}

}  // namespace meeting_edit

// ---- exports ----

const wchar_t* ExportExtension(MeetingExportKind k) {
    switch (k) {
        case MeetingExportKind::Markdown: return L"md";
        case MeetingExportKind::Text: return L"txt";
        case MeetingExportKind::Srt: return L"srt";
        case MeetingExportKind::Json: return L"json";
    }
    return L"md";
}

const wchar_t* ExportTitle(MeetingExportKind k) {
    switch (k) {
        case MeetingExportKind::Markdown: return L"Markdown notes (.md)";
        case MeetingExportKind::Text: return L"Plain text (.txt)";
        case MeetingExportKind::Srt: return L"Subtitles (.srt)";
        case MeetingExportKind::Json: return L"For AI agents (.json)";
    }
    return L"";
}

std::wstring ExportMarkdown(const Meeting& m, bool edited) {
    using namespace meeting_format;
    const auto lines = edited ? meeting_edit::EditedLines(m) : m.lines;
    std::wstring s = L"# " + m.title + L"\n\n";
    s += L"- **When:** " + DateTime(m.created) + L"\n";
    s += L"- **Length:** " + Clock(m.duration);
    if (meeting_edit::SavedSeconds(m) > 0.5) s += L" (edited: " + Clock(meeting_edit::EditedDuration(m)) + L")";
    s += L"\n- **Recorded:** " + m.SourcesLabel() + L"\n";
    if (m.transcriptEngine) s += L"- **Transcribed by:** " + *m.transcriptEngine + (m.language ? L" (" + *m.language + L")" : L"") + L"\n";
    if (m.summary && !m.summary->Empty()) {
        if (!m.summary->overview.empty()) s += L"\n## Summary\n\n" + m.summary->overview + L"\n";
        auto list = [&](const wchar_t* title, const std::vector<std::wstring>& items, bool check) {
            if (items.empty()) return;
            s += std::wstring(L"\n## ") + title + L"\n\n";
            for (size_t i = 0; i < items.size(); ++i) s += (i ? L"\n" : L"") + std::wstring(check ? L"- [ ] " : L"- ") + items[i];
            s += L"\n";
        };
        list(L"Key points", m.summary->keyPoints, false);
        list(L"Decisions", m.summary->decisions, false);
        list(L"Action items", m.summary->actionItems, true);
    }
    if (!m.markers.empty()) {
        const auto spans = meeting_edit::Merged(m.cuts);
        auto mk = m.markers;
        std::stable_sort(mk.begin(), mk.end(), [](const MeetingMarker& a, const MeetingMarker& b) { return a.time < b.time; });
        s += L"\n## Marked moments\n\n";
        for (size_t i = 0; i < mk.size(); ++i)
            s += (i ? L"\n" : L"") + std::wstring(L"- **") + Clock(edited ? meeting_edit::EditedTime(mk[i].time, spans) : mk[i].time) +
                 L"** " + mk[i].label;
        s += L"\n";
    }
    const std::wstring notes = TrimText(m.notes);
    if (!notes.empty()) s += L"\n## Notes\n\n" + notes + L"\n";
    for (const auto& o : m.outputs) s += L"\n## " + o.kind + L"\n\n" + TrimText(o.text) + L"\n";
    s += L"\n## Transcript\n\n";
    switch (m.transcript) {
        case TranscriptState::Done:
            if (lines.empty()) {
                s += L"_No speech was recognized._\n";
            } else {
                for (size_t i = 0; i < lines.size(); ++i)
                    s += (i ? L"\n\n" : L"") + std::wstring(L"**") + Clock(lines[i].start) + L" " + m.Name(lines[i].speaker) + L":** " +
                         lines[i].text;
                s += L"\n";
            }
            break;
        case TranscriptState::Failed: s += L"_Not transcribed: " + m.transcriptError.value_or(L"unknown error") + L"_\n"; break;
        case TranscriptState::Pending:
        case TranscriptState::Running: s += L"_Being transcribed…_\n"; break;
        case TranscriptState::None: s += L"_Not transcribed._\n"; break;
    }
    return s;
}

std::wstring ExportText(const Meeting& m, bool edited) {
    using namespace meeting_format;
    const auto lines = edited ? meeting_edit::EditedLines(m) : m.lines;
    std::wstring s = m.title + L"\n" + DateTime(m.created) + L" · " + Clock(edited ? meeting_edit::EditedDuration(m) : m.duration) + L"\n\n";
    for (size_t i = 0; i < lines.size(); ++i)
        s += (i ? L"\n" : L"") + std::wstring(L"[") + Clock(lines[i].start) + L"] " + m.Name(lines[i].speaker) + L": " + lines[i].text;
    return s + L"\n";
}

std::wstring ExportSrt(const Meeting& m, bool edited) {
    using namespace meeting_format;
    const auto lines = edited ? meeting_edit::EditedLines(m) : m.lines;
    std::wstring s;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& l = lines[i];
        if (i) s += L"\n";
        s += std::to_wstring(i + 1) + L"\n" + SrtTime(l.start) + L" --> " + SrtTime(std::max(l.end, l.start + 0.5)) + L"\n" +
             m.Name(l.speaker) + L": " + l.text + L"\n";
    }
    return s;
}

Json AgentJson(const Meeting& m) {
    const auto spans = meeting_edit::Merged(m.cuts);
    Json lines = Json::Array();
    for (const auto& l : m.lines) {
        const std::vector<TimedWord> words = l.words.empty() ? std::vector<TimedWord>{{l.start, l.end, l.text}} : l.words;
        std::vector<std::wstring> kept;
        Json ws = Json::Array();
        for (const auto& w : words) {
            const bool cut = meeting_edit::IsCut(w, spans);
            if (!cut) kept.push_back(w.text);
            Json x = Json::Object();
            x.Set("t", Json(R3(w.start)));
            x.Set("e", Json(R3(w.end)));
            x.Set("w", Json(w.text));
            x.Set("cut", Json(cut));
            ws.Push(std::move(x));
        }
        Json x = Json::Object();
        x.Set("id", Json(l.id));
        x.Set("speaker", Json(m.Name(l.speaker)));
        x.Set("source", Json(l.speaker == Speaker::Me ? "microphone" : "system_audio"));
        x.Set("start", Json(R3(l.start)));
        x.Set("end", Json(R3(l.end)));
        x.Set("text", Json(l.text));
        x.Set("edited_text", Json(meeting_edit::Join(kept)));
        x.Set("cut", Json(kept.empty()));
        x.Set("edited_start", Json(R3(meeting_edit::EditedTime(l.start, spans))));
        x.Set("words", std::move(ws));
        lines.Push(std::move(x));
    }
    Json d = Json::Object();
    d.Set("app", Json("Ather Screenshot"));
    d.Set("format", Json(1));
    d.Set("title", Json(m.title));
    d.Set("created", Json(IsoDate(m.created)));
    d.Set("duration", Json(R3(m.duration)));
    d.Set("edited_duration", Json(R3(meeting_edit::EditedDuration(m))));
    d.Set("audio", Json("meeting.m4a"));
    Json speakers = Json::Array();
    for (Speaker sp : m.Tracks()) {
        Json x = Json::Object();
        x.Set("name", Json(m.Name(sp)));
        x.Set("source", Json(sp == Speaker::Me ? "microphone" : "system_audio"));
        speakers.Push(std::move(x));
    }
    d.Set("speakers", std::move(speakers));
    auto mk = m.markers;
    std::stable_sort(mk.begin(), mk.end(), [](const MeetingMarker& a, const MeetingMarker& b) { return a.time < b.time; });
    Json markers = Json::Array();
    for (const auto& k : mk) {
        Json x = Json::Object();
        x.Set("time", Json(R3(k.time)));
        x.Set("label", Json(k.label));
        markers.Push(std::move(x));
    }
    d.Set("markers", std::move(markers));
    Json cuts = Json::Array();
    for (const auto& s : spans) {
        Json x = Json::Object();
        x.Set("start", Json(R3(s.start)));
        x.Set("end", Json(R3(s.end)));
        cuts.Push(std::move(x));
    }
    d.Set("cuts", std::move(cuts));
    d.Set("lines", std::move(lines));
    d.Set("notes", Json(m.notes));
    d.Set("transcript", Json(StateKey(m.transcript)));
    Json outputs = Json::Array();
    for (const auto& o : m.outputs) {
        Json x = Json::Object();
        x.Set("kind", Json(o.kind));
        x.Set("text", Json(o.text));
        outputs.Push(std::move(x));
    }
    d.Set("outputs", std::move(outputs));
    if (m.language) d.Set("language", Json(*m.language));
    if (m.summary && !m.summary->Empty()) {
        Json s = Json::Object();
        s.Set("overview", Json(m.summary->overview));
        s.Set("key_points", StrArray(m.summary->keyPoints));
        s.Set("decisions", StrArray(m.summary->decisions));
        s.Set("action_items", StrArray(m.summary->actionItems));
        d.Set("summary", std::move(s));
    }
    d.SortKeys();
    return d;
}

std::string ExportRender(const Meeting& m, MeetingExportKind k, bool edited) {
    switch (k) {
        case MeetingExportKind::Markdown: return ToUtf8(ExportMarkdown(m, edited));
        case MeetingExportKind::Text: return ToUtf8(ExportText(m, edited));
        case MeetingExportKind::Srt: return ToUtf8(ExportSrt(m, edited));
        case MeetingExportKind::Json: return AgentJson(m).DumpPretty();
    }
    return {};
}

}  // namespace ather
