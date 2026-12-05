#pragma once
// Reading, writing and mixing meeting sound (Windows: Media Foundation). Blocking: call from worker threads with COM
// initialized, except where noted.
#include <string>

#include "audio_dsp.h"
#include "meeting.h"

namespace ather {

// Any sound file Media Foundation can read, whole, at its own rate and channels.
bool ReadPcm(const std::wstring& path, PcmBuffer* out);
// AAC in an MPEG-4 file (.m4a): 128 kbps stereo, 96 kbps mono.
bool WriteAac(const std::wstring& path, const PcmBuffer& pcm, std::wstring* error);
// Writes to `<path>.part` beside it, then replaces `path`, so a cut-off write never leaves a broken file.
bool WriteAacSafely(const std::wstring& path, const PcmBuffer& pcm, std::wstring* error);

// meeting.m4a from the meeting's tracks (both at 0.9 so two voices at once keep headroom), written to .mixing.m4a
// first. The tracks always stay.
bool MixMeetingTracks(const Meeting& m, std::wstring* error);
// True when the meeting has tracks but no meeting.m4a (a mix that failed or was cut off).
bool NeedsMix(const Meeting& m);

}  // namespace ather
