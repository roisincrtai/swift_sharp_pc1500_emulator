// PaperView.swift - CE-150 plotter output.
// Shows the printed paper strip (one pixel per plotter step, scaled up),
// scrolls to the newest output, and offers the plotter's paper feed key.
import SwiftUI

struct PaperView: View {
    @EnvironmentObject var model: EmulatorModel
    @ObservedObject var paper: PaperState

    static let scale: CGFloat = 1.5
    private static let paperColor = Color(
        red: Double(EmulatorModel.paperPalette[0]) / 255,
        green: Double(EmulatorModel.paperPalette[1]) / 255,
        blue: Double(EmulatorModel.paperPalette[2]) / 255
    )
    private static let pens: [(name: String, color: Color)] = [
        ("Black", .black), ("Blue", .blue), ("Green", .green), ("Red", .red)
    ]

    private var paperWidthPoints: CGFloat { CGFloat(model.emu.paperWidth()) * Self.scale }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                Text("CE-150 Plotter")
                    .font(.system(size: 12, weight: .bold))
                Spacer()
                FeedButton()
                Button("Clear paper") { model.clearPaper() }
                Button("Save as PDF") { model.savePlotterPDF() }
                    .disabled(paper.paperRows == 0)
            }

            plotterStatus

            GeometryReader { viewport in
                ZStack {
                    Self.paperColor.frame(width: paperWidthPoints)
                    if let image = paper.paperImage {
                        ScrollViewReader { proxy in
                            ScrollView(.vertical) {
                                VStack(spacing: 0) {
                                    Image(decorative: image, scale: 1)
                                        .resizable()
                                        .interpolation(.none)
                                        .frame(width: paperWidthPoints, height: CGFloat(image.height) * Self.scale)
                                    Color.clear.frame(height: 24).id("paperEnd")
                                }
                                .frame(width: viewport.size.width, alignment: .center)
                            }
                            .onChange(of: paper.paperRows) {
                                proxy.scrollTo("paperEnd", anchor: .bottom)
                            }
                        }
                    } else {
                        Text("No plotter output yet")
                            .font(.system(size: 11))
                            .foregroundStyle(.black.opacity(0.65))
                    }
                }
                .frame(width: viewport.size.width, height: viewport.size.height)
            }
            .frame(minHeight: 112, idealHeight: 112)
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
    }

    private var plotterStatus: some View {
        let status = paper.plotterStatus
        let pen = Self.pens[status.color]
        return HStack(spacing: 12) {
            HStack(spacing: 5) {
                Circle()
                    .fill(pen.color)
                    .strokeBorder(.secondary, lineWidth: 1)
                    .frame(width: 9, height: 9)
                    .accessibilityHidden(true)
                Text("Color \(pen.name)")
            }
            Spacer()
            Text("X \(status.x)")
                .help("Carriage position in steps from the print origin")
            Text("Y \(status.y)")
                .help("Paper position in motor steps")
        }
        .font(.system(size: 11, design: .monospaced))
        .padding(.horizontal, 8)
        .padding(.vertical, 5)
        .background(.quaternary, in: RoundedRectangle(cornerRadius: 4))
    }

}

/// Momentary button for the CE-150 paper feed key (held = feeding).
private struct FeedButton: View {
    @EnvironmentObject var model: EmulatorModel
    @State private var pressed = false

    var body: some View {
        Text("Feed")
            .font(.system(size: 12))
            .padding(.horizontal, 10)
            .padding(.vertical, 3)
            .background(RoundedRectangle(cornerRadius: 5)
                .fill(pressed ? Color.accentColor : Color(white: 0.5, opacity: 0.25)))
            .foregroundColor(pressed ? .white : .primary)
            .help("Hold to feed paper")
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in
                        if !pressed { pressed = true; model.setPaperFeedKey(pressed: true) }
                    }
                    .onEnded { _ in
                        pressed = false
                        model.setPaperFeedKey(pressed: false)
                    }
            )
    }
}
