# Handoff: Boya Notra Neo recorder on Windows

> **Updated 2026-12-05:** this is now milestone 9 of [HANDOFF-windows-audio-parity.md](HANDOFF-windows-audio-parity.md),
> which brings Meetings, the audio gallery and the palette tabs to Windows first. Work on that document's branch
> (`intent/audio-parity-windows`) and in its `docs/intent/audio-parity-windows/` records. Where the two disagree, the
> umbrella document wins.

You're bringing the **Boya Notra Neo voice recorder** feature to the **Windows** build of Ather Screenshot. That build is C++20 with Win32, GDI+, WIC, Media Foundation and WinRT. Its code is in `src/`, and it's built with `build.bat` and tested with `test.bat`.

The Mac app already has this feature. It's on branch `feature/boya-neo-recorder` and has been tested end to end with a real device. Your job is the same behavior, written the Windows way. Don't port the Swift line by line.

- **Reference implementation:** read these in `macos/Sources/AtherScreenshot/`. When this document and the Swift code disagree, the Swift code is right.
  - `BoyaNeo.swift`: the protocol, the Bluetooth link and the collector
  - `RecorderSetup.swift`: first-time setup and the sidebar card
  - `AudioConvert.swift`: saving to other formats
  - `AgentClients.swift`: one-click Connect for AI apps
  - `MeetingAgent.swift`: the agent tools
- **Tests to mirror:** `macos/Tests/AtherScreenshotTests/BoyaNeoTests.swift`.
- **Ground rules:**
  - Keep a single exe and add no third-party dependencies.
  - Settings go in `%APPDATA%\AtherScreenshot\settings.ini`, using the same key names as the Mac.
  - Keep `build.bat` free of warnings.
  - Don't change the version (`src/version.h`), and don't publish, tag or release anything.
  - Never commit the owner's recordings.
- **CI:** the Windows build and test gate runs on pushes to `intent/**` branches (`.github/workflows/check.yml`). Work on `intent/audio-parity-windows` and record decisions in `docs/intent/audio-parity-windows/` (see the umbrella handoff).
- **Product philosophy:** hide controls until they're needed and give one good default instead of a set of options. When unsure, pick the quieter option.

## Meetings come first now

On the Mac, each recording becomes a **meeting**, which then gets transcribed, edited and exported. Windows Meetings is now milestones 2–5 of the umbrella handoff, built before this. So do phase A and phase B below **together**: each collected recording becomes a meeting with a transcript, and the sidebar card goes in the Meetings window. The phases are kept below only to show what depends on what:

- **Phase A (do this):** the recorder works on its own. It does setup, collects recordings, keeps the original, converts to M4A/WAV, offers Connect for AI apps, and provides agent tools. Store each recording in the **same folder layout a meeting uses** (below). When Windows Meetings arrives later, it then picks the recordings up without a migration.
- **Phase B (later, together with Windows Meetings):** turn each recording into a meeting with a transcript, and add the Meetings sidebar card.

Folder layout per recording, matching the Mac's `MeetingImport`:

```
<captures folder>\Meetings\<yyyy-MM-dd HH-mm> Boya Neo <yyyy-MM-dd HH.mm>\
    recorder.ogg      the exact bytes from the device (Ogg Opus, 48 kHz mono, about 16 kbps)
    meeting.m4a       decoded copy, AAC (optional in phase A if Opus decoding isn't available, see below)
    meeting.json      the full Mac schema (see the umbrella handoff's "Meeting data contract"). There is no "source" key:
                      a meeting counts as from the voice recorder when its folder holds recorder.ogg.
```

## Milestones (in this order)

