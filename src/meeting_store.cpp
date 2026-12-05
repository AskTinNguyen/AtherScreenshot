#include "meeting_store.h"

#include "common.h"

#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <map>
#include <mutex>

#include "audio_library.h"
#include "selftest.h"

namespace ather {

namespace {
std::mutex g_inUseLock;
std::map<std::wstring, int> g_inUse;
}  // namespace

bool FileExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool ReadFileBytes(const std::wstring& path, std::string* out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1LL << 31);
    if (ok) {
        out->resize((size_t)size.QuadPart);
        size_t done = 0;
        while (ok && done < out->size()) {
            DWORD rd = 0;
            ok = ReadFile(f, out->data() + done, (DWORD)std::min<size_t>(out->size() - done, 1 << 24), &rd, nullptr) && rd > 0;
            done += rd;
        }
    }
    CloseHandle(f);
    return ok;
}

bool WriteFileAtomically(const std::wstring& path, const std::string& data) {
    const std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    const bool ok = data.empty() || (WriteFile(f, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size());
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool MoveToRecycleBin(const std::wstring& path) {
    std::wstring from = path + L'\0';
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

MeetingStore& MeetingStore::Shared() {
    static MeetingStore s;
    return s;
}

void MeetingStore::SetCapturesFolder(const std::wstring& capturesFolder) {
    root_ = capturesFolder + L"\\Meetings";
    Reload();
}

void MeetingStore::Reload() {
    meetings_.clear();
    if (root_.empty()) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root_ + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN))
            continue;  // ".recording-<id>" folders are still being recorded
        if (auto m = Read(root_ + L"\\" + fd.cFileName)) meetings_.push_back(std::move(*m));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::stable_sort(meetings_.begin(), meetings_.end(), [](const Meeting& a, const Meeting& b) { return a.created > b.created; });
}

std::optional<Meeting> MeetingStore::Find(const std::wstring& id) const {
    for (const auto& m : meetings_)
        if (m.id == id) return m;
    return std::nullopt;
}

std::optional<Meeting> MeetingStore::Read(const std::wstring& dir) {
    std::string text;
    if (!ReadFileBytes(dir + L"\\meeting.json", &text)) return std::nullopt;
    bool ok = false;
    const Json j = Json::Parse(text, &ok);
    if (!ok || !j.IsObject()) return std::nullopt;
    Meeting m = MeetingFromJson(j);
    m.folder = dir;
    m.fromRecorder = FileExists(dir + L"\\recorder.ogg");
    return m;
}

bool MeetingStore::Write(const Meeting& m) {
    if (m.folder.empty()) return false;
    SHCreateDirectoryExW(nullptr, m.folder.c_str(), nullptr);
    return WriteFileAtomically(m.JsonPath(), MeetingJsonText(m)) && WriteFileAtomically(m.MarkdownPath(), ToUtf8(ExportMarkdown(m))) &&
           WriteFileAtomically(m.AgentPath(), AgentJson(m).DumpPretty());
}

bool MeetingStore::Save(const Meeting& m) {
    if (!Write(m)) return false;
    auto it = std::find_if(meetings_.begin(), meetings_.end(), [&](const Meeting& x) { return x.id == m.id; });
    if (it != meetings_.end()) {
        *it = m;
    } else {
        meetings_.push_back(m);
        std::stable_sort(meetings_.begin(), meetings_.end(), [](const Meeting& a, const Meeting& b) { return a.created > b.created; });
    }
    Changed(m.id);
    return true;
}

bool MeetingStore::Update(const std::wstring& id, const std::function<void(Meeting&)>& change) {
    auto m = Find(id);
    if (!m) return false;
    change(*m);
    return Save(*m);
}

std::wstring MeetingStore::UniqueFolder(const std::wstring& name) const {
    std::wstring u = root_ + L"\\" + name;
    for (int i = 2; GetFileAttributesW(u.c_str()) != INVALID_FILE_ATTRIBUTES && i < 1000; ++i)
        u = root_ + L"\\" + name + L" (" + std::to_wstring(i) + L")";
    return u;
}

bool MeetingStore::Rename(const std::wstring& id, const std::wstring& title) {
    const std::wstring t = TrimText(title);
    auto m = Find(id);
    if (t.empty() || !m || m->title == t) return false;
    m->title = t;
    if (!busy.count(id) && !FolderInUse(id) && !root_.empty()) {
        const std::wstring dst = UniqueFolder(MeetingFolderName(m->created, t));
        if (MoveFileExW(m->folder.c_str(), dst.c_str(), 0)) m->folder = dst;
    }
    return Save(*m);
}

bool MeetingStore::Delete(const std::wstring& id) {
    auto m = Find(id);
    if (!m || FolderInUse(id)) return false;
    if (DirExists(m->folder) && !MoveToRecycleBin(m->folder)) return false;
    meetings_.erase(std::remove_if(meetings_.begin(), meetings_.end(), [&](const Meeting& x) { return x.id == id; }), meetings_.end());
    Changed(id);
    return true;
}

std::vector<Meeting> MeetingStore::Search(const std::wstring& query) const {
    std::vector<std::wstring> words;
    const std::wstring q = LowerText(query);
    for (size_t a = 0; a < q.size();) {
        size_t b = q.find(L' ', a);
        if (b == std::wstring::npos) b = q.size();
        if (b > a) words.push_back(q.substr(a, b - a));
        a = b + 1;
    }
    if (words.empty()) return meetings_;
    std::vector<Meeting> out;
    for (const auto& m : meetings_) {
        const std::wstring hay = m.SearchText();
        if (std::all_of(words.begin(), words.end(), [&](const std::wstring& w) { return hay.find(w) != std::wstring::npos; }))
            out.push_back(m);
    }
    return out;
}

std::vector<std::pair<std::wstring, int>> MeetingStore::AllTags() const { return audio_library::AllTags(meetings_); }

void MeetingStore::SetRating(int rating, const std::vector<std::wstring>& ids) {
    const int r = std::clamp(rating, 0, 5);
    for (const auto& id : ids)
        if (auto m = Find(id); m && m->rating != r) Update(id, [&](Meeting& x) { x.rating = r; });
}

void MeetingStore::ToggleStar(const std::vector<std::wstring>& ids) {
    std::vector<Meeting> all;
    for (const auto& id : ids)
        if (auto m = Find(id)) all.push_back(*m);
    if (all.empty()) return;
    const bool allStarred = std::all_of(all.begin(), all.end(), [](const Meeting& m) { return Starred(m); });
    if (allStarred) return SetRating(0, ids);
    for (const auto& m : all)
        if (!Starred(m)) Update(m.id, [](Meeting& x) { x.rating = 1; });
}

void MeetingStore::AddTags(const std::vector<std::wstring>& tags, const std::vector<std::wstring>& ids) {
    const auto add = audio_library::CleanTags(tags);
    if (add.empty()) return;
    std::map<std::wstring, std::wstring> known;
    for (const auto& [t, n] : AllTags()) known.emplace(LowerText(t), t);
    std::vector<std::wstring> spelled;
    for (const auto& t : add) spelled.push_back(known.count(LowerText(t)) ? known[LowerText(t)] : t);
    for (const auto& id : ids) {
        auto m = Find(id);
        if (!m) continue;
        std::vector<std::wstring> merged = m->tags;
        merged.insert(merged.end(), spelled.begin(), spelled.end());
        merged = audio_library::CleanTags(merged);
        if (merged != m->tags) Update(id, [&](Meeting& x) { x.tags = merged; });
    }
}

void MeetingStore::RemoveTag(const std::wstring& tag, const std::vector<std::wstring>& ids) {
    const std::wstring lt = LowerText(tag);
    auto same = [&](const std::wstring& t) { return LowerText(t) == lt; };
    for (const auto& id : ids) {
        auto m = Find(id);
        if (!m || std::none_of(m->tags.begin(), m->tags.end(), same)) continue;
        Update(id, [&](Meeting& x) { x.tags.erase(std::remove_if(x.tags.begin(), x.tags.end(), same), x.tags.end()); });
    }
}

void MeetingStore::RenameTag(const std::wstring& from, const std::wstring& to) {
    const auto clean = audio_library::CleanTags({to});
    if (clean.empty()) return;
    const std::wstring lt = LowerText(from);
    std::vector<std::wstring> ids;
    for (const auto& m : meetings_)
        if (std::any_of(m.tags.begin(), m.tags.end(), [&](const std::wstring& t) { return LowerText(t) == lt; })) ids.push_back(m.id);
    for (const auto& id : ids)
        Update(id, [&](Meeting& x) {
            for (auto& t : x.tags)
                if (LowerText(t) == lt) t = clean[0];
            x.tags = audio_library::CleanTags(x.tags);
        });
}

void MeetingStore::DeleteTag(const std::wstring& tag) {
    std::vector<std::wstring> ids;
    for (const auto& m : meetings_) ids.push_back(m.id);
    RemoveTag(tag, ids);
}

int MeetingStore::BatchRename(const std::vector<std::wstring>& ids, const std::wstring& tmpl) {
    int done = 0;
    for (size_t i = 0; i < ids.size(); ++i) {
        auto m = Find(ids[i]);
        if (!m) continue;
        const std::wstring t = audio_library::Renamed(tmpl, *m, (int)i + 1, (int)ids.size());
        if (t.empty() || t == m->title) continue;
        if (Rename(ids[i], t)) ++done;
    }
    return done;
}

bool MeetingStore::Export(const Meeting& m, MeetingExportKind kind, bool edited, const std::wstring& path) {
    return WriteFileAtomically(path, ExportRender(m, kind, edited));
}

bool MeetingStore::FolderInUse(const std::wstring& id) {
    std::lock_guard<std::mutex> l(g_inUseLock);
    auto it = g_inUse.find(id);
    return it != g_inUse.end() && it->second > 0;
}

void MeetingStore::UseFolder(const std::wstring& id, bool on) {
    std::lock_guard<std::mutex> l(g_inUseLock);
    int& n = g_inUse[id];
    n += on ? 1 : -1;
    if (n <= 0) g_inUse.erase(id);
}

int MeetingStore::AddListener(std::function<void(const std::wstring&)> fn) {
    listeners_.emplace_back(nextToken_, std::move(fn));
    return nextToken_++;
}

void MeetingStore::RemoveListener(int token) {
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(), [&](const auto& l) { return l.first == token; }), listeners_.end());
}

