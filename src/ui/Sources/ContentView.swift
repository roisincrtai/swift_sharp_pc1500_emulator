import SwiftUI
import AppKit

struct ContentView: View {
    @EnvironmentObject var model: EmulatorModel
    @State private var programExpanded = false
    @State private var statusExpanded = false

    var body: some View {
        let heightLimit = NSScreen.main.map { $0.visibleFrame.height - 32 } ?? .infinity
        EmulatorWindowLayout(heightLimit: heightLimit) {
            HStack(alignment: .top, spacing: 12) {
                VStack(spacing: 10) {
                    controls
                    Divider()
                    DisclosureGroup("Execution Status", isExpanded: $statusExpanded) {
                        StatusPanel(status: model.status)
                    }
                    Divider()
                    VStack(spacing: 4) {
                        LCDView(display: model.display)
                        KeyboardView()
                    }
                    Divider()
                    ViewThatFits(in: .vertical) {
                        programPanel.fixedSize(horizontal: false, vertical: true)
                        ScrollView {
                            programPanel
                        }
                    }
                    if !model.statusMessage.isEmpty {
                        Text(model.statusMessage)
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                            .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
                .frame(width: KeyboardView.width)

                if model.cassetteEnabled || showPlotter {
                    Divider()
                    devices
                }
            }
            .padding(12)
        }
        .onChange(of: programExpanded) { _, expanded in
            model.setProgramVisible(expanded)
        }
    }

    private var programPanel: some View {
        DisclosureGroup("Program", isExpanded: $programExpanded) {
            VStack(alignment: .leading, spacing: 8) {
                HStack(spacing: 8) {
                    Menu("Load Example") {
                        ExampleMenuItems()
                    }
                    Button("Load Program (BAS)") { model.openBAS() }
                    Button("Save as BAS") { model.saveBAS() }
                    Button("Save as WAV") { model.saveWAV() }
                        .disabled(model.tapeBusy)
                }
                ProgramView(program: model.program)
            }
            .padding(.top, 4)
        }
    }

    private var showPlotter: Bool { model.plotterEnabled && model.ce150Attached }

    private var devices: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Devices")
                .font(.headline)
            if model.cassetteEnabled {
                CassetteView(readState: model.cassetteRead)
                    .fixedSize(horizontal: false, vertical: true)
            }
            if showPlotter {
                if model.cassetteEnabled { Divider() }
                PaperView(paper: model.paper)
            }
        }
        .frame(width: 420, alignment: .leading)
        .padding(8)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 6))
    }

    private var controls: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                Button("Set ROM Library") { model.chooseROMLibrary() }
                Picker("ROM", selection: Binding(
                    get: { model.selectedROM },
                    set: { if let entry = $0 { model.loadROM(entry) } }
                )) {
                    Text("Select a ROM…").tag(ROMEntry?.none)
                    ForEach(model.romEntries) { entry in
                        Text(entry.label).tag(ROMEntry?.some(entry))
                    }
                }
                .labelsHidden()
                .frame(maxWidth: .infinity, alignment: .leading)
                Button("Reset") { model.reset() }
                Button(model.paused ? "Resume" : "Pause") { model.togglePause() }
                    .frame(width: 70)
            }
            HStack(spacing: 16) {
                Toggle("Plotter", isOn: Binding(
                    get: { model.plotterEnabled }, set: model.setPlotterEnabled
                ))
                Toggle("Cassette", isOn: Binding(
                    get: { model.cassetteEnabled }, set: model.setCassetteEnabled
                ))
            }
            .toggleStyle(.checkbox)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

// Use the content's natural height, with a screen limit for expanded panels.
private struct EmulatorWindowLayout: Layout {
    let heightLimit: CGFloat

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        guard let view = subviews.first else { return .zero }
        let ideal = view.sizeThatFits(.unspecified)
        return CGSize(width: ideal.width, height: min(ideal.height, heightLimit))
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        guard let view = subviews.first else { return }
        let ideal = view.sizeThatFits(.unspecified)
        let height = min(bounds.height, ideal.height, heightLimit)
        view.place(at: bounds.origin, anchor: .topLeading,
                   proposal: ProposedViewSize(width: bounds.width, height: height))
    }
}

private struct StatusPanel: View {
    @ObservedObject var status: StatusState

    var body: some View {
        Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 2) {
            GridRow {
                Text("Speed:")
                Text(status.speedText).foregroundStyle(.blue)
            }
            GridRow {
                Text("Regs:")
                Text(status.registerText).foregroundStyle(.blue)
            }
            GridRow {
                Text("Mem:")
                Text(status.memoryText).foregroundStyle(.blue)
            }
        }
        .font(.system(size: 11, design: .monospaced))
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(8)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 4))
    }
}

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