| # | Milestone | Done when |
|---|---|---|
| 0 | **Spike: decoding Opus on Windows** (see "Audio" below) | You know whether `recorder.ogg` can be decoded with only built-in Windows components, and you've written that down in DECISIONS.md |
| 1 | Protocol codec (pure C++, no Bluetooth) plus unit tests | The test vectors below pass in `test.bat` |
| 2 | BLE link: scan, connect, heartbeat, read name and serial | It reads the name and serial from a real Neo |
| 3 | File transfer plus collector: poll, pull, check, dedupe, save | A new recording on the device shows up in the folder within about 10 s |
| 4 | First-time setup window plus Settings row plus tray/palette command | A new user goes from nothing to a collected test recording without help |
| 5 | Saving in other formats (M4A, WAV; FLAC if Media Foundation's encoder is present) | Each format plays in Windows Media Player |
| 6 | Agent tools plus one-click Connect for AI apps | Claude Desktop sees the tools after one click and a restart |
| 7 | README and RELEASE_NOTES (Windows section) | |

## 1. Protocol (verified against a real device)

These are the GATT IDs:

- **Service:** `D8528400-66F0-40FF-8F3D-BC7A9853E04A`
- **Write characteristic:** `D8528401-…` (write **without response**)
- **Notify characteristic:** `D8528402-…` (subscribe to notifications)
- **Advertised local name:** `Boya Notra Neo` (match case-insensitively)
- **No pairing or bonding.** Don't call `DeviceInformation.Pairing`.
- **Idle timeout:** the device drops the link after about 30 s with no traffic, so the heartbeat is mandatory.
- **One connection at a time:** while the phone's Boya app is connected, the Neo doesn't advertise. While it's on USB-C, Bluetooth is off; USB carries only audio (it's a UAC device, VID `0x2f05`, PID `0x4740`), never files.

### Frame

```
0x55 | flags u8 | len u16LE | msgID u16LE | src[4] | dst[4] | channel u16LE | payload[len] | sum8
```

- `sum8` is the 8-bit wrapping sum of every byte before it. A frame is 17 bytes plus `len`.
- **Nodes:** app is `01 01 1D 00`, device is `01 02 25 00`, broadcast is `00 00 00 00`.
- **Flags:**
  - `0x10`: command or ack (what you send)
  - `0x11`: the device's data reply
  - `0x12`: heartbeat
- **Channels:**
  - `0x0000`: heartbeat
  - `0x0017`: serial number
  - `0x0018`: name
  - `0x8007`: file transfer
- **Commands:** the `msgID` counts up from 1 per channel, separately for each channel.
- **Notifications can split or join frames.** Keep a buffer, resync on `0x55`, and accept only frames whose length and sum check out; otherwise drop one byte and retry. See `NeoWire.Assembler`.

### Heartbeat (every 4 s, from connect until disconnect)

```
index i = 0, 1, 2, …
msgID   = 0x0015 + i
counter = 0xFC15 + 0x18 * i         (u16, wraps)
payload = 00 60 09 00 02 0A <counter u16LE> 00 00 00 00 2C
flags 0x12, src app, dst broadcast, channel 0x0000
```

The msgID and the counter are **two separate sequences**. Getting either one wrong freezes the command channel even though the link stays up.

### Reading an attribute (name or serial)

- **Request:** send flags `0x10` on the channel with payload `00 00 00`.
- **Reply:** a frame with flags `0x11` on the same channel, with payload `00 <ascii value> <crc16 LE>`. Strip the leading `00` and the last 2 bytes.

### CRC-16

CRC-16/ARC: reflected polynomial `0xA001`, init 0, no final XOR, little-endian on the wire. Test vectors:

- `crc16(00 "Boya Notra Neo")` → bytes `C9 64`
- `crc16(04 01 12)` → bytes `C0 5C`

### File channel `0x8007`

Every payload on this channel is wrapped like this:

```
AA | crc32(body) u32LE | body | crc16(AA..body) u16LE
```

- `crc32` is the zlib/IEEE CRC-32. On Windows, use `RtlComputeCrc32`, or a 20-line table implementation.
- `body` is `kind u8 | len u16LE | data`.
- In replies, `kind` is at payload byte 5, `len` at bytes 6–7, and data starts at byte 8.

The transfer, step by step:

| Step | You send (body) | Device replies (kind, data) |
|---|---|---|
| Is there a new recording? | `86 02 00 E7 03` | `0x86`, data[0..3] = **key** u32LE. No reply within 3 s means nothing is pending. |
| Open it | `81 04 00 <key u32LE>` | `0x81`, data = md5[16] + size u32LE at offset 16 (at least 24 bytes) |
| Pull it | `82 08 00 <key u32LE> <offset u32LE = 0>` | a stream of `0x82`, each with data = seq u32 + **offset** u32LE (at 4) + **len** u16LE (at 8) + bytes (from 10), then one `0x84` ("done") |
| Acknowledge | `85 04 00 <key u32LE>` | none |

