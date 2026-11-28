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
                Menu("Select ROM") {
                    ForEach(model.romEntries) { entry in
                        Button(entry.label) { model.loadROM(entry) }
                    }
                }
                Divider()
                Button("Load Program…") { model.browseForProgram() }
                    .keyboardShortcut("o", modifiers: .command)
                Menu("Load Example Program") {
                    ForEach(model.exampleEntries) { entry in
                        Button(entry.label) { model.loadProgram(entry) }
                    }
                }
                Button("Run Program") { model.runProgram() }
                    .keyboardShortcut("r", modifiers: [.command, .shift])
                Button("Rescan Examples") { model.scanExamples() }
                Divider()
                Button("Rescan ROM Directory") { model.scanROMDirectory() }
                Divider()
                Button("Disconnect CE-150 Printer") { model.detachCE150() }
                    .disabled(!model.ce150Attached)
            }
        }
    }
}
