import AppKit
import SwiftUI

// One-click connection of AI agent apps on this Mac to Ather Screenshot's MCP server: Claude (desktop), Claude Code,
// Codex and the ChatGPT desktop app (which share ~/.codex/config.toml), Antigravity and Cursor. Connecting adds one
// "ather-screenshot" entry to that app's own MCP config (a backup of the file is kept next to it), turns on
// "Allow AI agents", and the app picks it up when it restarts. Disconnecting removes only that entry.
struct AgentClient: Identifiable {
    enum Format { case json, toml }

    let id: String
    let name: String
    let detail: String
    let format: Format
    let candidates: [String]   // config files, first existing one wins (else the first)
    let apps: [String]         // installed if one of these exists
    let restart: String

    static let serverName = "ather-screenshot"

    static let all: [AgentClient] = [
        AgentClient(id: "claude", name: "Claude", detail: "The Claude desktop app", format: .json,
                    candidates: ["~/Library/Application Support/Claude/claude_desktop_config.json"],
                    apps: ["/Applications/Claude.app", "~/Applications/Claude.app"], restart: "Quit and reopen Claude"),
        AgentClient(id: "claude-code", name: "Claude Code", detail: "In the terminal and in editors", format: .json,
                    candidates: ["~/.claude.json"], apps: ["~/.claude.json", "~/.claude"], restart: "Start a new Claude Code session"),
        AgentClient(id: "codex", name: "Codex and ChatGPT", detail: "Codex, and the ChatGPT desktop app's MCP servers", format: .toml,
                    candidates: ["~/.codex/config.toml"], apps: ["~/.codex", "/Applications/ChatGPT.app", "/Applications/Codex.app"],
                    restart: "Restart Codex or the ChatGPT app"),
        AgentClient(id: "antigravity", name: "Antigravity", detail: "Google's agent IDE (Gemini)", format: .json,
                    candidates: ["~/.gemini/antigravity/mcp_config.json", "~/.gemini/config/mcp_config.json"],
                    apps: ["/Applications/Antigravity.app", "~/.gemini/antigravity"], restart: "Refresh MCP servers in Antigravity, or restart it"),
        AgentClient(id: "cursor", name: "Cursor", detail: "The Cursor editor", format: .json,
                    candidates: ["~/.cursor/mcp.json"], apps: ["/Applications/Cursor.app", "~/.cursor"], restart: "Restart Cursor"),
    ]

    static func expand(_ p: String) -> URL { URL(fileURLWithPath: (p as NSString).expandingTildeInPath) }

    var configURL: URL {
        let urls = candidates.map(Self.expand)
        return urls.first { FileManager.default.fileExists(atPath: $0.path) } ?? urls[0]
    }

    var installed: Bool { apps.contains { FileManager.default.fileExists(atPath: Self.expand($0).path) } }

    static var executable: String { Bundle.main.executableURL?.path ?? "/Applications/Ather Screenshot.app/Contents/MacOS/AtherScreenshot" }

    enum State: Equatable { case notInstalled, off, on, otherCopy(String), unreadable }

    var state: State {
        guard installed || FileManager.default.fileExists(atPath: configURL.path) else { return .notInstalled }
        switch format {
        case .json:
            guard let root = try? readJSON() else { return .unreadable }
            guard let entry = (root["mcpServers"] as? [String: Any])?[Self.serverName] as? [String: Any] else { return .off }
            let cmd = entry["command"] as? String ?? ""
            return cmd == Self.executable ? .on : .otherCopy(cmd)
        case .toml:
            let text = (try? String(contentsOf: configURL, encoding: .utf8)) ?? ""
            guard let r = Self.tomlBlock(in: text) else { return .off }
            let block = String(text[r])
            return block.contains(Self.tomlString(Self.executable)) ? .on : .otherCopy("another copy")
        }
    }

    // MARK: connecting

