import SwiftUI

struct CassetteView: View {
    @EnvironmentObject var model: EmulatorModel
    @ObservedObject var readState: CassetteReadState

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Cassette")
                .font(.system(size: 12, weight: .bold))
            HStack(spacing: 8) {
                Button("Set Cassette Library") { model.chooseCassetteLibrary() }
                Text(model.cassetteFolder.path)
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .help(model.cassetteFolder.path)
                    .foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            Button("Show Cassette Library") { model.showCassetteLibrary() }
            Button("Load Cassette (WAV)") { model.mountCassette() }
                .disabled(model.tapeBusy)
            if let tape = model.cassetteTape {
                HStack {
                    Text(tape.url.lastPathComponent)
                        .lineLimit(1)
                    Spacer()
                    Button(model.cassettePlaying ? "Stop Audio" : "Preview Audio") {
                        model.toggleCassettePlayback()
                    }
                    .help("Listen to the mounted WAV through your Mac’s speakers.")
                    Button("Load Program") { model.loadMountedProgram() }
                        .disabled(model.tapeBusy)
                        .help("Decode the mounted WAV and load its BASIC program directly into memory.")
                }
                .font(.system(size: 11))
                if let setupHint {
                    Text(setupHint)
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                }
            }
            if case let .failed(message) = model.cassetteLoadState {
                Text(message)
                    .font(.system(size: 11))
                    .foregroundStyle(.red)
                    .fixedSize(horizontal: false, vertical: true)
            }
            cassetteStatus
            CassetteWaveformLCD(tape: model.cassetteTape, readPosition: readState.position, code: readState.code)
                .id(model.cassetteTape?.id)
        }
        .padding(8)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 6))
    }

    private var setupHint: String? {
        if !model.ce150Attached { return "Select the CE-150 ROM to use CLOAD." }
        if readState.needsInitialization && !readState.position.isReading {
            return "In PRO mode, press ON and enter NEW0 before CLOAD."
        }
        return nil
    }

    private var cassetteStatus: some View {
        let duration = model.cassetteTape?.duration ?? 0
        let position = readState.position
        let reading = position.isReading && !model.paused
        return HStack(spacing: 12) {
            HStack(spacing: 5) {
                Circle()
                    .fill(reading ? Color.green : Color.secondary)
                    .strokeBorder(.secondary, lineWidth: 1)
                    .frame(width: 9, height: 9)
                    .accessibilityHidden(true)
                Text(transportLabel)
            }
            Spacer()
            Text("Position \(Self.tapeTime(position.fraction * duration))")
            Text("Total \(Self.tapeTime(duration))")
        }
        .font(.system(size: 11, design: .monospaced))
        .monospacedDigit()
        .padding(.horizontal, 8)
        .padding(.vertical, 5)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 4))
    }

    private var transportLabel: String {
        switch model.cassetteLoadState {
        case .loading: return "Loading WAV…"
        case .failed: return "Load failed"
        case .idle: break
        }
        guard model.cassetteTape != nil else { return "Empty" }
        let position = readState.position
        if position.isReading { return model.paused ? "Paused" : "Reading" }
        if position.fraction == 1 { return "End of tape" }
        return position.fraction > 0 ? "Stopped" : "Ready"
    }

    private static func tapeTime(_ seconds: Double) -> String {
        let elapsed = Int(seconds)
        return String(format: "%02d:%02d", elapsed / 60, elapsed % 60)
    }
}

private struct CassetteWaveformLCD: View {
    let tape: CassetteTape?
    let readPosition: CassetteReadPosition
    let code: CassetteCodePreview?
    @State private var inspectionPosition: CGFloat?

    private static let readMarker = Color(red: 0.48, green: 0.16, blue: 0.10)

