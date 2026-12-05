#include "neo_link.h"

#include "common.h"  // first: Windows without min/max macros

#include <bcrypt.h>

#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

#pragma comment(lib, "bcrypt")

namespace ather {

namespace wdb = winrt::Windows::Devices::Bluetooth;
namespace adv = winrt::Windows::Devices::Bluetooth::Advertisement;
namespace gatt = winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
namespace wss = winrt::Windows::Storage::Streams;
using winrt::Windows::Foundation::AsyncStatus;

using namespace neo;

std::wstring NeoErrorText(NeoError e, size_t got, size_t of) {
    switch (e) {
        case NeoError::None: return L"";
        case NeoError::NoBluetooth: return L"This PC has no Bluetooth LE (it needs Windows 10 version 1803 or later and a Bluetooth adapter).";
        case NeoError::BluetoothOff: return L"Bluetooth is off on this PC. Turn it on in Settings › Bluetooth & devices.";
        case NeoError::NotFound: return L"Your Boya Notra Neo isn't nearby, or another device is connected to it.";
        case NeoError::Disconnected: return L"The recorder disconnected.";
        case NeoError::Incomplete: return L"The transfer stopped at " + std::to_wstring(got) + L" of " + std::to_wstring(of) + L" bytes.";
    }
    return L"";
}

std::string Md5Hex(const uint8_t* data, size_t n) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    uint8_t digest[16] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) < 0) return "";
    const bool ok = BCryptHash(alg, nullptr, 0, (PUCHAR)data, (ULONG)n, digest, 16) >= 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return "";
    std::string hex;
    char b[3];
    for (uint8_t d : digest) {
        snprintf(b, sizeof(b), "%02x", d);
        hex += b;
    }
    return hex;
}

namespace {

const winrt::guid kServiceGuid{0xD8528400, 0x66F0, 0x40FF, {0x8F, 0x3D, 0xBC, 0x7A, 0x98, 0x53, 0xE0, 0x4A}};
const winrt::guid kWriteGuid{0xD8528401, 0x66F0, 0x40FF, {0x8F, 0x3D, 0xBC, 0x7A, 0x98, 0x53, 0xE0, 0x4A}};
const winrt::guid kNotifyGuid{0xD8528402, 0x66F0, 0x40FF, {0x8F, 0x3D, 0xBC, 0x7A, 0x98, 0x53, 0xE0, 0x4A}};

bool IsNeo(const winrt::hstring& localName) {
    std::wstring n(localName);
    for (auto& c : n) c = (wchar_t)towlower(c);
    return n == kDeviceName;
}

// Waits for a WinRT operation up to `seconds`; nothing (and the operation cancelled) when it takes longer or fails.
template <typename Op>
auto Await(Op op, double seconds) -> std::optional<decltype(op.GetResults())> {
    try {
        if (op.wait_for(std::chrono::milliseconds((int64_t)(seconds * 1000))) != AsyncStatus::Completed) {
            op.Cancel();
            return std::nullopt;
        }
        return op.GetResults();
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}

}  // namespace

// What the notification and connection callbacks share with the link (kept alive by them, so a late callback after
// Disconnect is harmless).
struct LinkState {
    std::mutex m;
    std::condition_variable cv;
    Assembler assembler;
    std::deque<Frame> inbox;
    bool connected = false;
    bool stopBeats = false;
    std::function<void()> onDrop;

    void Received(const Bytes& chunk) {
        {
            std::lock_guard lock(m);
            for (auto& f : assembler.Feed(chunk)) {
                if (f.channel == kChHeartbeat && f.flags != kFlagData) continue;  // telemetry nobody asked for
                inbox.push_back(std::move(f));
                if (inbox.size() > 64) inbox.pop_front();
            }
        }
        cv.notify_all();
    }