- **Place chunks by offset.** Hold any chunk that arrives early and append it when the gap fills.
- **Stop when:**
  - `0x84` arrives, or
  - you have `size` bytes, or
  - 3 waits of 6 s each pass with nothing.
- Check the result's MD5 against the announced one (`BCryptHash` with MD5). If they differ, keep the file anyway, mark it unverified, and try again next time.

### What the device does and doesn't do

- **It only offers the newest unsynced recording, and there's no file list.** So collecting means: stay connected, poll every ~3 s, pull whatever is offered.
- **It may offer the same recording again later.** Dedupe by MD5. Keep the last 1000 MD5s in settings (Mac key: `RecorderSeenTakes`) and skip any MD5 already seen.

## 2. Bluetooth on Windows (WinRT)

- **Scanning:** use `BluetoothLEAdvertisementWatcher` with `ScanningMode = Active`, and filter by local name.
  - Keep a smoothed RSSI per address: `(old*2 + new)/3`, where 127 means unknown and counts as −100.
  - Show the list strongest first.
- **Signal bars:**
  - 4 bars at ≥ −55
  - 3 at ≥ −67
  - 2 at ≥ −78
  - 1 at ≥ −90
  - The strongest gets a "Closest" badge.
- **Identity:** use the **Bluetooth address** (u64). Unlike macOS's per-Mac UUID, it's stable on Windows. Save it as `RecorderDeviceID` (hex). Also save `RecorderDeviceSerial` and `RecorderDeviceName`.
  - Collect only from that address. **Never connect to a coworker's Neo.**
- **Connect:**
  1. Call `BluetoothLEDevice::FromBluetoothAddressAsync`.
  2. Call `GattSession::FromDeviceIdAsync`, then set `MaintainConnection = true`.
  3. Call `GetGattServicesForUuidAsync(service, BluetoothCacheMode::Uncached)`, then get the two characteristics.
  4. Write `GattClientCharacteristicConfigurationDescriptorValue::Notify`, and subscribe to `ValueChanged`.
  5. Start the 4 s heartbeat timer, then read the name and serial.
- **Writing:** call `WriteValueAsync(buffer, GattWriteOption::WriteWithoutResponse)`.
- **Threading:** WinRT callbacks arrive on a thread pool. Marshal frames to one worker thread (or the UI thread with `PostMessage`) so the collector's state lives on a single thread, as the Mac does on the main actor.
- **Detecting a disconnect:** watch `BluetoothLEDevice::ConnectionStatusChanged`. When it fires, tear down, wait `min(60, 10 × misses)` s, and try again.
- **Errors to show (Windows wording):**
  - Bluetooth is off: send people to `ms-settings:bluetooth`.
  - No adapter: say this PC has no Bluetooth.
  - Recorder not found: suggest pressing Record once to wake it, unplugging USB, and closing the Boya app or turning off the phone's Bluetooth.
  - Windows has no per-app Bluetooth permission prompt for desktop apps, so there's no "Privacy" step.
- **Compatibility:** WinRT BLE needs Windows 10 1803 or later. Check `ApiInformation` and say so if it's missing.

## 3. First-time setup (match the Mac's three steps)

Mac screenshots of each step can be made with `ATHER_TEST_OUT=<dir> xcrun swift test --filter RecorderSnapshot` (in `macos/`). Mirror the layout and wording.

- **Window:** a 520×500 dark window titled "Connect your voice recorder".
- **Stepper:** **Get ready → Pick yours → Test**.
  1. **Get ready:** a checklist with three items:
     - Turn the recorder on and keep it near this PC.
     - Unplug its USB cable.
     - Close the Boya app on your phone, or turn the phone's Bluetooth off.
     - Then a "Search" button.
  2. **Pick yours:** scan for 6 s, updating the list as it grows.
     - Each row shows the name, a distance label and signal bars, and the strongest has a "Closest" badge.
     - One Neo is preselected. With several, tell people to hold theirs next to the PC.
  3. **Connecting, then Test:** show the serial and ask for a 5-second test recording.
     - Wait up to 600 s for it to arrive, showing progress while it does.
     - Offer "Skip".
  4. **Done:** offer "Open the recording" and "Done".
  5. **Problem:** a title and a fix, plus "Try again".
