// The launcher’s single settings surface, composed from backend state and bindings.
import SwiftUI

// Keep user edits local until the backend accepts the matching configuration revision.
struct ContentView: View {
    @State private var state = LauncherState()

    var body: some View {
        VStack(spacing: 0) {
            header
            Divider()
            ScrollView {
                VStack(alignment: .leading, spacing: 22) {
                    HStack(alignment: .top, spacing: 18) {
                        startupSettings
                        runtimeStatus
                    }
                    gamePreferences
                }
                .padding(24)
            }
            if let message = message {
                Divider()
                Label(message, systemImage: state.error == nil ? "info.circle" : "exclamationmark.circle")
                    .foregroundStyle(state.error == nil ? Color.secondary : Color.red)
                    .font(.callout)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, 24)
                    .padding(.vertical, 10)
                    .textSelection(.enabled)
            }
        }
        .frame(minWidth: 690, minHeight: 540)
        .task {
            await state.refresh()
            while !Task.isCancelled {
                try? await Task.sleep(for: .seconds(5))
                if !Task.isCancelled { await state.refresh(quiet: true) }
            }
        }
    }

    private var message: String? {
        if let error = state.error { return error }
        if state.hasConflict { return "配置已由其他进程修改。放弃本次编辑可载入最新值。" }
        return state.notice
    }

    private var header: some View {
        HStack(alignment: .center, spacing: 14) {
            Image(systemName: "slider.horizontal.3")
                .font(.system(size: 22, weight: .medium))
                .foregroundStyle(Color.accentColor)
                .frame(width: 46, height: 46)
                .background(.quaternary, in: RoundedRectangle(cornerRadius: 12))
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 3) {
                Text("终末地国际服")
                    .font(.title2.weight(.semibold))
                Text(clientSummary)
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
            }
            Spacer()
            Button {
                Task { await state.refresh() }
            } label: {
                Label("刷新", systemImage: "arrow.clockwise")
            }
            .disabled(state.isBusy)
            Button("打开 PlayCover") { state.openPlayCover() }
                .buttonStyle(.borderedProminent)
        }
        .padding(.horizontal, 24)
        .padding(.vertical, 17)
    }

    private var clientSummary: String {
        guard let snapshot = state.snapshot else { return "正在读取 PlayCover 客户端" }
        switch snapshot.client.state {
        case "supported":
            let version = snapshot.client.version ?? "版本未知"
            let installation = snapshot.plugin.present ? "找到主插件文件" : "缺少主插件"
            return "\(version) · \(installation)"
        case "missing": return "未找到 PlayCover 国际服"
        default: return "客户端待核对 · \(snapshot.client.version ?? "版本未知")"
        }
    }

    private var startupSettings: some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("启动设置", systemImage: "gearshape")
                .font(.headline)
            if let snapshot = state.snapshot {
                if snapshot.client.state == "unsupported" {
                    Text(snapshot.client.detail)
                        .font(.callout)
                        .foregroundStyle(.secondary)
                        .textSelection(.enabled)
                }
                if snapshot.configuration.state == "invalid" {
                    Text("启动配置无法解析。请修复原配置后刷新。")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
            }
            VStack(alignment: .leading, spacing: 9) {
                rate("前台目标帧率", \.foregroundFPS, range: 1...240, defaultValue: 120)
                rate("后台限帧", \.backgroundFPS, range: 0...240, defaultValue: 0)
                rate("插帧源帧率", \.producerFPS, range: 30...90, defaultValue: 60)
                Picker("帧生成模式", selection: binding(\.frameGeneration, defaultValue: 0)) {
                    Text("关闭").tag(0)
                    Text("开启").tag(1)
                    Text("自动").tag(2)
                }
            }
            .disabled(!state.canEditStartup)
            Text(state.snapshot?.game.state == "stopped" ? "改动在下次启动时读取。后台限帧设为 0 即关闭。"
                : "确认游戏已退出后可以编辑启动设置。")
                .font(.caption)
                .foregroundStyle(.secondary)
            HStack {
                Button("放弃修改") { state.discardChanges() }
                    .disabled(!state.hasChanges || state.isBusy)
                Spacer()
                Button("保存启动设置") { Task { await state.save() } }
                    .disabled(!state.canEditStartup || !state.hasChanges || state.hasConflict)
                    .buttonStyle(.borderedProminent)
            }
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
        .padding(16)
        .background(.quaternary.opacity(0.6), in: RoundedRectangle(cornerRadius: 14))
    }

    private func rate(
        _ title: LocalizedStringKey, _ key: WritableKeyPath<StartupOptions, Int>,
        range: ClosedRange<Int>, defaultValue: Int
    ) -> some View {
        let value = binding(key, defaultValue: defaultValue)
        return HStack {
            Text(title)
            Spacer()
            TextField(title, value: value, format: .number.grouping(.never))
                .labelsHidden()
                .multilineTextAlignment(.trailing)
                .monospacedDigit()
                .frame(width: 56)
            Stepper(title, value: value, in: range)
                .labelsHidden()
            Text("FPS")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
    }

    private func binding<T>(_ key: WritableKeyPath<StartupOptions, T>, defaultValue: T) -> Binding<T> {
        Binding(get: { state.draft?[keyPath: key] ?? defaultValue },
                set: { state.draft?[keyPath: key] = $0 })
    }

    private var runtimeStatus: some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("运行状态", systemImage: "waveform.path")
                .font(.headline)
            if let snapshot = state.snapshot {
                if let pid = snapshot.game.pid {
                    summary("游戏进程", "PID \(pid)")
                    if let frame = snapshot.runtime.frame {
                        summary("Unity 帧率读回", fps(frame.targetFPS))
                        summary("当前后台限制", fps(frame.backgroundLimit))
                        if let hz = frame.presentedHz {
                            summary("近期有效呈现", String(format: "%.1f Hz", hz))
                        }
                        if let settings = snapshot.runtime.settings {
                            summary("空间超分控制器", flag(settings.spatialActive))
                            summary("帧生成请求", flag(settings.frameGenerationRequested))
                        }
                        Text("运行构建 \(frame.sourceSHA256.prefix(12))")
                            .font(.caption.monospaced())
                            .foregroundStyle(.secondary)
                            .textSelection(.enabled)
                    } else {
                        Text("等待此游戏进程上报有效的插件状态。")
                            .font(.callout)
                            .foregroundStyle(.secondary)
                    }
                } else if snapshot.game.state == "stopped" {
                    summary("游戏进程", "未运行")
                    Text("在 PlayCover 游戏库启动后，这里会显示本次运行的报告。")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                } else {
                    summary("游戏进程", snapshot.game.state == "ambiguous" ? "有多个实例" : "等待核对")
                }
                if snapshot.plugin.legacyInputInstalled {
                    summary("旧键鼠插件", "找到文件")
                }
            } else {
                ProgressView().controlSize(.small)
            }
            Spacer(minLength: 0)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .padding(16)
        .background(.quaternary.opacity(0.6), in: RoundedRectangle(cornerRadius: 14))
    }

    private var gamePreferences: some View {
        VStack(alignment: .leading, spacing: 11) {
            Label("游戏内偏好", systemImage: "checkmark.circle")
                .font(.headline)
            if let snapshot = state.snapshot {
                preference("MetalFX 空间超分", feature: "fx", current: snapshot.fxPreference)
                Divider()
                preference("帧生成", feature: "fg", current: snapshot.fgPreference)
                if snapshot.fgPreference.state == "saved" {
                    Text("已保存的帧生成偏好优先于上方的启动模式。")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
            }
        }
        .padding(.horizontal, 16)
    }

    private func preference(
        _ title: LocalizedStringKey, feature: String, current: LauncherSnapshot.Preference
    ) -> some View {
        let inherited = feature == "fg" ? "沿用启动设置" : "采用插件默认值"
        return HStack {
            Text(title)
            Spacer()
            Text(current.state == "invalid" ? "文件无法解析" : flag(current.enabled, unknown: inherited))
                .foregroundStyle(.secondary)
            Menu("更改") {
                Button("启用") { Task { await state.savePreference(feature, enabled: true) } }
                Button("关闭") { Task { await state.savePreference(feature, enabled: false) } }
                Button(inherited) { Task { await state.savePreference(feature, enabled: nil) } }
                    .disabled(current.state == "missing")
            }
            .fixedSize()
            .disabled(!state.canEdit || current.revision == nil || current.state == "invalid")
        }
        .font(.callout)
    }

    private func summary(_ title: LocalizedStringKey, _ value: String) -> some View {
        HStack {
            Text(title)
            Spacer()
            Text(value)
                .monospacedDigit()
                .foregroundStyle(.secondary)
                .textSelection(.enabled)
        }
        .font(.callout)
    }

    private func fps(_ value: Int?) -> String {
        guard let value, value >= 0 else { return "未知" }
        return value == 0 ? "关闭" : "\(value) FPS"
    }

    private func flag(_ enabled: Bool?, unknown: String = "未知") -> String {
        guard let enabled else { return unknown }
        return enabled ? "开启" : "关闭"
    }
}
