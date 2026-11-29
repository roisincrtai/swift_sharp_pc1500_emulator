import SwiftUI

struct CassetteView: View {
    @EnvironmentObject var model: EmulatorModel

    var body: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 8) {
                HStack(spacing: 8) {
                    Button("Set Cassette Library") { model.chooseCassetteLibrary() }
                    Text(model.cassetteFolder.path)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .help(model.cassetteFolder.path)
                        .foregroundStyle(.secondary)
                        .frame(maxWidth: .infinity, alignment: .leading)
                    Button("Show Cassette Library") { model.showCassetteLibrary() }
                }
                HStack(spacing: 8) {
                    Button("Load Cassette (WAV)") { model.mountCassette() }
                    Button("Save Cassette (WAV)") { model.saveWAV() }
                }
                if let tape = model.cassetteTape {
                    HStack {
                        Text(tape.url.lastPathComponent)
                            .lineLimit(1)
                        Spacer()
                        Text("\(tape.duration, format: .number.precision(.fractionLength(1))) s")
                            .monospacedDigit()
                        Button(model.cassettePlaying ? "Stop" : "Play") { model.toggleCassettePlayback() }
                        Button("Load Program") { model.loadMountedProgram() }
                    }
                    .font(.system(size: 11))
                }
                CassetteWaveformLCD(tape: model.cassetteTape)
                    .id(model.cassetteTape?.url)
            }
        } label: {
            Text("Cassette")
        }
    }
}

private struct CassetteWaveformLCD: View {
    let tape: CassetteTape?
    @State private var position: CGFloat?

    var body: some View {
        VStack(spacing: 4) {
            if let tape {
                let fraction = position ?? initialPosition(tape)
                overview(tape.peaks, position: fraction)
                    .frame(height: 22)
                    .accessibilityHidden(true)
                trace(tape, position: fraction)
                    .accessibilityLabel("Cassette audio waveform")
            } else {
                Text("No cassette loaded")
                    .font(.system(size: 11, design: .monospaced))
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .foregroundStyle(LCDView.ink)
        .frame(height: 88)
        .padding(8)
        .background {
            LCDView.glass.overlay(PixelGrid(scale: 4).stroke(LCDView.gridInk, lineWidth: 0.5))
        }
        .padding(4)
        .background(Color(white: 0.31))
        .clipShape(RoundedRectangle(cornerRadius: 4))
    }

    private func initialPosition(_ tape: CassetteTape) -> CGFloat {
        let firstSignal = tape.peaks.firstIndex { max(abs($0.lowerBound), abs($0.upperBound)) > 0.01 } ?? 0
        return CGFloat(firstSignal) / CGFloat(max(1, tape.peaks.count - 1))
    }

    private func overview(_ peaks: [ClosedRange<Float>], position: CGFloat) -> some View {
        GeometryReader { geometry in
            Canvas { context, size in
                let middle = size.height / 2
                var envelope = Path()
                envelope.move(to: CGPoint(x: 0, y: middle))
                envelope.addLine(to: CGPoint(x: size.width, y: middle))
                for (index, peak) in peaks.enumerated() {
                    let x = CGFloat(index) * size.width / CGFloat(max(1, peaks.count - 1))
                    envelope.move(to: CGPoint(x: x, y: middle - CGFloat(peak.upperBound) * middle))
                    envelope.addLine(to: CGPoint(x: x, y: middle - CGFloat(peak.lowerBound) * middle))
                }
                context.stroke(envelope, with: .color(LCDView.ink.opacity(0.55)), lineWidth: 1)

                let x = position * size.width
                var marker = Path()
                marker.move(to: CGPoint(x: x, y: 0))
                marker.addLine(to: CGPoint(x: x, y: size.height))
                context.stroke(marker, with: .color(LCDView.ink), lineWidth: 2)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { value in
                self.position = min(1, max(0, value.location.x / max(1, geometry.size.width)))
            })
        }
    }

    private func trace(_ tape: CassetteTape, position: CGFloat) -> some View {
        let count = min(tape.samples.count, max(2, Int(tape.sampleRate * 0.012)))
        let start = min(Int(position * CGFloat(tape.samples.count - 1)), tape.samples.count - count)
        return Canvas { context, size in
            let middle = size.height / 2
            var centerline = Path()
            centerline.move(to: CGPoint(x: 0, y: middle))
            centerline.addLine(to: CGPoint(x: size.width, y: middle))
            context.stroke(centerline, with: .color(LCDView.ink.opacity(0.25)), lineWidth: 0.5)

            var samples = Path()
            for offset in 0..<count {
                let x = CGFloat(offset) * size.width / CGFloat(max(1, count - 1))
                let y = middle - CGFloat(tape.samples[start + offset]) * (middle - 1)
                let point = CGPoint(x: x, y: y)
                if offset == 0 { samples.move(to: point) } else { samples.addLine(to: point) }
            }
            context.stroke(samples, with: .color(LCDView.ink), lineWidth: 1)
        }
    }
}