    void Dropped() {
        std::function<void()> fn;
        {
            std::lock_guard lock(m);
            if (!connected) return;
            connected = false;
            stopBeats = true;
            fn = onDrop;
        }
        cv.notify_all();
        if (fn) fn();
    }
};

struct NeoLink::Impl {
    std::shared_ptr<LinkState> s = std::make_shared<LinkState>();
    wdb::BluetoothLEDevice device{nullptr};
    gatt::GattDeviceService service{nullptr};
    gatt::GattCharacteristic write{nullptr}, notify{nullptr};
    winrt::event_token valueToken{}, statusToken{};
    std::mutex sendLock;
    std::map<uint16_t, uint16_t> seq;
    int beats = 0;
    std::thread beatThread;
    uint64_t address = 0;

    bool Send(const Bytes& bytes) {
        std::lock_guard lock(sendLock);
        if (!write) return false;
        try {
            wss::DataWriter dw;
            dw.WriteBytes(bytes);
            const auto status = write.WriteValueAsync(dw.DetachBuffer(), gatt::GattWriteOption::WriteWithoutResponse).get();
            return status == gatt::GattCommunicationStatus::Success;
        } catch (const winrt::hresult_error&) {
            return false;
        }
    }

    bool Heartbeat() { return Send(neo::Heartbeat(beats++)); }

    bool Command(uint8_t flags, uint16_t channel, const Bytes& payload) {
        const uint16_t id = (uint16_t)(seq[channel] + 1);
        seq[channel] = id;
        return Send(Encode({flags, id, kAppNode, kDevNode, channel, payload}));
    }

    // The next frame that matches, from those already received or arriving within the timeout.
    std::optional<Frame> Next(double seconds, const std::function<bool(const Frame&)>& match) {
        std::unique_lock lock(s->m);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds((int64_t)(seconds * 1000));
        while (true) {
            for (auto it = s->inbox.begin(); it != s->inbox.end(); ++it)
                if (match(*it)) {
                    Frame f = std::move(*it);
                    s->inbox.erase(it);
                    return f;
                }
            if (!s->connected) return std::nullopt;
            if (s->cv.wait_until(lock, deadline) == std::cv_status::timeout) {
                for (auto it = s->inbox.begin(); it != s->inbox.end(); ++it)
                    if (match(*it)) {
                        Frame f = std::move(*it);
                        s->inbox.erase(it);
                        return f;
                    }
                return std::nullopt;
            }
        }
    }

    void Drop(uint16_t channel, uint8_t flags) {
        std::lock_guard lock(s->m);
        std::erase_if(s->inbox, [&](const Frame& f) { return f.channel == channel && (flags == 0 || f.flags == flags); });
    }

