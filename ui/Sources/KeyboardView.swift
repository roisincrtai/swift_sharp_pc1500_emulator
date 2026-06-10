// KeyboardView.swift - On-screen PC-1500 keyboard.
// Same simplified grid and key-matrix codes as the reference Qt widget
// (keyboard.cpp keyDefs): col 0-7 strobed via PA0-PA7, col 8-15 via
// PB0-PB7, row = IN0-IN7. The ON key is wired separately (PB7 input).
import SwiftUI

struct PC1500Key: Identifiable {
    var id: String { "\(label)-\(gx)-\(gy)" }
    let label: String
    let col: Int     // matrix column (0-15), -1 for the ON key
    let row: Int     // matrix row (0-7)
    let gx: Int      // grid x
    let gy: Int      // grid y
    let gw: Int      // width in grid cells
    let gh: Int      // height in grid cells
    var isOnKey: Bool = false
}

// Ported verbatim from ref/src/keyboard.cpp keyDefs[]
private let keyDefs: [PC1500Key] = [
    // Top row: function keys and special
    PC1500Key(label: "OFF",  col: 0x0F, row: 0, gx: 0, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "MODE", col: 0x0F, row: 1, gx: 1, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "/",    col: 0x0E, row: 2, gx: 2, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "-",    col: 0x0D, row: 3, gx: 3, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "=",    col: 0x0D, row: 4, gx: 4, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "+",    col: 0x0C, row: 5, gx: 5, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "*",    col: 0x0A, row: 6, gx: 6, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "DEF",  col: 0x0B, row: 7, gx: 7, gy: 0, gw: 1, gh: 1),

    // Row 2: arrows and recall
    PC1500Key(label: "◀",    col: 0x08, row: 0, gx: 0, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "▲",    col: 0x09, row: 1, gx: 1, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "▼",    col: 0x0B, row: 2, gx: 2, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "▶",    col: 0x0C, row: 3, gx: 3, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "RCL",  col: 0x09, row: 4, gx: 4, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "CL",   col: 0x08, row: 5, gx: 5, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "ENTER", col: 0x00, row: 6, gx: 6, gy: 1, gw: 2, gh: 1),

    // Row 3: numbers top row
    PC1500Key(label: "7",  col: 0x06, row: 0, gx: 0, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "8",  col: 0x06, row: 1, gx: 1, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "9",  col: 0x06, row: 2, gx: 2, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "(",  col: 0x06, row: 3, gx: 3, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: ")",  col: 0x06, row: 4, gx: 4, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "F1", col: 0x01, row: 5, gx: 5, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "F2", col: 0x02, row: 6, gx: 6, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "F3", col: 0x03, row: 7, gx: 7, gy: 2, gw: 1, gh: 1),

    // Row 4: numbers middle row
    PC1500Key(label: "4",  col: 0x04, row: 0, gx: 0, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "5",  col: 0x04, row: 1, gx: 1, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "6",  col: 0x04, row: 2, gx: 2, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "D",  col: 0x04, row: 3, gx: 3, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "E",  col: 0x04, row: 4, gx: 4, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "F",  col: 0x04, row: 5, gx: 5, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "F4", col: 0x04, row: 6, gx: 6, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "F5", col: 0x05, row: 7, gx: 7, gy: 3, gw: 1, gh: 1),

    // Row 5: numbers bottom row
    PC1500Key(label: "1",  col: 0x02, row: 0, gx: 0, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "2",  col: 0x02, row: 1, gx: 1, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "3",  col: 0x02, row: 2, gx: 2, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "A",  col: 0x02, row: 3, gx: 3, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "B",  col: 0x02, row: 4, gx: 4, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "C",  col: 0x02, row: 5, gx: 5, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "F6", col: 0x06, row: 6, gx: 6, gy: 4, gw: 1, gh: 1),

    // Row 6: 0, period, SPC (+ ON key, wired separately to PB7)
    PC1500Key(label: "0",   col: 0x00, row: 0, gx: 0, gy: 5, gw: 1, gh: 1),
    PC1500Key(label: ".",   col: 0x00, row: 1, gx: 1, gy: 5, gw: 1, gh: 1),
    PC1500Key(label: "SPC", col: 0x00, row: 2, gx: 2, gy: 5, gw: 2, gh: 1),
    PC1500Key(label: "ON",  col: -1,   row: 0, gx: 7, gy: 5, gw: 1, gh: 1, isOnKey: true),

    // Row 7-8: QWERTY layout
    PC1500Key(label: "Q", col: 0x05, row: 0, gx: 0, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "W", col: 0x05, row: 1, gx: 1, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "E", col: 0x05, row: 2, gx: 2, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "R", col: 0x05, row: 3, gx: 3, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "T", col: 0x05, row: 4, gx: 4, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "Y", col: 0x05, row: 5, gx: 5, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "U", col: 0x05, row: 6, gx: 6, gy: 6, gw: 1, gh: 1),
    PC1500Key(label: "I", col: 0x05, row: 7, gx: 7, gy: 6, gw: 1, gh: 1),

    PC1500Key(label: "O", col: 0x03, row: 0, gx: 0, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "P", col: 0x03, row: 1, gx: 1, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "A", col: 0x03, row: 2, gx: 2, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "S", col: 0x03, row: 3, gx: 3, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "D", col: 0x03, row: 4, gx: 4, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "F", col: 0x03, row: 5, gx: 5, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "G", col: 0x03, row: 6, gx: 6, gy: 7, gw: 1, gh: 1),
    PC1500Key(label: "H", col: 0x03, row: 7, gx: 7, gy: 7, gw: 1, gh: 1),

    PC1500Key(label: "I", col: 0x01, row: 0, gx: 0, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "J", col: 0x01, row: 1, gx: 1, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "K", col: 0x01, row: 2, gx: 2, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "L", col: 0x01, row: 3, gx: 3, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "M", col: 0x01, row: 4, gx: 4, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "N", col: 0x01, row: 5, gx: 5, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "Z", col: 0x01, row: 6, gx: 6, gy: 8, gw: 1, gh: 1),
    PC1500Key(label: "X", col: 0x01, row: 7, gx: 7, gy: 8, gw: 1, gh: 1),

    // Modifier keys
    PC1500Key(label: "SHIFT", col: 0x01, row: 0, gx: 0, gy: 9, gw: 2, gh: 1),
    PC1500Key(label: "SML",   col: 0x02, row: 1, gx: 2, gy: 9, gw: 1, gh: 1),
]

