#include "agent_config.h"

#include "json.h"
#include "selftest.h"

namespace ather::agent_config {

namespace {

bool Blank(const std::string& text) { return text.find_first_not_of(" \t\r\n") == std::string::npos; }

bool ReadRoot(const std::string& text, Json* root, std::string* error) {
    if (Blank(text)) return *root = Json::Object(), true;  // Antigravity ships an empty file
    bool ok = false;
    Json j = Json::Parse(text, &ok);
    if (!ok || !j.IsObject()) {
        if (error) *error = "Its config file isn't valid JSON; fix it first.";
        return false;
    }
    *root = std::move(j);
    return true;
}

bool StartsWith(const std::string& s, size_t at, const std::string& prefix) { return s.compare(at, prefix.size(), prefix) == 0; }

const char kComment[] = "# Added by Ather Screenshot";

std::string Header() { return std::string("[mcp_servers.") + kServerName + "]"; }

}  // namespace

State JsonState(const std::string& text, const std::string& exe) {
    Json root;
    if (!ReadRoot(text, &root, nullptr)) return State::Unreadable;
    const Json& entry = root["mcpServers"][kServerName];
    if (!entry.IsObject()) return State::Off;
    return entry["command"].Str() == exe ? State::On : State::OtherCopy;
}

bool JsonConnect(const std::string& text, const std::string& exe, bool typeStdio, std::string* out, std::string* error) {
    Json root;
    if (!ReadRoot(text, &root, error)) return false;
    Json servers = root["mcpServers"].IsObject() ? root["mcpServers"] : Json::Object();
    Json entry = Json::Object();
    if (typeStdio) entry.Set("type", "stdio");
    entry.Set("command", exe);
    Json args = Json::Array();
    args.Push("--mcp");
    entry.Set("args", std::move(args));
    servers.Put(kServerName, std::move(entry));
    root.Put("mcpServers", std::move(servers));
    *out = root.DumpPretty() + "\n";
    return true;
}

bool JsonDisconnect(const std::string& text, std::string* out, std::string* error) {
    Json root;
    if (!ReadRoot(text, &root, error)) return false;
    if (!root["mcpServers"].IsObject() || !root["mcpServers"].Has(kServerName)) {
        *out = text;  // nothing of ours: the file stays as it is
        return true;
    }
    Json servers = root["mcpServers"];
    servers.Remove(kServerName);
    root.Put("mcpServers", std::move(servers));
    *out = root.DumpPretty() + "\n";
    return true;
}

std::string TomlString(const std::string& s) {
    std::string q = "\"";
    for (char c : s) {
        if (c == '\\' || c == '"') q += '\\';
        q += c;
    }
    return q + "\"";
}

std::string TomlEntry(const std::string& exe) {
    return "\n" + std::string(kComment) + " (Settings \xE2\x80\xBA AI agents)\n" + Header() + "\ncommand = " + TomlString(exe) + "\nargs = [\"--mcp\"]\n";
}

bool TomlBlock(const std::string& text, size_t* begin, size_t* end) {
    // The header as this app writes it, or as a person may have written it by hand ("…" or '…' quoted keys).
    const std::string spellings[] = {Header(), std::string("[mcp_servers.\"") + kServerName + "\"]", std::string("[mcp_servers.'") + kServerName + "']"};
    size_t h = std::string::npos;
    std::string spelling;
    for (const auto& sp : spellings)
        if ((h = text.find(sp)) != std::string::npos) {
            spelling = sp;
            break;
        }
    if (h == std::string::npos) return false;
    const std::string subPrefix = spelling.substr(0, spelling.size() - 1) + ".";  // its sub-tables, e.g. [….env]
    const size_t lineStart = text.rfind('\n', h == 0 ? 0 : h - 1);
    size_t start = h == 0 || lineStart == std::string::npos ? 0 : lineStart + 1;
    // Take our comment line (and the blank line before it) with it.
    if (start > 0) {
        const size_t prev = start >= 2 ? text.rfind('\n', start - 2) : std::string::npos;
        const size_t commentStart = prev == std::string::npos ? 0 : prev + 1;
        if (StartsWith(text, commentStart, kComment)) {
            start = commentStart;
            if (start >= 2 && text[start - 1] == '\n' && text[start - 2] == '\n') --start;
        }
    }
    size_t stop = text.size();
    for (size_t nl = text.find('\n', h); nl != std::string::npos; nl = text.find('\n', nl + 1)) {
        const size_t next = nl + 1;
        if (next < text.size() && text[next] == '[' && !StartsWith(text, next, subPrefix)) {
            stop = next;
            break;
        }
    }
    *begin = start;
    *end = stop;
    return true;
}

State TomlState(const std::string& text, const std::string& exe) {
    size_t b = 0, e = 0;
    if (!TomlBlock(text, &b, &e)) return State::Off;
    return text.substr(b, e - b).find(TomlString(exe)) != std::string::npos ? State::On : State::OtherCopy;
}

std::string TomlConnect(const std::string& text, const std::string& exe) {
    std::string t = TomlDisconnect(text);
    if (!t.empty() && t.back() != '\n') t += '\n';
    return t + TomlEntry(exe);
}

std::string TomlDisconnect(const std::string& text) {
    size_t b = 0, e = 0;
    if (!TomlBlock(text, &b, &e)) return text;
    return text.substr(0, b) + text.substr(e);
}

// ---- tests (BoyaNeoTests: the agent config ones) ----

ATHER_TEST(agent_config_json_connect_keeps_other_servers_and_settings) {
    const std::string exe = "C:\\Program Files\\Ather\\AtherScreenshot.exe";
    const std::string before = R"({"globalShortcut":"Ctrl+K","mcpServers":{"filesystem":{"command":"npx","args":["fs"]}}})";
    CHECK(JsonState(before, exe) == State::Off);
    std::string on, err;
    CHECK(JsonConnect(before, exe, false, &on, &err));
    CHECK(JsonState(on, exe) == State::On);
    CHECK(JsonState(on, "D:\\other\\AtherScreenshot.exe") == State::OtherCopy);
    const Json root = Json::Parse(on);
    CHECK(root["globalShortcut"].Str() == "Ctrl+K");
    CHECK(root["mcpServers"]["filesystem"]["command"].Str() == "npx");
    CHECK(root["mcpServers"][kServerName]["command"].Str() == exe);
    CHECK(root["mcpServers"][kServerName]["args"].size() == 1u && root["mcpServers"][kServerName]["args"][0].Str() == "--mcp");
    CHECK(!root["mcpServers"][kServerName].Has("type"));
    CHECK(root.Members().front().first == "globalShortcut");  // the file's own order is kept
    std::string twice;
    CHECK(JsonConnect(on, exe, false, &twice, &err) && twice == on);  // connecting again changes nothing
    std::string off;
    CHECK(JsonDisconnect(on, &off, &err));
    CHECK(JsonState(off, exe) == State::Off);
    CHECK(Json::Parse(off)["mcpServers"]["filesystem"].IsObject());
    std::string code;
    CHECK(JsonConnect("{}", exe, true, &code, &err) && Json::Parse(code)["mcpServers"][kServerName]["type"].Str() == "stdio");
}

ATHER_TEST(agent_config_json_handles_empty_and_broken_files) {
    const std::string exe = "C:\\A\\AtherScreenshot.exe";
    std::string out, err;
    CHECK(JsonConnect("", exe, false, &out, &err) && JsonState(out, exe) == State::On);  // Antigravity ships an empty file
    CHECK(JsonConnect(" \r\n", exe, false, &out, &err));
    CHECK(JsonState("{ not json", exe) == State::Unreadable);
    out = "unchanged";
    CHECK(!JsonConnect("{ not json", exe, false, &out, &err) && out == "unchanged" && err == "Its config file isn't valid JSON; fix it first.");
    CHECK(!JsonDisconnect("[1, 2]", &out, &err));  // not an object either
    CHECK(JsonDisconnect("{\"a\": 1}", &out, &err) && out == "{\"a\": 1}");  // nothing of ours: byte for byte
}

ATHER_TEST(agent_config_toml_adds_and_removes_only_its_table) {
    const std::string exe = "C:\\Users\\me\\AppData\\Local\\Ather \"Screenshot\"\\AtherScreenshot.exe";
    const std::string before = "model = \"gpt-5\"\n\n[mcp_servers.rea]\ncommand = \"rea\"\n\n[desktop]\nfoo = 1\n";
    CHECK(TomlState(before, exe) == State::Off);
    const std::string mid = TomlConnect(before, exe);
    CHECK(TomlState(mid, exe) == State::On);
    CHECK(mid.rfind(before, 0) == 0);
    CHECK(mid.find("[mcp_servers.ather-screenshot]\ncommand = \"C:\\\\Users\\\\me\\\\AppData\\\\Local\\\\Ather \\\"Screenshot\\\"\\\\AtherScreenshot.exe\"\n") !=
          std::string::npos);
    const std::string again = TomlConnect(mid, exe);  // still one table
    CHECK(again == mid);
    CHECK(TomlDisconnect(again) == before);
    CHECK(TomlConnect("", exe) == TomlEntry(exe));
    CHECK(TomlDisconnect(TomlConnect("x = 1", exe)) == "x = 1\n");
    // A table written by hand with a quoted key is ours too: Connect replaces it rather than adding a second table.
    const std::string quoted = "[mcp_servers.\"ather-screenshot\"]\ncommand = \"/old\"\n\n[other]\nx = 1\n";
    CHECK(TomlState(quoted, exe) == State::OtherCopy);
    const std::string replaced = TomlConnect(quoted, exe);
    size_t count = 0;
    for (size_t at = replaced.find("ather-screenshot"); at != std::string::npos; at = replaced.find("ather-screenshot", at + 1)) ++count;
    CHECK_EQ(count, 1u);
    CHECK(replaced.find("[other]\nx = 1") != std::string::npos);
    CHECK(TomlState(replaced, exe) == State::On);
    // Its sub-tables go with it; the next table stays.
    const std::string sub = "[mcp_servers.ather-screenshot]\ncommand = \"x\"\n[mcp_servers.ather-screenshot.env]\nA = \"1\"\n[next]\ny = 2\n";
    CHECK(TomlDisconnect(sub) == "[next]\ny = 2\n");
}

}  // namespace ather::agent_config
