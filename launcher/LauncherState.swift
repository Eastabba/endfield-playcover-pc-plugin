// Main-actor state, persistence, and process discovery for the launcher UI.
import AppKit
import Darwin
import Foundation
import Observation

// Values read at launch and persisted for the next game process.
struct StartupOptions: Codable, Equatable {
    var foregroundFPS: Int
    var backgroundFPS: Int
    var producerFPS: Int
    var frameGeneration: Int

    func changes(from original: StartupOptions) -> [String: Int] {
        var result: [String: Int] = [:]
        if foregroundFPS != original.foregroundFPS { result["foregroundFPS"] = foregroundFPS }
        if backgroundFPS != original.backgroundFPS { result["backgroundFPS"] = backgroundFPS }
        if producerFPS != original.producerFPS { result["producerFPS"] = producerFPS }
        if frameGeneration != original.frameGeneration { result["frameGeneration"] = frameGeneration }
        return result
    }
}

// Backend status snapshot used to keep UI edits separate from runtime state.
struct LauncherSnapshot: Decodable {
    struct Client: Decodable {
        let state: String
        let version: String?
        let detail: String
    }

    struct Plugin: Decodable {
        let present: Bool
        let legacyInputInstalled: Bool
    }

    struct Game: Decodable {
        let pid: Int?
        let state: String
    }

    struct Configuration: Decodable {
        let state: String
        let revision: String
        let values: StartupOptions
    }

    struct Preference: Decodable {
        let state: String
        let enabled: Bool?
        let revision: String?
    }

    struct Runtime: Decodable {
        struct Frame: Decodable {
            let sourceSHA256: String
            let foregroundFPS: Int?
            let targetFPS: Int?
            let unityFocus: Int?
            let backgroundLimit: Int?
            let presentedHz: Double?
        }

        struct Settings: Decodable {
            let spatialRequested: Bool?
            let spatialActive: Bool?
            let frameGenerationRequested: Bool?
            let frameGenerationMode: Int?
            let page: String?
        }

        let frame: Frame?
        let settings: Settings?
    }

    let client: Client
    let plugin: Plugin
    let game: Game
    let configuration: Configuration
    let fxPreference: Preference
    let fgPreference: Preference
    let runtime: Runtime
}

private struct LauncherError: LocalizedError {
    let message: String
    var errorDescription: String? { message }
}

private enum LauncherBackend {
    static func run(_ command: String, payload: Data? = nil) async throws -> LauncherSnapshot {
        guard let script = Bundle.main.url(forResource: "launcher_backend", withExtension: "py") else {
            throw LauncherError(message: "启动器组件缺失。请重新构建启动器。")
        }
        return try await Task.detached(priority: .userInitiated) {
            let process = Process()
            process.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
            process.arguments = ["-E", "-s", "-B", script.path, command]
            let output = Pipe()
            process.standardOutput = output
            process.standardError = output
            let input = payload == nil ? nil : Pipe()
            if let input {
                process.standardInput = input
            } else {
                process.standardInput = FileHandle.nullDevice
            }
            try process.run()
            let deadline = DispatchWorkItem {
                if process.isRunning { kill(process.processIdentifier, SIGKILL) }
            }
            DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + .seconds(35), execute: deadline)
            defer { deadline.cancel() }
            if let input, let payload {
                try input.fileHandleForWriting.write(contentsOf: payload)
                try input.fileHandleForWriting.close()
            }
            let data = output.fileHandleForReading.readDataToEndOfFile()
            process.waitUntilExit()
            if process.terminationReason == .uncaughtSignal && process.terminationStatus == SIGKILL {
                throw LauncherError(message: "启动器未能及时完成操作，请刷新状态。")
            }
            guard process.terminationStatus == 0 else {
                let detail = String(decoding: data, as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
                throw LauncherError(message: detail.isEmpty ? "无法读取或保存启动器设置。" : detail)
            }
            do {
                return try JSONDecoder().decode(LauncherSnapshot.self, from: data)
            } catch {
                throw LauncherError(message: "启动器收到无法识别的状态。请核对应用组件版本。")
            }
        }.value
    }
}

@MainActor @Observable
// Serializes refresh and save operations so the UI never writes a stale revision.
final class LauncherState {
    private(set) var snapshot: LauncherSnapshot?
    var draft: StartupOptions?
    private(set) var isBusy = false
    private(set) var error: String?
    private(set) var notice: String?
    private var draftOrigin: StartupOptions?
    private var draftRevision: String?

    var hasChanges: Bool { draft != draftOrigin }

    var hasConflict: Bool {
        hasChanges && snapshot?.configuration.revision != draftRevision
    }

    var canEdit: Bool {
        guard let snapshot else { return false }
        return snapshot.client.state == "supported" && snapshot.game.state == "stopped" && !isBusy
    }

    var canEditStartup: Bool { canEdit && snapshot?.configuration.state != "invalid" }

    func refresh(quiet: Bool = false) async {
        guard !isBusy else { return }
        isBusy = true
        defer { isBusy = false }
        do {
            accept(try await LauncherBackend.run("status"), replaceDraft: false)
            if !quiet { error = nil }
        } catch {
            if !quiet || snapshot == nil { self.error = error.localizedDescription }
            let hadChanges = hasChanges
            snapshot = nil
            if !hadChanges { discardChanges() }
        }
    }

    func discardChanges() {
        draft = snapshot?.configuration.values
        draftOrigin = draft
        draftRevision = snapshot?.configuration.revision
    }

    func save() async {
        guard canEditStartup, !hasConflict, let draft, let draftOrigin, let draftRevision else { return }
        let changes = draft.changes(from: draftOrigin)
        guard !changes.isEmpty else { return }
        var payload: [String: Any] = ["revision": draftRevision]
        for (key, value) in changes { payload[key] = value }
        await mutate("save", payload: payload, notice: "启动选项已保存，下次启动时读取。", replaceDraft: true)
    }

    func savePreference(_ feature: String, enabled: Bool?) async {
        guard canEdit, let snapshot else { return }
        let current = feature == "fx" ? snapshot.fxPreference : snapshot.fgPreference
        guard let revision = current.revision else { return }
        let value: Any = enabled.map { $0 as Any } ?? NSNull()
        await mutate("preference", payload: ["feature": feature, "enabled": value, "revision": revision],
                     notice: "偏好已保存，下次启动时读取。", replaceDraft: false)
    }

    func openPlayCover() {
        guard let url = NSWorkspace.shared.urlForApplication(withBundleIdentifier: "io.playcover.PlayCover") else {
            error = "未找到 PlayCover。"
            return
        }
        NSWorkspace.shared.openApplication(at: url, configuration: .init()) { _, failure in
            if let failure {
                Task { @MainActor in self.error = failure.localizedDescription }
            }
        }
    }

    private func accept(_ updated: LauncherSnapshot, replaceDraft: Bool) {
        let preserveDraft = hasChanges && !replaceDraft
        snapshot = updated
        if !preserveDraft { discardChanges() }
    }

    private func mutate(_ command: String, payload: [String: Any], notice: String, replaceDraft: Bool) async {
        isBusy = true
        error = nil
        self.notice = nil
        defer { isBusy = false }
        do {
            let data = try JSONSerialization.data(withJSONObject: payload)
            accept(try await LauncherBackend.run(command, payload: data), replaceDraft: replaceDraft)
            self.notice = notice
        } catch {
            self.error = error.localizedDescription
        }
    }
}