    var body: some View {
        VStack(spacing: 4) {
            if let tape {
                let head = CGFloat(readPosition.fraction)
                let signalStart = CGFloat(tape.firstSignalSample) / CGFloat(tape.samples.count)
                let focus = readPosition.isReading
                    ? head : inspectionPosition ?? (head > 0 ? head : signalStart)
                overview(tape, head: head)
                    .frame(height: 22)
                    .accessibilityHidden(true)
                trace(tape, focus: focus, head: head)
                    .accessibilityLabel("Cassette audio waveform")
                let line = code?.line(at: readPosition.fraction * Double(tape.samples.count)) ?? ""
                Text(verbatim: line)
                    .font(.system(size: 11, design: .monospaced))
                    .lineLimit(1)
                    .truncationMode(.head)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .frame(height: 16)
            } else {
                Text("No cassette loaded")
                    .font(.system(size: 11, design: .monospaced))
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .foregroundStyle(LCDView.ink)
        .frame(maxWidth: .infinity)
        .frame(height: 108)
        .padding(8)
        .background {
            LCDView.glass.overlay(PixelGrid(scale: 4).stroke(LCDView.gridInk, lineWidth: 0.5))
        }
        .padding(4)
        .background(Color(white: 0.31))
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .onChange(of: readPosition.isReading) { _, reading in
            if reading { inspectionPosition = nil }
        }
    }

    private func overview(_ tape: CassetteTape, head: CGFloat) -> some View {
        GeometryReader { geometry in
            Canvas { context, size in
                let middle = size.height / 2
                let scale = middle / CGFloat(tape.waveformPeak)
                var envelope = Path()
                envelope.move(to: CGPoint(x: 0, y: middle))
                envelope.addLine(to: CGPoint(x: size.width, y: middle))
                for (index, peak) in tape.peaks.enumerated() {
                    let x = CGFloat(index) * size.width / CGFloat(max(1, tape.peaks.count - 1))
                    envelope.move(to: CGPoint(x: x, y: middle - CGFloat(peak.upperBound) * scale))
                    envelope.addLine(to: CGPoint(x: x, y: middle - CGFloat(peak.lowerBound) * scale))
                }
                context.stroke(envelope, with: .color(LCDView.ink.opacity(0.55)), lineWidth: 1)

                if let inspectionPosition, !readPosition.isReading {
                    context.stroke(marker(at: inspectionPosition, in: size),
                                   with: .color(LCDView.ink), style: StrokeStyle(lineWidth: 1, dash: [2, 2]))
                }
                context.stroke(marker(at: head, in: size), with: .color(Self.readMarker), lineWidth: 2)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { value in
                guard !readPosition.isReading else { return }
                inspectionPosition = min(1, max(0, value.location.x / max(1, geometry.size.width)))
            })
        }
    }

    private func trace(_ tape: CassetteTape, focus: CGFloat, head: CGFloat) -> some View {
        let count = min(tape.samples.count, max(2, Int(tape.sampleRate * 0.012)))
        let sampleCount = CGFloat(tape.samples.count)
        let lastSample = sampleCount - 1
        let focusSample = Int(min(lastSample, focus * sampleCount))
        let start = min(max(0, focusSample - count / 2), tape.samples.count - count)
        let headOffset = min(lastSample, head * sampleCount) - CGFloat(start)
        return Canvas { context, size in
            let middle = size.height / 2
            let scale = (middle - 1) / CGFloat(tape.waveformPeak)
            var centerline = Path()
            centerline.move(to: CGPoint(x: 0, y: middle))
            centerline.addLine(to: CGPoint(x: size.width, y: middle))
            context.stroke(centerline, with: .color(LCDView.ink.opacity(0.25)), lineWidth: 0.5)

            var samples = Path()
            for offset in 0..<count {
                let x = CGFloat(offset) * size.width / CGFloat(max(1, count - 1))
                let y = middle - CGFloat(tape.samples[start + offset]) * scale
                let point = CGPoint(x: x, y: y)
                if offset == 0 { samples.move(to: point) } else { samples.addLine(to: point) }
            }
            context.stroke(samples, with: .color(LCDView.ink), lineWidth: 1)
            if (0...CGFloat(count - 1)).contains(headOffset) {
                let fraction = headOffset / CGFloat(max(1, count - 1))
                context.stroke(marker(at: fraction, in: size), with: .color(Self.readMarker), lineWidth: 2)
            }
        }
    }

    private func marker(at fraction: CGFloat, in size: CGSize) -> Path {
        let x = 1 + fraction * max(0, size.width - 2)
        return Path { path in
            path.move(to: CGPoint(x: x, y: 0))
            path.addLine(to: CGPoint(x: x, y: size.height))
        }
    }
}
