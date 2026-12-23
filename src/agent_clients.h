#pragma once
// The AI apps on this PC that one click connects to Ather Screenshot's MCP server (AgentClients.swift): Claude (desktop),
// Claude Code, Codex and ChatGPT (sharing ~/.codex/config.toml), Antigravity and Cursor. Connecting adds one
// "ather-screenshot" entry ({"command": this exe, "args": ["--mcp"]}) to the app's own config, keeping a copy of the
// file as <file>.ather-backup first; disconnecting removes only that entry (agent_config.h does the editing).
#include <string>
#include <vector>

namespace ather {

struct AgentClient {
    std::wstring id, name, detail;
    bool toml = false;
    std::vector<std::wstring> candidates;  // config files, environment variables allowed: the first existing one wins
    std::vector<std::wstring> apps;        // installed if one of these exists
    std::wstring restart;                  // "Restart Cursor"
};

const std::vector<AgentClient>& AgentClients();

enum class AgentClientState { NotInstalled, Off, On, OtherCopy, Unreadable };

std::wstring AgentClientConfig(const AgentClient& c);  // the config file used (it may not exist yet)
AgentClientState AgentClientStateOf(const AgentClient& c, const std::wstring& exe);
// Adds (or replaces) or removes our entry. False with `error` when the file can't be read as its format or written.
bool SetAgentClientConnected(const AgentClient& c, bool connect, const std::wstring& exe, std::wstring* error);

// This copy's AtherScreenshot.exe.
std::wstring ThisExecutable();

}  // namespace ather
