#pragma once
// One-click Connect for AI apps (AgentClients.swift): adding and removing the one "ather-screenshot" entry in an app's
// own MCP config, as text in and text out. JSON configs are merged (every other server and setting kept, in order); a
// TOML config gets our own table appended, and removing it gives back the file's bytes exactly. No file access here.
#include <string>

namespace ather::agent_config {

constexpr char kServerName[] = "ather-screenshot";

enum class State { Off, On, OtherCopy, Unreadable };

// `exe`: this copy's full path (UTF-8). `typeStdio`: also write "type": "stdio" (Claude Code).
// An empty or blank text is an empty config; text that isn't a JSON object is refused (false, `error`).
State JsonState(const std::string& text, const std::string& exe);
bool JsonConnect(const std::string& text, const std::string& exe, bool typeStdio, std::string* out, std::string* error);
bool JsonDisconnect(const std::string& text, std::string* out, std::string* error);

State TomlState(const std::string& text, const std::string& exe);
std::string TomlConnect(const std::string& text, const std::string& exe);
std::string TomlDisconnect(const std::string& text);
// "\n# Added by Ather Screenshot (Settings › AI agents)\n[mcp_servers.ather-screenshot]\ncommand = …\nargs = [\"--mcp\"]\n"
std::string TomlEntry(const std::string& exe);
std::string TomlString(const std::string& s);  // quoted, \ and " escaped
// Where our table is (with its comment line, the blank line before it and its sub-tables): [begin, end), or false.
bool TomlBlock(const std::string& text, size_t* begin, size_t* end);

}  // namespace ather::agent_config
