#pragma once
// AI agents' tools for meetings (MeetingAgent.swift): record a meeting's sound, read its transcript word by word, clean
// it up and cut it, export the edited audio and transcript, open any audio file for the same treatment, organize the
// audio gallery, and work the Boya Notra Neo voice recorder. Whatever a person can do in the Meetings window, an agent
// can do here. Same names, arguments and order as the Mac. Tools run on the UI thread.
#include <vector>

#include "mcp.h"

namespace ather {

class Settings;

std::vector<mcp::Tool> MeetingAgentTools(Settings* settings);

// For the server's instructions.
extern const char kMeetingAgentInstructions[];

}  // namespace ather