struct KeyboardView: View {
    @EnvironmentObject var model: EmulatorModel

    static let cellW: CGFloat = 50
    static let cellH: CGFloat = 35
    static let gap: CGFloat = 4

    var body: some View {
        ZStack(alignment: .topLeading) {
            ForEach(keyDefs) { key in
                KeyButton(key: key) { pressed in
                    if key.isOnKey {
                        model.setOnKey(pressed: pressed)
                    } else {
                        model.setKey(col: key.col, row: key.row, pressed: pressed)
                    }
                }
                .frame(width: CGFloat(key.gw) * Self.cellW - Self.gap,
                       height: CGFloat(key.gh) * Self.cellH - Self.gap)
                .offset(x: CGFloat(key.gx) * Self.cellW,
                        y: CGFloat(key.gy) * Self.cellH)
            }
        }
        .frame(width: 8 * Self.cellW - Self.gap,
               height: 10 * Self.cellH - Self.gap,
               alignment: .topLeading)
    }
}

struct KeyButton: View {
    let key: PC1500Key
    let action: (Bool) -> Void
    @State private var pressed = false

    var body: some View {
        RoundedRectangle(cornerRadius: 5)
            .fill(pressed ? Color.accentColor
                          : (key.isOnKey ? Color(red: 0.55, green: 0.15, blue: 0.15)
                                         : Color(white: 0.22)))
            .overlay(
                RoundedRectangle(cornerRadius: 5)
                    .stroke(Color(white: 0.4), lineWidth: 1)
            )
            .overlay(
                Text(key.label)
                    .font(.system(size: 12, weight: .semibold, design: .rounded))
                    .foregroundColor(.white)
                    .minimumScaleFactor(0.6)
                    .lineLimit(1)
                    .padding(2)
            )
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in
                        if !pressed {
                            pressed = true
                            action(true)
                        }
                    }
                    .onEnded { _ in
                        pressed = false
                        action(false)
                    }
            )
    }
}
