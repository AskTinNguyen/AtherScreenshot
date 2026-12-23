#pragma once
// Ogg Opus to PCM with Windows' own Opus decoder (a Media Foundation transform) and the Ogg reader in ogg_opus.h. No
// third-party code. Windows 10 and 11 have the decoder where the "Web Media Extensions" are installed (they are by
// default on most PCs); where they aren't, a voice recorder's recordings are kept as recorder.ogg until they are.
#include <string>

#include "audio_dsp.h"

namespace ather {

// Whether Windows has an Opus decoder here (checked once).
bool OpusDecoderAvailable();
// Decodes an Ogg Opus file (48 kHz, its own channel count), pre-skip and end trimmed. Blocking (COM initialized).
bool DecodeOggOpus(const std::wstring& path, PcmBuffer* out, std::wstring* error);
bool DecodeOggOpusBytes(const std::string& data, PcmBuffer* out, std::wstring* error);
// What to tell someone whose PC has no Opus decoder.
extern const wchar_t kNoOpusDecoderMessage[];

}  // namespace ather
