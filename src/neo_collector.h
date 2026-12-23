#pragma once
// This PC's voice recorder (BoyaNeo.swift's NeoCollector): remembers the one Boya Notra Neo it was set up with (never
// a coworker's), stays connected while collecting is on, and turns each new recording into a meeting: the original
// kept as recorder.ogg, decoded to meeting.m4a, its sound cleaned up and transcribed like any other. Settings keys are
// the Mac's (RecorderDeviceID — the Bluetooth address in hex on Windows —, RecorderDeviceSerial, RecorderDeviceName,
// RecorderAutoCollect, RecorderMicGain, RecorderCleanSound). UI thread, except where it says otherwise.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "meeting.h"
#include "neo_link.h"

namespace ather {

struct NeoCollectorHost {
    std::function<std::wstring(const wchar_t* key, const wchar_t* def)> get;  // [Meetings] in settings.ini
    std::function<void(const wchar_t* key, const std::wstring& value)> set;
    std::function<void()> showSetup;  // "Connect your voice recorder"
    std::function<void(const std::wstring& id)> openMeeting;
};
void SetNeoCollectorHost(NeoCollectorHost host);

enum class NeoPhase { Off, Connecting, Waiting, Receiving, Away, Blocked };

bool NeoHasDevice();
bool NeoCollecting();  // started (connected or trying)
bool NeoConnected();
NeoPhase NeoCurrentPhase();
// "Ready · last recording …", "Looking for it…", "Receiving a recording… 40%", "Not nearby · keeps trying", "Paused…".
std::wstring NeoStatusText();
// "Mic 24 dB · battery 71% · 7.6 GB free of 7.7 GB", as far as the recorder reported it.
std::wstring NeoDeviceInfo();
std::wstring NeoDeviceName();
std::wstring NeoDeviceSerial();
// What the recorder last reported (-1 / 0: not yet).
struct NeoReadings {
    int micGain = -1, battery = -1;
    int64_t totalKB = 0, freeKB = 0;
};
NeoReadings NeoCurrentReadings();

// At launch: resume collecting when RecorderAutoCollect is on and a recorder is set up.
void NeoRestore();
// The palette command: set up the first time, otherwise start / pause.
void NeoToggle();
void NeoStart(bool quiet = false);
// Pauses collecting and lets go of the recorder, so the Boya app can connect to it again.
void NeoStop(bool toast = true);
// Forgets the recorder on this PC (to set up another one).
void NeoForget();
// Remembers `link`'s recorder (connected by setup) as this PC's and keeps collecting through it.
void NeoAdopt(std::unique_ptr<NeoLink> link);
// Look for a new recording now instead of on the next poll.
void NeoCheckNow();
// Keeps the recorder's mic at `db` (0: leave it as set on the recorder).
void NeoSetMicGain(int db);
// Starts a recording on the recorder (collecting pauses meanwhile), or stops the one started from here.
void NeoToggleRecording();
bool NeoRecordingFromHere();
// The meeting the newest recording became, and when (NowSeconds); empty / 0 before one arrives.
std::wstring NeoLastTakeId();
double NeoLastTakeTime();

int AddNeoListener(std::function<void()> changed);  // phase, status or device changed
void RemoveNeoListener(int token);

// A recording's bytes saved as a meeting in `folder`: recorder.ogg as received, meeting.m4a when Windows can decode
// Opus, meeting.json. Blocking (COM initialized). `decoded` says whether meeting.m4a was written.
bool SaveNeoTake(const std::string& ogg, const std::wstring& folder, double created, bool transcribe, Meeting* out, bool* decoded,
                 std::wstring* error);
// "Boya Neo 2026-12-05 12.56"
std::wstring NeoTakeTitle(double created);

}  // namespace ather