    void Teardown() {
        {
            std::lock_guard lock(s->m);
            s->connected = false;
            s->stopBeats = true;
            s->onDrop = nullptr;
            s->inbox.clear();
            s->assembler = Assembler();
        }
        s->cv.notify_all();
        if (beatThread.joinable()) beatThread.join();
        std::lock_guard lock(sendLock);
        try {
            if (notify && valueToken) notify.ValueChanged(valueToken);
            if (device && statusToken) device.ConnectionStatusChanged(statusToken);
            if (service) service.Close();
            if (device) device.Close();
        } catch (const winrt::hresult_error&) {
        }
        valueToken = {};
        statusToken = {};
        write = nullptr;
        notify = nullptr;
        service = nullptr;
        device = nullptr;
        // A new state for the next connection: callbacks of this one, still in flight, land in the old one.
        s = std::make_shared<LinkState>();
    }
};

NeoLink::NeoLink() : p_(std::make_unique<Impl>()) {}
NeoLink::~NeoLink() { Disconnect(); }

NeoError NeoLink::Ready() {
    try {
        using winrt::Windows::Foundation::Metadata::ApiInformation;
        if (!ApiInformation::IsTypePresent(L"Windows.Devices.Bluetooth.BluetoothAdapter")) return NeoError::NoBluetooth;
        const auto adapter = wdb::BluetoothAdapter::GetDefaultAsync().get();
        if (!adapter || !adapter.IsLowEnergySupported()) return NeoError::NoBluetooth;
        const auto radio = adapter.GetRadioAsync().get();
        if (radio && radio.State() != winrt::Windows::Devices::Radios::RadioState::On) return NeoError::BluetoothOff;
        return NeoError::None;
    } catch (const winrt::hresult_error&) {
        return NeoError::NoBluetooth;
    }
}

std::vector<NeoFound> NeoLink::Scan(double seconds, const std::function<void(const std::vector<NeoFound>&)>& update) {
    struct Seen {
        std::mutex m;
        std::map<uint64_t, int> rssi;
        std::function<void(const std::vector<NeoFound>&)> update;
        std::vector<NeoFound> List() {
            std::vector<NeoFound> out;
            for (const auto& [a, r] : rssi) out.push_back({a, r});
            std::sort(out.begin(), out.end(), [](const NeoFound& x, const NeoFound& y) { return x.rssi > y.rssi; });
            return out;
        }
    };
    auto seen = std::make_shared<Seen>();
    seen->update = update;
    try {
        adv::BluetoothLEAdvertisementWatcher w;
        w.ScanningMode(adv::BluetoothLEScanningMode::Active);
        const auto token = w.Received([seen](const adv::BluetoothLEAdvertisementWatcher&, const adv::BluetoothLEAdvertisementReceivedEventArgs& a) {
            if (!IsNeo(a.Advertisement().LocalName())) return;
            int r = a.RawSignalStrengthInDBm();
            if (r >= 127) r = -100;  // unknown
            std::vector<NeoFound> list;
            {
                std::lock_guard lock(seen->m);
                const auto it = seen->rssi.find(a.BluetoothAddress());
                seen->rssi[a.BluetoothAddress()] = it == seen->rssi.end() ? r : (it->second * 2 + r) / 3;  // smoothed
                list = seen->List();
            }
            if (seen->update) seen->update(list);
        });
        w.Start();
        Sleep((DWORD)(seconds * 1000));
        w.Stop();
        w.Received(token);
    } catch (const winrt::hresult_error&) {
    }
    std::lock_guard lock(seen->m);
    seen->update = nullptr;
    return seen->List();
}

bool NeoLink::Connect(uint64_t address, double timeout, NeoError* error) {
    auto fail = [&](NeoError e) {
        p_->Teardown();
        if (error) *error = e;
        return false;
    };
    Disconnect();
    if (const NeoError r = Ready(); r != NeoError::None) return fail(r);
    const auto start = std::chrono::steady_clock::now();
    auto left = [&] { return std::max(1.0, timeout - std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()); };
    if (!address) {
        // No recorder remembered yet: the first Neo that advertises.
        const auto found = Scan(std::min(timeout, 8.0));
        if (found.empty()) return fail(NeoError::NotFound);
        address = found.front().address;
    }
    auto& p = *p_;
    try {
        const auto device = Await(wdb::BluetoothLEDevice::FromBluetoothAddressAsync(address), left());
        if (!device || !*device) return fail(NeoError::NotFound);
        p.device = *device;
        // Uncached: the recorder answers only when it's in range and nobody else has it.
        const auto services = Await(p.device.GetGattServicesForUuidAsync(kServiceGuid, wdb::BluetoothCacheMode::Uncached), left());
        if (!services || services->Status() != gatt::GattCommunicationStatus::Success || services->Services().Size() == 0)
            return fail(NeoError::NotFound);
        p.service = services->Services().GetAt(0);
        const auto w = Await(p.service.GetCharacteristicsForUuidAsync(kWriteGuid, wdb::BluetoothCacheMode::Uncached), left());
        const auto n = Await(p.service.GetCharacteristicsForUuidAsync(kNotifyGuid, wdb::BluetoothCacheMode::Uncached), left());
        if (!w || !n || w->Status() != gatt::GattCommunicationStatus::Success || n->Status() != gatt::GattCommunicationStatus::Success ||
            w->Characteristics().Size() == 0 || n->Characteristics().Size() == 0)
            return fail(NeoError::NotFound);
        p.write = w->Characteristics().GetAt(0);
        p.notify = n->Characteristics().GetAt(0);
        std::weak_ptr<LinkState> weak = p.s;
        p.valueToken = p.notify.ValueChanged([weak](const gatt::GattCharacteristic&, const gatt::GattValueChangedEventArgs& a) {
            const auto s = weak.lock();
            if (!s) return;
            const auto reader = wss::DataReader::FromBuffer(a.CharacteristicValue());
            Bytes b(reader.UnconsumedBufferLength());
            reader.ReadBytes(b);
            s->Received(b);
        });
        const auto subscribed = Await(p.notify.WriteClientCharacteristicConfigurationDescriptorAsync(
                                          gatt::GattClientCharacteristicConfigurationDescriptorValue::Notify),
                                      left());
        if (!subscribed || *subscribed != gatt::GattCommunicationStatus::Success) return fail(NeoError::NotFound);
        {
            std::lock_guard lock(p.s->m);
            p.s->connected = true;
            p.s->stopBeats = false;
            p.s->onDrop = [this] {
                if (onDisconnect) onDisconnect();
            };
        }
        p.statusToken = p.device.ConnectionStatusChanged([weak](const wdb::BluetoothLEDevice& d, const winrt::Windows::Foundation::IInspectable&) {
            if (d.ConnectionStatus() != wdb::BluetoothConnectionStatus::Disconnected) return;
            if (const auto s = weak.lock()) s->Dropped();
        });
    } catch (const winrt::hresult_error&) {
        return fail(NeoError::NotFound);
    }
    p.address = address;
    // The keep-alive: twice now, then every 4 s (the recorder drops a quiet link after about 30 s).
    p.beats = 0;
    p.seq.clear();
    p.Heartbeat();
    Sleep(400);
    p.Heartbeat();
    p.beatThread = std::thread([this, s = p.s] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        std::unique_lock lock(s->m);
        while (!s->stopBeats) {
            if (s->cv.wait_for(lock, std::chrono::seconds(4), [&] { return s->stopBeats; })) break;
            lock.unlock();
            p_->Heartbeat();
            lock.lock();
        }
        lock.unlock();
        winrt::uninit_apartment();
    });
    name = AttrText(ReadAttr(kChName).value_or(Bytes{}));
    serial = AttrText(ReadAttr(kChSerial).value_or(Bytes{}));
    if (!Connected()) return fail(NeoError::Disconnected);
    return true;
}

