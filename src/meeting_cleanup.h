#pragma once
// "Clean up the sound" (SoundCleanup.swift): the meeting's original recording run through the sound chain
// (sound_cleanup.h) and saved as clean.m4a beside it. The meeting then plays, edits, transcribes and exports the
// cleaned-up sound; "Use the original sound" switches back. Nothing is deleted. Also the export's "enhanced" variant.
#include <functional>
#include <string>

#include "meeting.h"

namespace ather {

// Raised when the chain changes, so meetings cleaned up before can be redone (the Mac's SoundCleanup.version).
constexpr int kSoundCleanupVersion = 3;
extern const wchar_t kSoundCleanedMessage[];

// Cleaned up by an earlier version of the chain.
bool SoundCleanupOutdated(const Meeting& m);
// Writes `out` (M4A) from `src` through the chain: `cleanup` is "Clean up the sound" (start click, clipped peaks, less
// boxiness, "s" sounds and pops); without it, the export's "enhanced" variant. Reads `src` two or three times instead
// of holding it in memory. Blocking (COM initialized).
bool EnhanceAudioFile(const std::wstring& src, const std::wstring& out, bool cleanup, std::wstring* error);

// UI thread. Cleans up on a worker, then switches the meeting (MeetingStore::Shared) to clean.m4a; `done` on the UI
// thread with an error message, or empty when it worked.
void CleanUpSound(const std::wstring& id, std::function<void(const std::wstring& error)> done = {});
bool CleaningUpSound(const std::wstring& id);
// Back to the recording as it was (clean.m4a is kept, so switching again is instant).
void UseOriginalSound(const std::wstring& id);
// The cleaned-up sound again: instant when clean.m4a is current, else cleaned up again.
void UseCleanSound(const std::wstring& id, std::function<void(const std::wstring& error)> done = {});

}  // namespace ather
