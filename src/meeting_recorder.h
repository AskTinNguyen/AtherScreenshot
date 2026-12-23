#pragma once
// Records a meeting's sound (MeetingRecorder.swift): everyone else (WASAPI loopback: every app's sound but ours, or one
// app's) and you (a microphone), each into its own AAC track in a hidden ".recording-<id>" folder on one timeline. At
// Stop the folder gets its real name, meeting.json is written, the tracks are mixed into meeting.m4a and the transcript
// starts. A small bar (Mark, Pause, Stop, Discard, a level meter per source) shows while it records. UI thread only.
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common.h"
#include "meeting.h"

namespace ather {

class Settings;

struct MeetingRecordOptions {
    bool others = true;     // system audio (MeetingSystemAudio)
    bool you = true;        // microphone (MeetingMicrophone)
    std::wstring app;       // MeetingApp: an exe name ("Zoom.exe"); empty = every app's sound
    std::wstring micId;     // MeetingMicDevice: an endpoint id; empty = the default microphone
    std::wstring title;     // empty = "Meeting Fri 5 Dec, 14:03"
    bool transcribe = true;  // MeetingTranscribe
    static MeetingRecordOptions FromSettings(const Settings& s);
};

// What the recorder needs from the app.
struct MeetingHooks {
    Settings* settings = nullptr;                                  // [Meetings] MeetingHUDOrigin, MeetingConsentShown
    std::function<void()> changed;                                 // started, paused, stopped: tray, palette
    std::function<void(const std::wstring& id)> open;              // the saved toast was clicked
    std::function<void(const std::wstring& id)> transcribe;        // after saving, when options.transcribe
    std::function<void()> openSettings;                            // "Nothing to record"
    std::function<std::wstring(const wchar_t* hotkeyKey)> hotkey;  // "Ctrl+Alt+M", for the bar's tooltips
};
void SetMeetingHooks(MeetingHooks hooks);

bool StartMeetingRecording(const MeetingRecordOptions& o, std::wstring* error = nullptr);
// Starting, recording or saving.
bool MeetingRecorderActive();
// Recording (not starting or saving): Mark and Pause work.
bool MeetingRecording();
bool MeetingPaused();
double MeetingElapsed();
void ToggleMeetingPause();
// Marks this moment ("Marked moment N"). False when not recording.
bool MarkMeetingMoment(const std::wstring& label = {}, double at = -1);  // at: recording time; -1 = now
void StopMeetingRecording(bool discard = false, const std::wstring& reason = {});
// The meeting being recorded (markers so far, title…), or null.
const Meeting* RecordingMeeting();
// `fn` runs once, when the current recording is over: with the saved meeting, or null (discarded, failed).
void WhenMeetingFinishes(std::function<void(const Meeting*)> fn);

// Meetings whose mix failed or was cut off (the app quit while saving) get their meeting.m4a now, one at a time on a
// worker thread. Called at launch.
void RetryMeetingMixes();

// Choices for Settings: (id, name). The first is "" (the default microphone / every app).
std::vector<std::pair<std::wstring, std::wstring>> MeetingMicrophones(const std::wstring& current);
std::vector<std::pair<std::wstring, std::wstring>> MeetingAppChoices(const std::wstring& current);
// "Zoom" for "Zoom.exe" (known meeting apps by name, others as their exe without .exe).
std::wstring MeetingAppName(const std::wstring& exe);

// Noticing a call (MeetingDetector.swift): every 3 s, which apps are using the microphone (Windows' privacy records, never
// any sound). A meeting app starting offers once to record the call; when it stops for 20 s while one records, it
// offers to stop. `on`: MeetingDetect.
void ApplyMeetingDetector(bool on);
// The meeting app among the apps using the microphone (ConsentStore key names: a packaged app's family name, or a
// desktop app's path with # for \), or empty.
std::wstring CallAppOf(const std::vector<std::wstring>& micUsers);
std::vector<std::wstring> AppsUsingMicrophone();

// The bar drawn into a picture (tests, snapshots).
BitmapPtr MeetingHudSnapshot(double elapsed, float others, float you, int markers, bool paused, bool hasOthers = true, bool hasYou = true);

// Tests: sound sources instead of real devices. `fn(others)` returns interleaved 48 kHz float for the time since the last
// call (stereo for others, mono for you); null sources mean "not available".
class MeetingTestSource {
public:
    virtual ~MeetingTestSource() = default;
    virtual bool Read(std::vector<float>& out) = 0;  // false: the device went away
};
extern std::function<std::unique_ptr<MeetingTestSource>(bool others)> g_meetingTestSources;

}  // namespace ather