void NeoLink::Disconnect() {
    if (!p_->device && !p_->beatThread.joinable()) return;
    p_->Teardown();
    p_->address = 0;
}

bool NeoLink::Connected() const {
    std::lock_guard lock(p_->s->m);
    return p_->s->connected;
}

uint64_t NeoLink::Address() const { return p_->address; }

std::optional<Bytes> NeoLink::ReadAttr(uint16_t channel) {
    p_->Drop(channel, kFlagData);  // a late reply to an earlier read isn't this answer
    p_->Command(kFlagStatus, channel, {0, 0, 0});
    const auto f = p_->Next(3, [channel](const Frame& x) { return x.channel == channel && x.flags == kFlagData; });
    if (!f) return std::nullopt;
    Bytes body = f->payload.size() >= 2 ? Bytes(f->payload.begin(), f->payload.end() - 2) : Bytes{};
    if (!body.empty() && body[0] == 0) body.erase(body.begin());
    return body;
}

std::map<uint8_t, Bytes> NeoLink::ReadStatus() {
    auto out = ParseTlv(ReadAttr(kChStatus).value_or(Bytes{}));
    if (!out.count(kAttrMicGain)) {
        p_->Drop(kChInfo, 0);
        p_->Command(kFlagStatus, kChInfo, {});
        if (const auto f = p_->Next(3, [](const Frame& x) { return x.channel == kChInfo && !x.payload.empty(); }); f && f->payload.size() >= 2)
            for (auto& [k, v] : ParseTlv(Bytes(f->payload.begin(), f->payload.end() - 2))) out.emplace(k, v);
    }
    return out;
}