void MeetingStore::Changed(const std::wstring& id) {
    const auto copy = listeners_;  // a listener may remove itself
    for (const auto& l : copy) l.second(id);
}

// ---- tests ----

ATHER_TEST(meeting_store_round_trip_writes_markdown_and_agent_json) {
    const std::wstring captures = test::TempDir();
    MeetingStore store;
    store.SetCapturesFolder(captures);
    CHECK(store.All().empty());
    Meeting m;
    m.id = NewUuid();
    m.title = L"Sprint planning";
    m.created = NowSeconds();
    m.duration = 20;
    m.hasOthers = true;
    m.transcript = TranscriptState::Done;
    m.lines = meeting_transcript::Lines({{1, 1.3, L"Hello"}, {1.4, 1.8, L"everyone."}}, Speaker::Others);
    meeting_edit::Cut(m, 1.0, 1.2, CutReason::Filler);
    m.folder = store.UniqueFolder(MeetingFolderName(m.created, m.title));
    CHECK(store.Save(m));
    CHECK(FileExists(m.MarkdownPath()) && FileExists(m.AgentPath()));
    const auto back = MeetingStore::Read(m.folder);
    CHECK(back && back->id == m.id && back->lines.size() == 1 && back->cuts.size() == 1 && !back->fromRecorder);
    // The store lists it after a reload; a hidden ".recording-" folder isn't listed.
    CreateDirectoryW((store.Root() + L"\\.recording-x").c_str(), nullptr);
    WriteFileAtomically(store.Root() + L"\\.recording-x\\meeting.json", "{}");
    store.Reload();
    CHECK_EQ(store.All().size(), 1u);
    // A voice recorder's folder is worked out from recorder.ogg, not saved.
    WriteFileAtomically(m.folder + L"\\recorder.ogg", "OggS");
    CHECK(MeetingStore::Read(m.folder)->fromRecorder);
    // Renaming renames the folder, unless a job is writing into it.
    int heard = 0;
    const int token = store.AddListener([&](const std::wstring& id) { heard += id == m.id; });
    CHECK(store.Rename(m.id, L"Retro: week 49"));
    auto renamed = store.Find(m.id);
    CHECK(renamed && renamed->title == L"Retro: week 49" && renamed->folder.ends_with(L" Retro_ week 49") && DirExists(renamed->folder));
    MeetingStore::UseFolder(m.id, true);
    CHECK(store.Rename(m.id, L"Busy title"));
    CHECK(store.Find(m.id)->folder == renamed->folder);  // only the title changed
    CHECK(!store.Delete(m.id));                          // and it can't be deleted while in use
    MeetingStore::UseFolder(m.id, false);
    CHECK(heard >= 2);
    store.RemoveListener(token);
    // Search over titles and transcripts.
    CHECK_EQ(store.Search(L"busy hello").size(), 1u);
    CHECK(store.Search(L"nothing-like-this").empty());
    // Exports.
    const std::wstring srt = captures + L"\\out.srt";
    CHECK(MeetingStore::Export(*store.Find(m.id), MeetingExportKind::Srt, false, srt) && FileExists(srt));
    // Deleting moves it to the Recycle Bin (or removes it where there is none) and drops it from the list.
    const std::wstring folder = store.Find(m.id)->folder;
    CHECK(store.Delete(m.id));
    CHECK(store.All().empty() && !DirExists(folder));
}


