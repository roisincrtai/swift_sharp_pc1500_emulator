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
                LCDView()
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
                PaperView()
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
            Button("Load program…") { model.browseForProgram() }
                .help("Type a BASIC program from share/examples into the PC-1500")

            Spacer(minLength: 16)

            Button("Reset") { model.reset() }
                .help("Reset the CPU (⌘R)")
            Button(model.paused ? "Resume" : "Pause") { model.togglePause() }
                .help("Pause/resume emulation (⌘P)")
        }
    }

    private var statusPanel: some View {
        GroupBox("Execution Status") {
            Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 2) {
                GridRow {
                    Text("Speed:").font(statusFont)
                    Text(model.speedText).font(statusFont).foregroundColor(.blue)
                }
                GridRow {
                    Text("Regs:").font(statusFont)
                    Text(model.registerText).font(statusFont).foregroundColor(.blue)
                }
                GridRow {
                    Text("Mem:").font(statusFont)
                    Text(model.memoryText).font(statusFont).foregroundColor(.blue)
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
