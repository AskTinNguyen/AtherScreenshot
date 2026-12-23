#include "common.h"  // first: sets NOMINMAX before <windows.h>

#include "agent_clients.h"

#include <shlobj.h>

#include "agent_config.h"
#include "json.h"
#include "meeting_store.h"
#include "selftest.h"

namespace ather {

namespace {

std::wstring Expand(const std::wstring& p) {
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = ExpandEnvironmentStringsW(p.c_str(), buf, (DWORD)std::size(buf));
    return n > 0 && n <= std::size(buf) ? std::wstring(buf) : p;
}

bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// The file a link points at (a config kept in a dotfiles folder, say): replacing the link itself would leave the real
// config unchanged. The path as it is when it isn't a link or doesn't exist.
std::wstring WritePath(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return path;
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetFinalPathNameByHandleW(h, buf, (DWORD)std::size(buf), FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= std::size(buf)) return path;
    std::wstring p(buf, n);
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + p.substr(8);
    if (p.rfind(L"\\\\?\\", 0) == 0) return p.substr(4);
    return p;
}

std::string Read(const std::wstring& path) {
    std::string text;
    if (!ReadFileBytes(path, &text)) text.clear();  // missing: an empty config
    return text;
}

std::string WithoutBom(const std::string& s) { return s.rfind("\xEF\xBB\xBF", 0) == 0 ? s.substr(3) : s; }

}  // namespace

const std::vector<AgentClient>& AgentClients() {
    static const std::vector<AgentClient> all = {
        {L"claude", L"Claude", L"The Claude desktop app", false, {L"%APPDATA%\\Claude\\claude_desktop_config.json"},
         {L"%APPDATA%\\Claude\\claude_desktop_config.json", L"%LOCALAPPDATA%\\AnthropicClaude"}, L"Quit and reopen Claude"},
        {L"claude-code", L"Claude Code", L"In the terminal and in editors", false, {L"%USERPROFILE%\\.claude.json"},
         {L"%USERPROFILE%\\.claude.json", L"%USERPROFILE%\\.claude"}, L"Start a new Claude Code session"},
        {L"codex", L"Codex and ChatGPT", L"Codex, and the ChatGPT desktop app's MCP servers", true, {L"%USERPROFILE%\\.codex\\config.toml"},
         {L"%USERPROFILE%\\.codex"}, L"Restart Codex or the ChatGPT app"},
        {L"antigravity", L"Antigravity", L"Google's agent IDE (Gemini)", false,
         {L"%USERPROFILE%\\.gemini\\antigravity\\mcp_config.json", L"%USERPROFILE%\\.gemini\\config\\mcp_config.json"},
         {L"%USERPROFILE%\\.gemini\\antigravity\\mcp_config.json", L"%USERPROFILE%\\.gemini\\config\\mcp_config.json", L"%USERPROFILE%\\.gemini\\antigravity"},
         L"Refresh MCP servers in Antigravity, or restart it"},
        {L"cursor", L"Cursor", L"The Cursor editor", false, {L"%USERPROFILE%\\.cursor\\mcp.json"}, {L"%USERPROFILE%\\.cursor"}, L"Restart Cursor"},
    };
    return all;
}

std::wstring AgentClientConfig(const AgentClient& c) {
    for (const auto& p : c.candidates)
        if (Exists(Expand(p))) return Expand(p);
    return c.candidates.empty() ? std::wstring() : Expand(c.candidates[0]);
}

AgentClientState AgentClientStateOf(const AgentClient& c, const std::wstring& exe) {
    const std::wstring path = AgentClientConfig(c);
    bool installed = Exists(path);
    for (const auto& a : c.apps) installed = installed || Exists(Expand(a));
    if (!installed) return AgentClientState::NotInstalled;
    const std::string text = WithoutBom(Read(path));
    switch (c.toml ? agent_config::TomlState(text, ToUtf8(exe)) : agent_config::JsonState(text, ToUtf8(exe))) {
        case agent_config::State::Off: return AgentClientState::Off;
        case agent_config::State::On: return AgentClientState::On;
        case agent_config::State::OtherCopy: return AgentClientState::OtherCopy;
        case agent_config::State::Unreadable: return AgentClientState::Unreadable;
    }
    return AgentClientState::Off;
}

bool SetAgentClientConnected(const AgentClient& c, bool connect, const std::wstring& exe, std::wstring* error) {
    const std::wstring path = AgentClientConfig(c), target = WritePath(path);
    const std::string text = Read(target);
    std::string out, err;
    if (c.toml) {
        out = connect ? agent_config::TomlConnect(text, ToUtf8(exe)) : agent_config::TomlDisconnect(text);
    } else {
        const bool ok = connect ? agent_config::JsonConnect(WithoutBom(text), ToUtf8(exe), c.id == L"claude-code", &out, &err)
                                : agent_config::JsonDisconnect(WithoutBom(text), &out, &err);
        if (!ok) {  // left untouched
            if (error) *error = FromUtf8(err);
            return false;
        }
    }
    if (out == text) return true;
    if (Exists(target) && !CopyFileW(target.c_str(), (path + L".ather-backup").c_str(), FALSE)) {
        if (error) *error = L"Couldn't keep a backup of " + path + L", so it wasn't changed.";
        return false;
    }
    const size_t slash = target.find_last_of(L"\\/");
    if (slash != std::wstring::npos) SHCreateDirectoryExW(nullptr, target.substr(0, slash).c_str(), nullptr);
    if (!WriteFileAtomically(target, out)) {
        if (error) *error = L"Couldn't write " + target + L".";
        return false;
    }
    return true;
}

std::wstring ThisExecutable() {
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return n > 0 && n < std::size(buf) ? std::wstring(buf, n) : L"AtherScreenshot.exe";
}

// ---- tests ----

// BoyaNeoTests testJSONConnectKeepsOtherServersAndSettings / testJSONConnectHandlesEmptyAndBrokenFiles, with files.
ATHER_TEST(agent_clients_connect_backs_up_and_leaves_broken_files_alone) {
    const std::wstring dir = test::TempDir();
    const std::wstring exe = L"C:\\Program Files\\Ather Screenshot\\AtherScreenshot.exe";
    const AgentClient c{L"test", L"Test", L"", false, {dir + L"\\cfg\\mcp.json"}, {dir}, L""};
    CHECK(AgentClientStateOf(c, exe) == AgentClientState::Off);  // the app is there, its config not yet
    std::wstring err;
    CHECK(SetAgentClientConnected(c, true, exe, &err));
    CHECK(AgentClientStateOf(c, exe) == AgentClientState::On);
    CHECK(!Exists(dir + L"\\cfg\\mcp.json.ather-backup"));  // nothing to back up yet
    const std::string before = R"({"globalShortcut":"Ctrl+K","mcpServers":{"filesystem":{"command":"npx"}}})";
    CHECK(WriteFileAtomically(dir + L"\\cfg\\mcp.json", before));
    CHECK(SetAgentClientConnected(c, true, exe, &err));
    CHECK(Read(dir + L"\\cfg\\mcp.json.ather-backup") == before);  // backup kept
    const Json root = Json::Parse(Read(dir + L"\\cfg\\mcp.json"));
    CHECK(root["globalShortcut"].Str() == "Ctrl+K" && root["mcpServers"]["filesystem"].IsObject());
    CHECK(root["mcpServers"]["ather-screenshot"]["command"].WStr() == exe);
    CHECK(AgentClientStateOf(c, L"D:\\copy\\AtherScreenshot.exe") == AgentClientState::OtherCopy);
    CHECK(SetAgentClientConnected(c, false, exe, &err));
    CHECK(AgentClientStateOf(c, exe) == AgentClientState::Off);
    CHECK(Json::Parse(Read(dir + L"\\cfg\\mcp.json"))["mcpServers"]["filesystem"].IsObject());

    CHECK(WriteFileAtomically(dir + L"\\cfg\\mcp.json", "{ not json"));
    CHECK(AgentClientStateOf(c, exe) == AgentClientState::Unreadable);
    CHECK(!SetAgentClientConnected(c, true, exe, &err) && !err.empty());
    CHECK(Read(dir + L"\\cfg\\mcp.json") == "{ not json");  // left alone

    const AgentClient toml{L"t", L"T", L"", true, {dir + L"\\config.toml"}, {dir}, L""};
    const std::string t0 = "model = \"x\"\n";
    CHECK(WriteFileAtomically(dir + L"\\config.toml", t0));
    CHECK(SetAgentClientConnected(toml, true, exe, &err) && AgentClientStateOf(toml, exe) == AgentClientState::On);
    CHECK(SetAgentClientConnected(toml, false, exe, &err) && Read(dir + L"\\config.toml") == t0);

    const AgentClient missing{L"m", L"M", L"", false, {dir + L"\\nope\\mcp.json"}, {dir + L"\\nope"}, L""};
    CHECK(AgentClientStateOf(missing, exe) == AgentClientState::NotInstalled);
    CHECK_EQ(AgentClients().size(), 5u);
    CHECK(!ThisExecutable().empty());
}

}  // namespace ather