// Labelling, starring and batch renaming save meeting.json (AudioLibraryTests testStoreLabelsStarsAndBatchRename), and a
// voice recorder's recording is recognized on disk (testRecorderSourceIsFoundOnDisk).
ATHER_TEST(meeting_store_labels_stars_and_batch_rename) {
    MeetingStore store;
    store.SetCapturesFolder(test::TempDir());
    const std::wstring tag = L"test-" + NewUuid().substr(0, 6);
    std::vector<std::wstring> ids;
    for (int i = 1; i <= 3; ++i) {
        Meeting m;
        m.id = NewUuid();
        m.title = L"Gallery test " + std::to_wstring(i);
        m.created = 1764927660 + i;
        m.duration = 60;
        m.tags = {tag};
        m.folder = store.UniqueFolder(MeetingFolderName(m.created, m.title));
        CHECK(store.Save(m));
        ids.push_back(m.id);
    }
    store.AddTags({L"#Pricing", L"client"}, {ids[0], ids[1]});
    store.SetRating(4, {ids[0]});
    store.ToggleStar({ids[0], ids[1]});
    CHECK_EQ(store.Find(ids[1])->rating, 1);  // starring keeps existing stars and gives the rest one
    CHECK_EQ(store.Find(ids[0])->rating, 4);
    store.ToggleStar({ids[0], ids[1]});
    CHECK_EQ(store.Find(ids[0])->rating, 0);  // all starred: unstar all
    store.RenameTag(L"pricing", L"Budget");
    store.RemoveTag(L"CLIENT", {ids[0]});
    CHECK((store.Find(ids[0])->tags == std::vector<std::wstring>{tag, L"Budget"}));
    CHECK((store.Find(ids[1])->tags == std::vector<std::wstring>{tag, L"Budget", L"client"}));
    store.AddTags({L"CLIENT"}, {ids[2]});  // spelled as it already is elsewhere
    CHECK((store.Find(ids[2])->tags == std::vector<std::wstring>{tag, L"client"}));
    CHECK(!store.AllTags().empty() && store.AllTags()[0].first == tag && store.AllTags()[0].second == 3);
    CHECK_EQ(store.BatchRename(ids, L"Session {n} {name}"), 3);
    const auto renamed = store.Find(ids[2]);
    CHECK(renamed && renamed->title == L"Session 3 Gallery test 3");
    CHECK(renamed && renamed->folder.size() > 24 && renamed->folder.substr(renamed->folder.size() - 24) == L"Session 3 Gallery test 3");
    const auto onDisk = MeetingStore::Read(store.Find(ids[1])->folder);
    CHECK(onDisk && (onDisk->tags == std::vector<std::wstring>{tag, L"Budget", L"client"}));
    store.DeleteTag(tag);
    for (const auto& id : ids) {
        const auto f = store.Find(id);
        CHECK(f && std::find(f->tags.begin(), f->tags.end(), tag) == f->tags.end());
    }
    CHECK(SourceOf(*MeetingStore::Read(renamed->folder)) == AudioSource::Meeting);
    WriteFileAtomically(renamed->folder + L"\\recorder.ogg", "OggS");
    CHECK(SourceOf(*MeetingStore::Read(renamed->folder)) == AudioSource::Recorder);
}

}  // namespace ather
