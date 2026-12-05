#include "opus_decode.h"

#include "common.h"  // first: Windows without min/max macros

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "json.h"
#include "media.h"
#include "meeting_store.h"
#include "ogg_opus.h"
#include "selftest.h"

using Microsoft::WRL::ComPtr;

namespace ather {

const wchar_t kNoOpusDecoderMessage[] =
    L"Windows can't decode Opus on this PC. Install the free \"Web Media Extensions\" from the Microsoft Store, then "
    L"open the recording again; the original is kept as recorder.ogg meanwhile.";

namespace {

// MFAudioFormat_Opus (WAVE_FORMAT_OPUS 0x704F), spelled out so older SDKs build.
const GUID kOpusSubtype = {0x0000704F, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

ComPtr<IMFTransform> NewDecoder() {
    EnsureMediaFoundation();
    MFT_REGISTER_TYPE_INFO in{MFMediaType_Audio, kOpusSubtype};
    IMFActivate** acts = nullptr;
    UINT32 count = 0;
    ComPtr<IMFTransform> mft;
    if (SUCCEEDED(MFTEnumEx(MFT_CATEGORY_AUDIO_DECODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in,
                            nullptr, &acts, &count))) {
        for (UINT32 i = 0; i < count; ++i) {
            if (!mft) acts[i]->ActivateObject(IID_PPV_ARGS(&mft));
            acts[i]->Release();
        }
        CoTaskMemFree(acts);
    }
    return mft;
}

HRESULT SetInput(IMFTransform* mft, const OggOpus& o, bool withHead) {
    ComPtr<IMFMediaType> t;
    HRESULT hr = MFCreateMediaType(&t);
    if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_SUBTYPE, kOpusSubtype);
    if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, (UINT32)o.channels);
    if (SUCCEEDED(hr) && withHead) hr = t->SetBlob(MF_MT_USER_DATA, o.head.data(), (UINT32)o.head.size());
    if (SUCCEEDED(hr)) hr = mft->SetInputType(0, t.Get(), 0);
    return hr;
}

// Float output when offered, else 16-bit PCM. `isFloat`/`channels` say which.
HRESULT SetOutput(IMFTransform* mft, bool* isFloat, int* channels, int* rate) {
    ComPtr<IMFMediaType> pcm;
    for (DWORD i = 0;; ++i) {
        ComPtr<IMFMediaType> t;
        if (FAILED(mft->GetOutputAvailableType(0, i, &t))) break;
        GUID sub{};
        t->GetGUID(MF_MT_SUBTYPE, &sub);
        if (sub == MFAudioFormat_Float) {
            *isFloat = true;
            *channels = (int)MFGetAttributeUINT32(t.Get(), MF_MT_AUDIO_NUM_CHANNELS, 1);
            *rate = (int)MFGetAttributeUINT32(t.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
            return mft->SetOutputType(0, t.Get(), 0);
        }
        if (sub == MFAudioFormat_PCM && !pcm) pcm = t;
    }
    if (!pcm) return MF_E_INVALIDMEDIATYPE;
    *isFloat = false;
    *channels = (int)MFGetAttributeUINT32(pcm.Get(), MF_MT_AUDIO_NUM_CHANNELS, 1);
    *rate = (int)MFGetAttributeUINT32(pcm.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    return mft->SetOutputType(0, pcm.Get(), 0);
}

// Everything the decoder has ready, appended to `out`.
HRESULT Drain(IMFTransform* mft, bool isFloat, std::vector<float>& out) {
    MFT_OUTPUT_STREAM_INFO info{};
    HRESULT hr = mft->GetOutputStreamInfo(0, &info);
    if (FAILED(hr)) return hr;
    const bool provides = (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    while (true) {
        ComPtr<IMFSample> sample;
        if (!provides) {
            ComPtr<IMFMediaBuffer> buf;
            hr = MFCreateMemoryBuffer(std::max<DWORD>(info.cbSize, 48000 * 8 * 4), &buf);
            if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
            if (SUCCEEDED(hr)) hr = sample->AddBuffer(buf.Get());
            if (FAILED(hr)) return hr;
        }
        MFT_OUTPUT_DATA_BUFFER o{};
        o.pSample = sample.Get();
        DWORD status = 0;
        hr = mft->ProcessOutput(0, 1, &o, &status);
        if (o.pEvents) o.pEvents->Release();
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return S_OK;
        if (FAILED(hr)) return hr;
        IMFSample* got = o.pSample;
        ComPtr<IMFMediaBuffer> flat;
        if (got && SUCCEEDED(got->ConvertToContiguousBuffer(&flat))) {
            BYTE* p = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(flat->Lock(&p, nullptr, &len))) {
                if (isFloat) {
                    const float* f = reinterpret_cast<const float*>(p);
                    out.insert(out.end(), f, f + len / 4);
                } else {
                    const int16_t* s = reinterpret_cast<const int16_t*>(p);
                    for (DWORD i = 0; i < len / 2; ++i) out.push_back(s[i] / 32768.f);
                }
                flat->Unlock();
            }
        }
        if (provides && o.pSample) o.pSample->Release();
    }
}

}  // namespace

bool OpusDecoderAvailable() {
    static std::once_flag once;
    static bool available = false;
    std::call_once(once, [] { available = NewDecoder() != nullptr; });
    return available;
}

bool DecodeOggOpusBytes(const std::string& data, PcmBuffer* out, std::wstring* error) {
    auto fail = [&](const std::wstring& e) {
        if (error) *error = e;
        return false;
    };
    OggOpus o;
    if (!ParseOggOpus(data, &o)) return fail(L"It isn't an Ogg Opus recording.");
    ComPtr<IMFTransform> mft = NewDecoder();
    if (!mft) return fail(kNoOpusDecoderMessage);
    HRESULT hr = SetInput(mft.Get(), o, true);
    if (FAILED(hr)) hr = SetInput(mft.Get(), o, false);
    bool isFloat = true;
    int channels = o.channels, rate = 48000;
    if (SUCCEEDED(hr)) hr = SetOutput(mft.Get(), &isFloat, &channels, &rate);
    if (FAILED(hr)) {
        wchar_t msg[96];
        swprintf_s(msg, L"Windows' Opus decoder refused this recording (0x%08lX).", (unsigned long)hr);
        return fail(msg);
    }
    mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    std::vector<float> pcm;
    LONGLONG t = 0;
    for (const auto& packet : o.packets) {
        ComPtr<IMFMediaBuffer> buf;
        ComPtr<IMFSample> sample;
        hr = MFCreateMemoryBuffer((DWORD)packet.size(), &buf);
        BYTE* p = nullptr;
        if (SUCCEEDED(hr)) hr = buf->Lock(&p, nullptr, nullptr);
        if (SUCCEEDED(hr)) {
            std::memcpy(p, packet.data(), packet.size());
            buf->Unlock();
            hr = buf->SetCurrentLength((DWORD)packet.size());
        }
        if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
        if (SUCCEEDED(hr)) hr = sample->AddBuffer(buf.Get());
        const LONGLONG dur = (LONGLONG)OpusPacketSamples(packet) * 10'000'000 / 48000;
        if (SUCCEEDED(hr)) hr = sample->SetSampleTime(t);
        if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(dur);
        t += dur;
        if (SUCCEEDED(hr)) {
            hr = mft->ProcessInput(0, sample.Get(), 0);
            if (hr == MF_E_NOTACCEPTING) {
                hr = Drain(mft.Get(), isFloat, pcm);
                if (SUCCEEDED(hr)) hr = mft->ProcessInput(0, sample.Get(), 0);
            }
        }
        if (SUCCEEDED(hr)) hr = Drain(mft.Get(), isFloat, pcm);
        if (FAILED(hr)) {
            wchar_t msg[96];
            swprintf_s(msg, L"Decoding the recording failed (0x%08lX).", (unsigned long)hr);
            return fail(msg);
        }
    }
    mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    mft->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
    Drain(mft.Get(), isFloat, pcm);
    channels = std::max(1, channels);
    rate = rate > 0 ? rate : 48000;
    // The encoder's lead-in (pre-skip) off the start, and anything past the last granule off the end (granules count
    // 48 kHz samples). Some decoders drop the lead-in themselves: then fewer frames came out than the stream holds, and
    // only what is left over the recording's length is trimmed from the start.
    const size_t frames = pcm.size() / (size_t)channels;
    const auto at = [rate](uint64_t samples48) { return (size_t)(samples48 * (uint64_t)rate / 48000); };
    size_t skip = std::min(frames, at(o.preSkip));
    size_t keep = frames - skip;
    if (o.lastGranule > o.preSkip) {
        const size_t length = at(o.lastGranule - o.preSkip);
        skip = frames > length ? std::min(at(o.preSkip), frames - length) : 0;
        keep = std::min(frames - skip, length);
    }
    out->rate = rate;
    out->channels = channels;
    out->samples.assign(pcm.begin() + (ptrdiff_t)(skip * (size_t)channels), pcm.begin() + (ptrdiff_t)((skip + keep) * (size_t)channels));
    if (out->samples.empty()) return fail(L"The recording has no sound.");
    return true;
}

bool DecodeOggOpus(const std::wstring& path, PcmBuffer* out, std::wstring* error) {
    std::string data;
    if (!ReadFileBytes(path, &data)) {
        if (error) *error = L"Can't read " + FileNameOf(path) + L".";
        return false;
    }
    return DecodeOggOpusBytes(data, out, error);
}

// The spike (Neo milestone 0): whether this Windows decodes Opus with what it ships, written to the log, and a
// stream of silent packets decoded to the right length when it does.
ATHER_TEST(opus_decodes_ogg_with_windows_own_decoder) {
    const bool available = OpusDecoderAvailable();
    test::Note(available ? "Windows' Opus decoder is here" : "no Opus decoder on this Windows (Web Media Extensions missing)");
    std::printf("        opus decoder: %s\n", available ? "available" : "missing");
    // One second of 20 ms CELT packets with no frame data (each decodes to 20 ms of silence), pre-skip 312.
    const std::string ogg = WriteOggOpus(std::vector<std::vector<uint8_t>>(50, std::vector<uint8_t>{0xF8}), 1, 312);
    PcmBuffer pcm;
    std::wstring err;
    const bool ok = DecodeOggOpusBytes(ogg, &pcm, &err);
    if (!available) {
        CHECK(!ok && err == kNoOpusDecoderMessage);
        return;
    }
    if (!ok) test::Note("decode failed: " + ToUtf8(err));
    test::Note("decoded " + std::to_string(pcm.Frames()) + " frames, " + std::to_string(pcm.channels) + " ch at " + std::to_string(pcm.rate) + " Hz");
    std::printf("        opus decoded: %zu frames, %d ch, %d Hz\n", pcm.Frames(), pcm.channels, pcm.rate);
    CHECK(ok);
    CHECK_EQ(pcm.rate, 48000);
    CHECK_EQ(pcm.Frames(), (size_t)(50 * 960 - 312));
    float peak = 0;
    for (float v : pcm.samples) peak = std::max(peak, std::fabs(v));
    CHECK(peak < 0.01f);
    CHECK(!DecodeOggOpusBytes("not ogg", &pcm, &err));
}

}  // namespace ather