    func connect() throws {
        try backup()
        switch format {
        case .json:
            var root = try readJSON()
            var servers = root["mcpServers"] as? [String: Any] ?? [:]
            var entry: [String: Any] = ["command": Self.executable, "args": ["--mcp"]]
            if id == "claude-code" { entry["type"] = "stdio" }
            servers[Self.serverName] = entry
            root["mcpServers"] = servers
            try writeJSON(root)
        case .toml:
            var text = (try? String(contentsOf: configURL, encoding: .utf8)) ?? ""
            if let r = Self.tomlBlock(in: text) { text.removeSubrange(r) }
            if !text.isEmpty, !text.hasSuffix("\n") { text += "\n" }
            text += Self.tomlEntry
            try FileManager.default.createDirectory(at: writeURL.deletingLastPathComponent(), withIntermediateDirectories: true)
            try text.write(to: writeURL, atomically: true, encoding: .utf8)
        }
    }

    func disconnect() throws {
        try backup()
        switch format {
        case .json:
            var root = try readJSON()
            guard var servers = root["mcpServers"] as? [String: Any] else { return }
            servers.removeValue(forKey: Self.serverName)
            root["mcpServers"] = servers
            try writeJSON(root)
        case .toml:
            var text = (try? String(contentsOf: configURL, encoding: .utf8)) ?? ""
            guard let r = Self.tomlBlock(in: text) else { return }
            text.removeSubrange(r)
            try text.write(to: writeURL, atomically: true, encoding: .utf8)
        }
    }

    // MARK: files

    private func backup() throws {
        let u = configURL
        guard FileManager.default.fileExists(atPath: u.path) else { return }
        let b = u.appendingPathExtension("ather-backup")
        try? FileManager.default.removeItem(at: b)
        try FileManager.default.copyItem(at: u, to: b)
    }

    /// An empty or missing file is an empty config; one that isn't JSON is left alone (throws).
    func readJSON() throws -> [String: Any] {
        guard let d = try? Data(contentsOf: configURL), !d.allSatisfy({ $0 == 0x20 || $0 == 0x0A || $0 == 0x0D || $0 == 0x09 }) else { return [:] }
        guard let root = try JSONSerialization.jsonObject(with: d) as? [String: Any] else {
            throw CocoaError(.fileReadCorruptFile, userInfo: [NSLocalizedDescriptionKey: "\(configURL.lastPathComponent) isn't a JSON object."])
        }
        return root
    }

