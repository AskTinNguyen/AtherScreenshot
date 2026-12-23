#pragma once
// After a recording: each track to words on this PC (Windows speech recognition; nothing is sent anywhere), merged
// into who-said-what lines (MeetingPipeline in MeetingTranscribe.swift). UI thread, except where noted.
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "meeting.h"

namespace ather {

struct SpeechResult {
    std::vector<TimedWord> words;
    std::wstring engine, locale;
};
// One sound file to words. `language`: a tag like "vi-VN"; empty: the language of Windows' default recognizer.
// Blocking: on a worker thread with COM initialized.
bool TranscribeAudio(const std::wstring& path, const std::wstring& language, SpeechResult* out, std::wstring* error,
                     const std::function<bool()>& cancelled = {});

// Transcribes a meeting in the background and saves the lines. `language`: for this time only ("Transcribe again in…");
// empty uses Settings › Meetings. A failure is kept on the meeting and shown once.
void TranscribeMeeting(const std::wstring& id, const std::wstring& language = {});
bool MeetingTranscribing(const std::wstring& id);
// Meetings whose transcript was cut short (the app quit) start again; empty hidden recording folders left by a recording
// that never got going are removed. Called at launch, after the store is loaded.
void ResumePendingTranscripts();
// Where TranscribeMeeting finds the language and reports failures (set by the app).
struct TranscribeHooks {
    std::function<std::wstring()> language;                 // MeetingLanguage
    std::function<void(const std::wstring& id)> open;       // the failure toast was clicked
};
void SetTranscribeHooks(TranscribeHooks hooks);

// Settings › Meetings › Transcript language: the Mac's list (tag, name).
const std::vector<std::pair<std::wstring, std::wstring>>& MeetingLanguages();

}  // namespace ather
