#pragma once
// "Connect your voice recorder" (RecorderSetup.swift): Get ready → Pick yours → Test. Finds the Boya Notra Neos in
// range (closest first), connects to the one picked, makes it this PC's recorder and waits for a test recording.
// UI thread.
#include <string>
#include <vector>

#include "common.h"
#include "neo_link.h"

namespace ather {

void ShowRecorderSetup();

enum class RecorderSetupStep { Ready, Searching, Pick, Connecting, Test, Done, Problem };
// The window drawn into a picture without showing it (tests, snapshots). Scale 1 = 96 DPI.
BitmapPtr RecorderSetupSnapshot(RecorderSetupStep step, const std::vector<NeoFound>& found, float scale);

}  // namespace ather