- **Where it's reached:**
  - the tray menu
  - the palette command "Collect recordings from Boya Notra Neo: start / stop" (CLI name `neo`, command `CollectFromRecorder`)
  - Settings › Meetings › "Voice recorder"
- **Settings row:** shows status and has "Set up a different recorder" and "Forget".
- **The tray/palette command opens setup if no recorder is set up yet.** Otherwise it starts or pauses collecting.
- **Pausing** lets go of the device, so the phone app can connect again. Show a toast: "Recorder paused · The Boya app can connect to it again."
- **Auto-start at launch:** only if `RecorderAutoCollect` is on and a device is set. Turn it on when setup succeeds.
- **Status text** (same as the Mac):
  - "Ready"
  - "Connecting…"
  - "Receiving… 40%"
  - "Not nearby · keeps trying"
  - "Paused"

## 4. Audio

- **Always keep the original `recorder.ogg` byte for byte.**
- **Decoding Ogg Opus (milestone 0 spike):**
  - Windows 10 and 11 ship an Opus **decoder** MFT (`MFAudioFormat_Opus`) but no **Ogg** demuxer, so plan to write a small Ogg page parser (a few dozen lines).
  - Skip the `OpusHead` and `OpusTags` packets, then feed each packet to the decoder MFT and honor the pre-skip (3840 samples here).
  - Check that the MFT exists on a clean Windows 10 install, without the Store's "Web Media Extensions".
  - **If it's not reliably there:** in phase A, keep `.ogg` only, and offer "Save as M4A/WAV" only where decoding works. Write the decision down. Don't bundle libopus without the owner's approval, since that's a third-party dependency.
- **Encoding:** M4A (AAC 128 kbps) and WAV (16-bit) through Media Foundation's Sink Writer. `src/media.cpp` and `src/videoio.cpp` already use it.
  - FLAC: Windows 10 and later has a FLAC encoder MFT. Offer FLAC only if creating it succeeds.
  - Don't offer AIFF or MP3 (the Mac doesn't either).
- **Output name:** the meeting folder name with the new extension, e.g. `… Boya Neo 2026-12-05 12.56.m4a`, written into the recording's folder.

## 5. AI agents

### Tools

Add these to `src/mcp.cpp`, with the same names and schemas as `MeetingAgent.swift`:

| Tool | Arguments | Returns |
|---|---|---|
| `recorder_status` (read-only) | none | `{ set_up, serial, name, collecting, state, last_recording }`. When it's not set up, also `how_to_set_up` (a sentence pointing at the tray/palette command). |
| `collect_from_recorder` | `wait_seconds` (default 30, max 600) | Starts collecting if needed. Waits for the next new recording and returns its folder, duration and paths, or `{ collected: false }` on timeout. |
| `save_meeting_audio` | `id`, `format` (`m4a`, `wav`, `flac` or `original`) | The saved file's path |

Add these three to the agent instructions text, as `Agent.swift` does on the Mac.

### One-click Connect

In Settings › AI agents, add a list of apps, each with a Connect or Disconnect button. Mirror `AgentClients.swift`. The entry it writes is always:

```json
"ather-screenshot": { "command": "<full path to AtherScreenshot.exe>", "args": ["--mcp"] }
```

The `--mcp` stdio bridge already exists on Windows (`RunAgentBridge` in `src/main.cpp`). Config files on Windows, where the first existing candidate wins:

| App | Config | Format | Installed if |
|---|---|---|---|
| Claude (desktop) | `%APPDATA%\Claude\claude_desktop_config.json` | JSON, `mcpServers` | the file or `%LOCALAPPDATA%\AnthropicClaude` exists |
| Claude Code | `%USERPROFILE%\.claude.json` (top-level `mcpServers`, add `"type": "stdio"`) | JSON | the file or `%USERPROFILE%\.claude` exists |
| Codex and ChatGPT | `%USERPROFILE%\.codex\config.toml` | TOML, our own `[mcp_servers.ather-screenshot]` table | `%USERPROFILE%\.codex` exists |
| Antigravity | `%USERPROFILE%\.gemini\antigravity\mcp_config.json`, then `%USERPROFILE%\.gemini\config\mcp_config.json` | JSON, `mcpServers` | either file or the folder exists |
| Cursor | `%USERPROFILE%\.cursor\mcp.json` | JSON, `mcpServers` | `%USERPROFILE%\.cursor` exists |

