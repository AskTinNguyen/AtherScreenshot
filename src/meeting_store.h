#pragma once
// The meetings on disk (MeetingStore in Meeting.swift): <captures>\Meetings\<yyyy-MM-dd HH-mm> <title>\meeting.json.
// Used on the UI thread; FolderInUse/UseFolder are safe from any thread.
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "meeting.h"

namespace ather {

class MeetingStore {
public:
    static MeetingStore& Shared();

    // Points the store at <capturesFolder>\Meetings (not created until something is saved) and reloads.
    void SetCapturesFolder(const std::wstring& capturesFolder);
    const std::wstring& Root() const { return root_; }
    void Reload();
    const std::vector<Meeting>& All() const { return meetings_; }  // newest first
    std::optional<Meeting> Find(const std::wstring& id) const;

    // Reads a meeting folder (nullopt without a readable meeting.json).
    static std::optional<Meeting> Read(const std::wstring& dir);
    // Writes meeting.json, transcript.md and transcript.json (each to a temporary name, then replaced).
    static bool Write(const Meeting& m);
    // Writes and updates the list; listeners hear about it.
    bool Save(const Meeting& m);
    bool Update(const std::wstring& id, const std::function<void(Meeting&)>& change);

    std::wstring UniqueFolder(const std::wstring& name) const;
    // Renaming renames the folder too, unless a job is writing into it (mixing, cleaning, collecting, transcribing):
    // then only the title changes, so the job's result isn't lost.
    bool Rename(const std::wstring& id, const std::wstring& title);
    // To the Recycle Bin, so it can be put back.
    bool Delete(const std::wstring& id);
    std::vector<Meeting> Search(const std::wstring& query) const;

    // The audio gallery's labels (each change saves meeting.json, so they move with the folder).
    std::vector<std::pair<std::wstring, int>> AllTags() const;
    void SetRating(int rating, const std::vector<std::wstring>& ids);
    // Star (1 star) when any isn't starred yet, else clear the stars of all.
    void ToggleStar(const std::vector<std::wstring>& ids);
    // A tag already used elsewhere keeps the spelling it has there.
    void AddTags(const std::vector<std::wstring>& tags, const std::vector<std::wstring>& ids);
    void RemoveTag(const std::wstring& tag, const std::vector<std::wstring>& ids);
    // On every meeting that has it (merging into an existing tag of that name).
    void RenameTag(const std::wstring& from, const std::wstring& to);
    void DeleteTag(const std::wstring& tag);
    // Renames each from a template (audio_library::Renamed), in the order given. Returns how many changed.
    int BatchRename(const std::vector<std::wstring>& ids, const std::wstring& tmpl);
    static bool Export(const Meeting& m, MeetingExportKind kind, bool edited, const std::wstring& path);

    // Meetings being transcribed or summarized (the UI shows it; renames keep the folder).
    std::set<std::wstring> busy;
    // Meetings whose folder a background job is writing into, from any thread.
    static bool FolderInUse(const std::wstring& id);
    static void UseFolder(const std::wstring& id, bool on);

    // Called after a meeting is saved, renamed or deleted (its id), on the UI thread.
    int AddListener(std::function<void(const std::wstring& id)> fn);
    void RemoveListener(int token);
    void Changed(const std::wstring& id);

private:
    std::wstring root_;
    std::vector<Meeting> meetings_;
    std::vector<std::pair<int, std::function<void(const std::wstring&)>>> listeners_;
    int nextToken_ = 1;
};

// Small file helpers shared by the audio features.
bool ReadFileBytes(const std::wstring& path, std::string* out);
bool WriteFileAtomically(const std::wstring& path, const std::string& data);
bool FileExists(const std::wstring& path);
bool DirExists(const std::wstring& path);
bool MoveToRecycleBin(const std::wstring& path);

}  // namespace ather
