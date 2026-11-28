// ContentView.swift - Main window layout.
// ROM selection bar / LCD / execution status panel / on-screen keyboard,
// plus the CE-150 paper panel when the printer is connected.
import SwiftUI

struct ContentView: View {
    @EnvironmentObject var model: EmulatorModel

    var body: some View {
        HStack(alignment: .top, spacing: 12) {
            VStack(spacing: 10) {
                romBar
                Divider()
                LCDView(display: model.display)
                Divider()
                statusPanel
                Divider()
                KeyboardView()
                Text(model.statusMessage)
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            if model.ce150Attached {
                Divider()
                PaperView(paper: model.paper)
            }
        }
        .padding(12)
        .fixedSize()
    }

    private var romBar: some View {
        HStack(spacing: 8) {
            Text("ROM:")
                .font(.system(size: 12, weight: .bold))
            Picker("", selection: Binding(
                get: { model.selectedROM },
                set: { entry in
                    if let entry { model.loadROM(entry) }
                })) {
                Text("Select a ROM…").tag(ROMEntry?.none)
                ForEach(model.romEntries) { entry in
                    Text(entry.label).tag(ROMEntry?.some(entry))
                }
            }
            .labelsHidden()
            .frame(minWidth: 300)

            Button("Browse…") { model.browseForROM() }
            Menu("Load program") {
                ExampleMenuItems()
            }
            .fixedSize()
            .help("Type one of the bundled BASIC example programs into the PC-1500")

            Spacer(minLength: 16)

            Button("Reset") { model.reset() }
                .help("Reset the CPU (⌘R)")
            Button(model.paused ? "Resume" : "Pause") { model.togglePause() }
                .help("Pause/resume emulation (⌘P)")
        }
    }

    private var statusPanel: some View {
        StatusPanel(status: model.status)
    }
}

/// Execution status (updated at 2 Hz); observes only StatusState.
private struct StatusPanel: View {
    @ObservedObject var status: StatusState

    var body: some View {
        GroupBox("Execution Status") {
            Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 2) {
                GridRow {
                    Text("Speed:").font(statusFont)
                    Text(status.speedText).font(statusFont).foregroundColor(.blue)
                }
                GridRow {
                    Text("Regs:").font(statusFont)
                    Text(status.registerText).font(statusFont).foregroundColor(.blue)
                }
                GridRow {
                    Text("Mem:").font(statusFont)
                    Text(status.memoryText).font(statusFont).foregroundColor(.blue)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(4)
        }
    }

    private var statusFont: Font {
        .system(size: 11, design: .monospaced)
    }
}

/// Bundled example programs grouped by machine and category.
struct ExampleMenuItems: View {
    @EnvironmentObject var model: EmulatorModel

    var body: some View {
        if model.exampleGroups.isEmpty {
            Text("No example programs found")
        }
        ForEach(model.exampleGroups) { group in
            Menu(group.title) {
                ForEach(group.categories) { category in
                    Menu(category.title) {
                        ForEach(category.programs) { program in
                            Button(program.label) { model.loadProgram(program) }
                        }
                    }
                }
            }
        }
    }
}
