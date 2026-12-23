#pragma once
// The Bluetooth LE link to a Boya Notra Neo (BoyaNeo.swift's NeoLink), through Windows' Bluetooth API (WinRT). Every
// call blocks: use one link from one worker thread (COM initialized, multithreaded). Notifications arrive on Windows'
// thread pool and are queued for that thread; the 4-second keep-alive runs on a thread of its own while connected.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "neo_wire.h"

namespace ather {

// A recorder seen while scanning: its Bluetooth address (stable on Windows) and smoothed signal strength.
struct NeoFound {
    uint64_t address = 0;
    int rssi = -100;
    int Bars() const { return neo::SignalBars(rssi); }
};

enum class NeoError { None, NoBluetooth, BluetoothOff, NotFound, Disconnected, Incomplete };
// What to tell someone, in Windows' words.
std::wstring NeoErrorText(NeoError e, size_t got = 0, size_t of = 0);

class NeoLink {
public:
    NeoLink();
    ~NeoLink();
    NeoLink(const NeoLink&) = delete;
    NeoLink& operator=(const NeoLink&) = delete;

    // Windows 10 1803 or later with a Bluetooth adapter that's on. NoBluetooth / BluetoothOff otherwise.
    static NeoError Ready();
    // Every Neo in range, strongest first; `update` gets the list as it grows (on Windows' thread pool).
    std::vector<NeoFound> Scan(double seconds, const std::function<void(const std::vector<NeoFound>&)>& update = {});
    // Connects to the recorder at `address` (0: the first Neo found), subscribes, starts the keep-alive and reads its
    // name and serial.
    bool Connect(uint64_t address, double timeoutSeconds, NeoError* error);
    void Disconnect();
    bool Connected() const;
    uint64_t Address() const;
    std::wstring name, serial;
    // Called (on Windows' thread pool) when a connected recorder drops the link.
    std::function<void()> onDisconnect;

    // `00 00 00` on a channel; the reply's value. Nothing when it didn't answer within 3 s.
    std::optional<neo::Bytes> ReadAttr(uint16_t channel);
    // The device's settings and status (battery, mic gain, recording…), with the info reply as a fallback.
    std::map<uint8_t, neo::Bytes> ReadStatus();
    // Recording right now (by its button, the Boya app or this PC); nothing when it didn't answer (count that as yes:
    // asking for files while it records would end the recording).
    std::optional<bool> IsRecording();
    bool SetAttr(uint8_t attr, const neo::Bytes& value);

    // The pending recording's key, or nothing when the device has nothing to hand over.
    std::optional<uint32_t> PendingKey(NeoError* error);
    // Announced metadata of the pending file: md5 (hex) and size.
    bool Open(uint32_t key, std::string* md5, size_t* size);
    // Streams the file (chunks placed by offset). `progress` gets the bytes received so far.
    bool Pull(uint32_t key, size_t size, const std::function<void(size_t)>& progress, neo::Bytes* out, NeoError* error);

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// MD5 of `data` as lowercase hex (Windows' own hashing).
std::string Md5Hex(const uint8_t* data, size_t n);

}  // namespace ather
