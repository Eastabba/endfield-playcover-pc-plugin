// SwiftUI application entry point for the local PlayCover configuration launcher.
import AppKit
import SwiftUI

@main
struct UFRLauncherApp: App {
    var body: some Scene {
        Window("UFR 启动器", id: "launcher") {
            ContentView()
        }
        .defaultSize(width: 790, height: 650)
        .windowResizability(.contentMinSize)
    }
}