Rules (each is covered by a Mac test; mirror them):

- Before every change, copy the file to `<file>.ather-backup`.
- **Merge, never replace.** Keep every other server and setting. `src/json.cpp` must round-trip unknown keys and preserve their order where it can.
- An empty or missing file counts as `{}`. Antigravity ships an empty file.
- If a file **isn't valid JSON**, leave it untouched. Show "Its config file isn't valid JSON; fix it first." with a "Show config" button.
- **TOML:** append the block below. Disconnect removes exactly that block, its comment line and the blank line before it, so the file goes back to identical bytes. Connecting twice leaves one table.

  ```
  # Added by Ather Screenshot (Settings › AI agents)
  [mcp_servers.ather-screenshot]
  command = "C:\\…\\AtherScreenshot.exe"
  args = ["--mcp"]
  ```

  TOML strings escape `\` and `"`.
- **Row states:**
  - Not installed
  - Connect
  - Connected ✓ + Disconnect
  - "Use this copy", when the entry points at a different exe
  - Unreadable
- Connecting also turns on `AllowAgents`, then shows "<App> connected. Restart <App> to finish."

## 6. Tests to write (mirror `BoyaNeoTests.swift`)

- The two CRC-16 vectors above.
- A frame round-trips through encode and decode, and a corrupted payload byte fails the sum.
- Heartbeats 0 and 1:
  - msgIDs are `0x0015` and `0x0016`.
  - Counter bytes are `15 FC` and `2D FC`.
  - dst is broadcast and the channel is 0.
- **Assembler:** given 2 junk bytes plus two frames back to back, fed as 10 bytes and then the rest, it returns nothing after the first feed and msgIDs 1 and 2 after the second.
- File payload: starts with `AA`, the trailing CRC-16 matches, and parsing `86 02 00 E7 03` gives kind `0x86` and data `E7 03`.
- Signal bars: −45 gives 4, −70 gives 2, −100 gives 0.
- Agent config:
  - JSON connect keeps other servers and keys, writes a backup, and disconnect removes only our entry.
  - An empty file works.
  - A broken file throws and is left byte-identical.
  - TOML add, add again, then remove gives back the original bytes.
- The command is listed: `neo` maps to `CollectFromRecorder`.
- **Real-device test (manual, write it down in `findings.md`):**
  - setup on a PC with no recorder configured
  - a test recording arrives
  - pausing lets the phone app connect
  - going out of range and coming back reconnects
  - the same recording offered twice is collected once

## 7. Known Mac follow-ups to stay aware of

- **Clean up the sound landed on the Mac** (`SoundCleanup.swift`) and runs automatically on new Neo recordings. Windows gets it in milestone 8 of the umbrella handoff, without voice isolation (Windows has no offline API for it).
- **Mac recorder behaviour learned since this was written** (all in `BoyaNeo.swift`; mirror it):
  - **Don't pull files while the Neo records.** A file request while the device is recording cancels the recording. Read status attribute `0x16` on channel `0x21` (2 = recording, 0 = idle) and only poll for files when it's idle.
  - **The device puts its mic gain back to 24 dB on its own.** Re-check the gain about every 30 s and write it again only while idle.
  - **Queued commands time out.** "Start recording" gives up after 20 s and "stop" after 60 s, each with a message, if the recorder never connects.
  - **Stale replies:** clear old frames for a channel before reading an attribute. Never read channel `0x1E`.
  - **Collecting doesn't get a pinned palette row.** With auto-collect on it runs all the time (see the umbrella handoff, palette tabs).
- **Mac crash fix:** a crash when opening a short meeting while a longer one was on screen was fixed in `WordChip` (`MeetingsWindow.swift`). Keep it in mind when you build Windows Meetings, because the same mistake (a view reading a shared array by a stale index) is easy to make in Win32 list drawing too.