std::optional<bool> NeoLink::IsRecording() {
    const auto st = ReadStatus();
    const auto it = st.find(kAttrRecord);
    if (it == st.end() || it->second.empty()) return std::nullopt;
    return it->second[0] != 0;
}

bool NeoLink::SetAttr(uint8_t attr, const Bytes& value) { return p_->Command(kFlagStatus, kChSettings, SettingPayload(attr, value)); }

namespace {
Bytes Cat(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
}  // namespace

std::optional<uint32_t> NeoLink::PendingKey(NeoError* error) {
    p_->Command(kFlagStatus, kChFile, FilePayload({0x86, 0x02, 0x00, 0xE7, 0x03}));
    const auto f = p_->Next(3, [](const Frame& x) {
        if (x.channel != kChFile || x.flags != kFlagData) return false;
        const auto r = ParseFile(x.payload);
        return r && r->kind == 0x86;
    });
    const auto r = f ? ParseFile(f->payload) : std::nullopt;
    if (!r || r->body.size() < 4) {
        if (!Connected() && error) *error = NeoError::Disconnected;
        return std::nullopt;
    }
    return U32(r->body, 0);
}

bool NeoLink::Open(uint32_t key, std::string* md5, size_t* size) {
    md5->clear();
    *size = 0;
    p_->Command(kFlagStatus, kChFile, FilePayload(Cat({0x81, 0x04, 0x00}, Le32(key))));
    const auto f = p_->Next(5, [](const Frame& x) {
        if (x.channel != kChFile || x.flags != kFlagData) return false;
        const auto r = ParseFile(x.payload);
        return r && r->kind == 0x81;
    });
    const auto r = f ? ParseFile(f->payload) : std::nullopt;
    if (!r || r->body.size() < 24) return false;
    char b[3];
    for (int i = 0; i < 16; ++i) {
        snprintf(b, sizeof(b), "%02x", r->body[(size_t)i]);
        *md5 += b;
    }
    *size = U32(r->body, 16);
    return true;
}

bool NeoLink::Pull(uint32_t key, size_t size, const std::function<void(size_t)>& progress, Bytes* out, NeoError* error) {
    Bytes data;
    std::map<size_t, Bytes> ahead;
    p_->Command(kFlagStatus, kChFile, FilePayload(Cat(Cat({0x82, 0x08, 0x00}, Le32(key)), Le32(0))));
    int idle = 0;
    while (true) {
        const auto f = p_->Next(6, [](const Frame& x) { return x.channel == kChFile && x.flags == kFlagData; });
        if (!f) {
            if (!Connected()) {
                if (error) *error = NeoError::Disconnected;
                return false;
            }
            ++idle;
            if ((size > 0 && data.size() >= size) || idle >= 3) break;
            continue;
        }
        const auto r = ParseFile(f->payload);
        if (!r) continue;
        if (r->kind == 0x82 && r->body.size() >= 10) {
            const size_t off = U32(r->body, 4), len = U16(r->body, 8);
            const Bytes chunk(r->body.begin() + 10, r->body.begin() + (ptrdiff_t)std::min(r->body.size(), 10 + len));
            if (off == data.size()) {
                data.insert(data.end(), chunk.begin(), chunk.end());
                for (auto it = ahead.find(data.size()); it != ahead.end(); it = ahead.find(data.size())) {
                    data.insert(data.end(), it->second.begin(), it->second.end());
                    ahead.erase(it);
                }
            } else if (off > data.size()) {
                ahead.emplace(off, chunk);
            }
            if (progress) progress(data.size());
        } else if (r->kind == 0x84) {
            break;
        }
    }
    p_->Command(kFlagStatus, kChFile, FilePayload(Cat({0x85, 0x04, 0x00}, Le32(key))));
    if (size > 0 && data.size() < size) {
        if (error) *error = NeoError::Incomplete;
        return false;
    }
    if (size > 0) data.resize(size);
    *out = std::move(data);
    return true;
}

}  // namespace ather