    private func writeJSON(_ root: [String: Any]) throws {
        let d = try JSONSerialization.data(withJSONObject: root, options: [.prettyPrinted, .withoutEscapingSlashes])
        try FileManager.default.createDirectory(at: writeURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        try d.write(to: writeURL, options: .atomic)
    }

    /// The file to write: the config itself, or the file it links to (kept in a dotfiles folder, say). An atomic
    /// write to the link would replace the link with a plain file and leave the real config unchanged.
    var writeURL: URL { configURL.resolvingSymlinksInPath() }

    // MARK: TOML (only the one table this app owns)

    static let tomlHeader = "[mcp_servers.\(serverName)]"
    static var tomlEntry: String {
        "\n# Added by Ather Screenshot (Settings › AI agents)\n\(tomlHeader)\ncommand = \(tomlString(executable))\nargs = [\"--mcp\"]\n"
    }

    static func tomlString(_ s: String) -> String { "\"" + s.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") + "\"" }

    /// The range of our table (with its comment line and sub-tables) up to the next unrelated table.
    static func tomlBlock(in text: String) -> Range<String.Index>? {
        // The header as this app writes it, or as a person may have written it by hand ("…" or '…' quoted keys).
        let spellings = [tomlHeader, "[mcp_servers.\"\(serverName)\"]", "[mcp_servers.'\(serverName)']"]
        guard let (h, spelling) = spellings.lazy.compactMap({ sp in text.range(of: sp).map { ($0, sp) } }).first else { return nil }
        let subPrefix = String(spelling.dropLast()) + "."   // its sub-tables, e.g. [mcp_servers.ather-screenshot.env]
        var start = text[..<h.lowerBound].lastIndex(of: "\n").map { text.index(after: $0) } ?? text.startIndex
        // Take our comment line (and the blank line before it) with it.
        let before = text[..<start]
        if let commentStart = before.dropLast().lastIndex(of: "\n").map({ text.index(after: $0) }) ?? (before.isEmpty ? nil : text.startIndex),
           text[commentStart..<start].hasPrefix("# Added by Ather Screenshot") {
            start = commentStart
            if start > text.startIndex, text[text.index(before: start)] == "\n",
               start > text.index(after: text.startIndex), text[text.index(start, offsetBy: -2)] == "\n" { start = text.index(before: start) }
        }
        var end = text.endIndex
        var i = h.upperBound
        while let nl = text[i...].firstIndex(of: "\n") {
            let lineStart = text.index(after: nl)
            if lineStart < text.endIndex, text[lineStart] == "[", !text[lineStart...].hasPrefix(subPrefix) { end = lineStart; break }
            i = lineStart
            if i >= text.endIndex { break }
        }
        return start..<end
    }
}

// MARK: - Settings › AI agents: the Connect buttons

struct AgentClientsRow: View {
    @State private var tick = 0
    @State private var message = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Connect your AI apps").font(.system(size: 13, weight: .semibold))
            Text("One click adds Ather Screenshot to the app's MCP servers (a backup of its config is kept). Your agent can then take screenshots, record, and read and collect meetings and voice recordings.")
                .font(.system(size: 11.5)).foregroundColor(Color(nsColor: Theme.muted)).fixedSize(horizontal: false, vertical: true)
            ForEach(AgentClient.all) { c in row(c) }
            if !message.isEmpty { Text(message).font(.system(size: 11.5)).foregroundColor(Color(nsColor: Theme.accent)) }
        }
        .id(tick)
        .padding(.vertical, 4)
    }

    @ViewBuilder private func row(_ c: AgentClient) -> some View {
        let st = c.state
        HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 1) {
                Text(c.name).font(.system(size: 12.5, weight: .medium))
                Text(caption(c, st)).font(.system(size: 11)).foregroundColor(Color(nsColor: Theme.muted)).lineLimit(1).truncationMode(.middle)
            }
            Spacer()
            switch st {
            case .notInstalled: Text("Not installed").font(.system(size: 11)).foregroundColor(Color(nsColor: Theme.muted))
            case .unreadable: Button("Show config") { NSWorkspace.shared.activateFileViewerSelecting([c.configURL]) }
            case .on:
                Label("Connected", systemImage: "checkmark.circle.fill").font(.system(size: 11.5, weight: .medium)).foregroundColor(Color(nsColor: Theme.accent))
                Button("Disconnect") { act(c, connect: false) }
            case .otherCopy:
                Button("Use this copy") { act(c, connect: true) }
            case .off:
                Button("Connect") { act(c, connect: true) }.keyboardShortcut(.none)
            }
        }
        .padding(.vertical, 3)
    }

    private func caption(_ c: AgentClient, _ st: AgentClient.State) -> String {
        switch st {
        case .unreadable: "Its config file isn't valid JSON; fix it first."
        case .otherCopy: "Connected to another copy of Ather Screenshot"
        default: c.detail
        }
    }

    private func act(_ c: AgentClient, connect: Bool) {
        do {
            if connect {
                try c.connect()
                if !Settings.shared.bool("AllowAgents") { Settings.shared.set("AllowAgents", true) }
                message = "\(c.name) connected. \(c.restart) to finish."
            } else {
                try c.disconnect()
                message = "\(c.name) disconnected. \(c.restart) to finish."
            }
        } catch {
            message = "Couldn't change \(c.configURL.lastPathComponent): \(error.localizedDescription)"
        }
        tick += 1
    }
}
