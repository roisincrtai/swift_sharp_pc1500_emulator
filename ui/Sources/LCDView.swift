// LCDView.swift - 156x7 dot-matrix LCD rendering.
// Displays the CGImage decoded from the C++ core's display buffer,
// scaled with nearest-neighbor for crisp pixels, inside a dark bezel,
// with a subtle pixel grid overlay (like the reference Qt renderer)
// and the indicator symbols (DEF, SHIFT, BUSY, ...) above the panel.
import SwiftUI

struct LCDView: View {
    @EnvironmentObject var model: EmulatorModel

    static let scale: CGFloat = 6
    private var lcdW: CGFloat { CGFloat(EmulatorModel.lcdWidth) * Self.scale }
    private var lcdH: CGFloat { CGFloat(EmulatorModel.lcdHeight) * Self.scale }
    private var pad: CGFloat { Self.scale * 3 }

    // Indicator labels (bit mapping per PockEmul Lcdc_pc1500:
    // low byte = 764EH: 0 BUSY, 1 SHIFT, 2 KANA, 3 SMALL, 4 III, 5 II,
    // 6 I, 7 DEF; high byte = 764FH: 0 DE, 1 G, 2 RAD, 4 RESERVE,
    // 5 PRO, 6 RUN)
    private static let indicatorLabels: [(String, Int)] = [
        ("BUSY", 0), ("SHIFT", 1), ("KANA", 2), ("SMALL", 3),
        ("DE", 8), ("G", 9), ("RAD", 10),
        ("RUN", 14), ("PRO", 13), ("RESERVE", 12),
        ("DEF", 7), ("I", 6), ("II", 5), ("III", 4),
    ]

    var body: some View {
        VStack(spacing: 2) {
            // Indicator row
            HStack(spacing: 10) {
                ForEach(Self.indicatorLabels, id: \.1) { (label, bit) in
                    Text(label)
                        .font(.system(size: 9, weight: .bold))
                        .foregroundColor(model.indicators & (1 << bit) != 0
                                         ? Color(red: 0.13, green: 0.19, blue: 0.06)
                                         : Color(red: 0.63, green: 0.72, blue: 0.44).opacity(0.5))
                }
            }
            .frame(width: lcdW, alignment: .leading)
            .padding(.horizontal, pad)
            .padding(.top, 4)

            // LCD panel
            ZStack {
                if let image = model.frameImage {
                    Image(decorative: image, scale: 1)
                        .resizable()
                        .interpolation(.none)
                        .frame(width: lcdW, height: lcdH)
                } else {
                    Rectangle()
                        .fill(Color(red: 0xA0/255.0, green: 0xB8/255.0, blue: 0x70/255.0))
                        .frame(width: lcdW, height: lcdH)
                }
                // Subtle pixel grid (scale >= 4 in the reference renderer)
                PixelGrid(scale: Self.scale)
                    .stroke(Color(red: 0x90/255.0, green: 0xA8/255.0, blue: 0x60/255.0)
                            .opacity(0.31), lineWidth: 1)
                    .frame(width: lcdW, height: lcdH)
            }
            .padding(.bottom, pad)
            .padding(.horizontal, pad)
        }
        .background(Color(red: 0x50/255.0, green: 0x50/255.0, blue: 0x50/255.0))
        .cornerRadius(4)
    }
}

/// Grid lines between LCD pixels.
struct PixelGrid: Shape {
    let scale: CGFloat
    func path(in rect: CGRect) -> Path {
        var p = Path()
        var x: CGFloat = 0
        while x <= rect.width {
            p.move(to: CGPoint(x: x, y: 0))
            p.addLine(to: CGPoint(x: x, y: rect.height))
            x += scale
        }
        var y: CGFloat = 0
        while y <= rect.height {
            p.move(to: CGPoint(x: 0, y: y))
            p.addLine(to: CGPoint(x: rect.width, y: y))
            y += scale
        }
        return p
    }
}
