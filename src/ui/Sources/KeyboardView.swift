// KeyboardView.swift - On-screen PC-1500 keyboard.
// Key matrix codes verified against PockEmul's PC-1500 implementation:
// 8 strobe columns (KS0-KS7, driven via LH5811 DDA register) x 8 rows
// (IN0-IN7, read by the CPU ITA instruction):
//
//   col0: 2 5 8 H SHIFT Y N UP       col4: + * / D F2 E C RCL
//   col1: . - OFF S F1 W X RSV       col5: = LEFT P F F3 R V SPACE
//   col2: 1 4 7 J F5 U M 0           col6: RIGHT MODE CL A DEF Q Z SML
//   col3: ) L O K F6 I ( ENTER       col7: 3 6 9 G F4 T B DOWN
//
// The ON key is wired separately (LH5811 PB7 input + IF bit 1).
import SwiftUI

struct PC1500Key: Identifiable {
    var id: String { "\(label)-\(gx)-\(gy)" }
    let label: String
    let col: Int     // matrix column (KS strobe bit, 0-7), -1 for ON
    let row: Int     // matrix row (IN bit, 0-7)
    let gx: Int      // grid x
    let gy: Int      // grid y
    let gw: Int      // width in grid cells
    let gh: Int      // height in grid cells
    var isOnKey: Bool = false
}

private let keyDefs: [PC1500Key] = [
    // Row 0: function keys, mode controls, arrows, ON
    PC1500Key(label: "F1", col: 1, row: 4, gx: 0, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "F2", col: 4, row: 4, gx: 1, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "F3", col: 5, row: 4, gx: 2, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "F4", col: 7, row: 4, gx: 3, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "F5", col: 2, row: 4, gx: 4, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "F6", col: 3, row: 4, gx: 5, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "OFF",  col: 1, row: 2, gx: 6, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "MODE", col: 6, row: 1, gx: 7, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "CL",   col: 6, row: 2, gx: 8, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "◀", col: 5, row: 1, gx: 9,  gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "▲", col: 0, row: 7, gx: 10, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "▼", col: 7, row: 7, gx: 11, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "▶", col: 6, row: 0, gx: 12, gy: 0, gw: 1, gh: 1),
    PC1500Key(label: "ON", col: -1, row: 0, gx: 13, gy: 0, gw: 1, gh: 1, isOnKey: true),

    // Row 1: QWERTY top row + numeric pad
    PC1500Key(label: "Q", col: 6, row: 5, gx: 0, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "W", col: 1, row: 5, gx: 1, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "E", col: 4, row: 5, gx: 2, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "R", col: 5, row: 5, gx: 3, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "T", col: 7, row: 5, gx: 4, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "Y", col: 0, row: 5, gx: 5, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "U", col: 2, row: 5, gx: 6, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "I", col: 3, row: 5, gx: 7, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "O", col: 3, row: 2, gx: 8, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "P", col: 5, row: 2, gx: 9, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "7", col: 2, row: 2, gx: 10, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "8", col: 0, row: 2, gx: 11, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "9", col: 7, row: 2, gx: 12, gy: 1, gw: 1, gh: 1),
    PC1500Key(label: "/", col: 4, row: 2, gx: 13, gy: 1, gw: 1, gh: 1),

    // Row 2: home row + numeric pad
    PC1500Key(label: "A", col: 6, row: 3, gx: 0, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "S", col: 1, row: 3, gx: 1, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "D", col: 4, row: 3, gx: 2, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "F", col: 5, row: 3, gx: 3, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "G", col: 7, row: 3, gx: 4, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "H", col: 0, row: 3, gx: 5, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "J", col: 2, row: 3, gx: 6, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "K", col: 3, row: 3, gx: 7, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "L", col: 3, row: 1, gx: 8, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "RCL", col: 4, row: 7, gx: 9, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "4", col: 2, row: 1, gx: 10, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "5", col: 0, row: 1, gx: 11, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "6", col: 7, row: 1, gx: 12, gy: 2, gw: 1, gh: 1),
    PC1500Key(label: "*", col: 4, row: 1, gx: 13, gy: 2, gw: 1, gh: 1),

    // Row 3: bottom letter row + numeric pad
    PC1500Key(label: "SHIFT", col: 0, row: 4, gx: 0, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "Z", col: 6, row: 6, gx: 1, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "X", col: 1, row: 6, gx: 2, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "C", col: 4, row: 6, gx: 3, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "V", col: 5, row: 6, gx: 4, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "B", col: 7, row: 6, gx: 5, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "N", col: 0, row: 6, gx: 6, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "M", col: 2, row: 6, gx: 7, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "(", col: 3, row: 6, gx: 8, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: ")", col: 3, row: 0, gx: 9, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "1", col: 2, row: 0, gx: 10, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "2", col: 0, row: 0, gx: 11, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "3", col: 7, row: 0, gx: 12, gy: 3, gw: 1, gh: 1),
    PC1500Key(label: "-", col: 1, row: 1, gx: 13, gy: 3, gw: 1, gh: 1),

    // Row 4: modifiers, space, enter + numeric pad bottom
    PC1500Key(label: "SML", col: 6, row: 7, gx: 0, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "DEF", col: 6, row: 4, gx: 1, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "SPC", col: 5, row: 7, gx: 2, gy: 4, gw: 4, gh: 1),
    PC1500Key(label: "ENTER", col: 3, row: 7, gx: 6, gy: 4, gw: 2, gh: 1),
    PC1500Key(label: "=", col: 5, row: 0, gx: 8, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "RSV", col: 1, row: 7, gx: 9, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "0", col: 2, row: 7, gx: 10, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: ".", col: 1, row: 0, gx: 11, gy: 4, gw: 1, gh: 1),
    PC1500Key(label: "+", col: 4, row: 0, gx: 12, gy: 4, gw: 2, gh: 1),
]

struct KeyboardView: View {
    @EnvironmentObject var model: EmulatorModel

    static let cellW: CGFloat = 50
    static let cellH: CGFloat = 36
    static let gap: CGFloat = 4

    static let width = 14 * cellW - gap

    var body: some View {
        ZStack(alignment: .topLeading) {
            ForEach(keyDefs) { key in
                KeyButton(key: key) { pressed in
                    if key.isOnKey {
                        if pressed { model.tapOnKey() }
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
        .frame(width: Self.width,
               height: 5 * Self.cellH - Self.gap,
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
