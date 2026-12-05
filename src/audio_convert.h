#pragma once
// "Save the recording as" (AudioConvert.swift): a meeting's sound written as M4A, WAV or FLAC (or a voice recorder's
// original file copied) next to its other files. Never over one of the meeting's own files, never over the source, and
// through a temporary file that replaces the destination only when it's complete. M4A through Media Foundation's AAC
// encoder, WAV written here (16-bit PCM), FLAC only when Windows' FLAC encoder can be created. No MP3, no AIFF.
#include <optional>
#include <string>
#include <vector>

#include "meeting.h"

namespace ather {

enum class AudioFormat { M4a, Wav, Flac, Original };
const wchar_t* AudioFormatKey(AudioFormat f);    // m4a, wav, flac, original (the Mac's AudioFormat raw values)
const wchar_t* AudioFormatLabel(AudioFormat f);  // "M4A (AAC): small, plays everywhere"
std::optional<AudioFormat> AudioFormatFromKey(const std::wstring& key);
// Whether Windows can write FLAC here (its encoder and FLAC container); checked once by writing a moment of silence.
bool FlacAvailable();
// The formats a meeting can be saved as: M4A, WAV, FLAC when available, the original when it has one.
std::vector<AudioFormat> AudioFormatsFor(const Meeting& m);

namespace audio_convert {
// The meeting's own files, which a saved copy never replaces (compared ignoring case).
bool IsReservedName(const std::wstring& fileName);
// A voice recorder's original file (recorder.ogg), or empty.
std::wstring Original(const Meeting& m);
// The best source: the cleaned-up sound when it's on, else the recorder's original, else the meeting's audio.
std::wstring Source(const Meeting& m);
// "<title>.<ext>" in the meeting's folder, or "<title> (saved).<ext>" when that is one of the meeting's own files.
std::wstring Destination(const Meeting& m, const std::wstring& ext);
// Writes `src` as `f` to `dst` through a temporary file. Refuses to write over `src`. Blocking (COM initialized).
bool Convert(const std::wstring& src, AudioFormat f, const std::wstring& dst, std::wstring* error);
// Saves the meeting's recording as `f` beside its other files; `out` gets the file. Blocking (COM initialized).
bool Save(const Meeting& m, AudioFormat f, std::wstring* out, std::wstring* error);
}  // namespace audio_convert

}  // namespace ather
