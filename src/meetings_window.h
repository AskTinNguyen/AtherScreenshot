#pragma once
// The Meetings window (MeetingsWindow.swift): every meeting on the left, searchable through titles and transcripts; the
// open one on the right with its waveform, the player and the transcript as an editor. Click a word to hear it,
// shift-click (or drag) to select a stretch, Delete cuts it (struck through) and the player skips cuts, so you hear the
// edit. Clean up removes filler words, repeated words and long pauses. Export writes the edited audio and transcript;
// transcript.json beside the audio is kept up to date for AI agents. UI thread only.
#include <functional>
#include <string>
#include <vector>

#include "common.h"
#include "meeting.h"

namespace ather {

class MeetingsEditor;

struct MeetingsWindowHost {
    HICON icon = nullptr;
    std::function<void()> record;                                  // "Record a meeting" on the empty page
    std::function<std::wstring(const wchar_t* hotkeyKey)> hotkey;  // "Ctrl+Alt+M"
    std::function<bool()> transcribeImports;                       // MeetingTranscribe: transcribe opened audio
};
void SetMeetingsWindowHost(MeetingsWindowHost host);

// Opens (or brings forward) the window, with `select` open when given.
void ShowMeetingsWindow(const std::wstring& select = {});
bool MeetingsWindowVisible();
// "Open audio to edit…": pick audio (or a video) and open each as a meeting.
void OpenAudioToEdit(HWND owner = nullptr);

// Opening any audio (or a video's sound) as a meeting to edit: its sound copied into Meetings as meeting.m4a, then
// transcribed when MeetingTranscribe is on. `done` gets the new meeting's id, or empty after a failure (shown as a toast).
void ImportAudio(const std::wstring& path, std::function<void(const std::wstring& id)> done = {});
// The same without toasts (AI agents): `done` gets the meeting's id, or empty and why. `transcribe` as MeetingTranscribe.
void ImportAudioQuietly(const std::wstring& path, const std::wstring& title, bool transcribe,
                        std::function<void(const std::wstring& id, const std::wstring& error)> done);
// The blocking part (a worker thread with COM): the meeting for `path`, written into `folder`. False with `error`.
bool ImportAudioFile(const std::wstring& path, const std::wstring& folder, bool transcribe, Meeting* out, std::wstring* error);

// The window drawn into a picture without showing it (tests, snapshots): `select` open (or the empty page), `peaks` as its
// waveform, `setup` to set a selection, a tab or a status first. Scale 1 = 96 DPI.
enum class MeetingsTab { Transcript, Notes, Gallery };  // Gallery: the audio gallery instead of a meeting
BitmapPtr MeetingsWindowSnapshot(const std::wstring& select, int width, int height, float scale, const std::vector<float>& peaks,
                                 MeetingsTab tab, const std::function<void(MeetingsEditor&, double* time, std::wstring* status)>& setup = {});

}  // namespace ather
