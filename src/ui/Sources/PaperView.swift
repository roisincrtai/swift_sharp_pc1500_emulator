// PaperView.swift - CE-150 printer output.
// Shows the printed paper strip (one pixel per plotter step, scaled up),
// scrolls to the newest output, and offers the printer's paper feed key.
import SwiftUI

struct PaperView: View {
    @EnvironmentObject var model: EmulatorModel
    @ObservedObject var paper: PaperState

    static let scale: CGFloat = 1.5
    static let paperColor = Color(red: 0xFB / 255.0, green: 0xF8 / 255.0, blue: 0xEE / 255.0)
    private var paperWidthPoints: CGFloat { CGFloat(model.emu.paperWidth()) * Self.scale }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                Text("CE-150 printer")
                    .font(.system(size: 12, weight: .bold))
                Spacer()
                FeedButton()
                Button("Clear paper") { model.clearPaper() }
                Button("Disconnect") { model.detachCE150() }
            }

            ScrollViewReader { proxy in
                ScrollView(.vertical) {
                    VStack(spacing: 0) {
                        if let image = paper.paperImage {
                            Image(decorative: image, scale: 1)
                                .resizable()
                                .interpolation(.none)
                                .frame(width: CGFloat(image.width) * Self.scale,
                                       height: CGFloat(image.height) * Self.scale)
                        } else {
                            Text("Nothing printed yet")
                                .font(.system(size: 11))
                                .foregroundColor(.secondary)
                                .frame(width: paperWidthPoints, height: 120)
                        }
                        Color.clear.frame(width: paperWidthPoints, height: 24).id("paperEnd")
                    }
                    .background(Self.paperColor)
                }
                .frame(width: paperWidthPoints + 16)
                .onChange(of: paper.paperRows) { _ in
                    proxy.scrollTo("paperEnd", anchor: .bottom)
                }
            }
        }
        .frame(height: 560)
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
