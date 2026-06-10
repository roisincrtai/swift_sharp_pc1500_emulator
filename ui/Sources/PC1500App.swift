// PC1500App.swift - Application entry point
// SwiftUI shell over the pure C++ emulator core (PC1500Core module,
// imported via Swift/C++ interoperability).
import SwiftUI

@main
struct PC1500App: App {
    @StateObject private var model = EmulatorModel()

    var body: some Scene {
        WindowGroup("PC-1500 Emulator") {
            ContentView()
                .environmentObject(model)
        }
        .windowResizability(.contentSize)
        .commands {
            CommandMenu("Emulation") {
                Button("Reset") { model.reset() }
                    .keyboardShortcut("r", modifiers: .command)
                Button(model.paused ? "Resume" : "Pause") { model.togglePause() }
                    .keyboardShortcut("p", modifiers: .command)
                Divider()
                Button("Load ROM…") { model.browseForROM() }
                    .keyboardShortcut("l", modifiers: .command)
                Button("Rescan ROM Directory") { model.scanROMDirectory() }
            }
        }
    }
}
