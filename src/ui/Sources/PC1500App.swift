// PC1500App.swift - Application entry point
// SwiftUI shell over the pure C++ emulator core (PC1500Core module,
// imported via Swift/C++ interoperability).
import SwiftUI
import AppKit

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        true
    }
}

@main
struct PC1500App: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var appDelegate
    @StateObject private var model = EmulatorModel()

    var body: some Scene {
        Window("PC-1500 Emulator", id: "emulator") {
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
                Button("Set ROM Library…") { model.chooseROMLibrary() }
                    .keyboardShortcut("l", modifiers: .command)
                Menu("Select ROM") {
                    ForEach(model.romEntries) { entry in
                        Button(entry.label) { model.loadROM(entry) }
                    }
                }
                Divider()
                Menu("Load Example") {
                    ExampleMenuItems().environmentObject(model)
                }
                Button("Load Program (BAS)…") { model.openBAS() }
                Button("Load Program (WAV)…") { model.openWAV() }
                Button("Save as BAS…") { model.saveBAS() }
                Button("Save as WAV…") { model.saveWAV() }
                Button("Run Program") { model.runProgram() }
                    .keyboardShortcut("r", modifiers: [.command, .shift])
                Button("Rescan Examples") { model.scanExamples() }
                Divider()
                Button("Rescan ROM Directory") { model.scanROMDirectory() }
                Divider()
                Button("Disconnect CE-150 Plotter") { model.detachCE150() }
                    .disabled(!model.ce150Attached)
            }
        }
    }
}
