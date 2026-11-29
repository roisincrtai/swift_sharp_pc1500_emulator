import SwiftUI

struct ProgramLine: Identifiable {
    var id: String { address }
    let number: String
    let address: String
    let source: String
    let label: String
    let code: String
    let comment: String

    init?(_ row: Substring) {
        let fields = row.split(separator: "\t", maxSplits: 3, omittingEmptySubsequences: false)
        guard fields.count == 4 else { return nil }
        number = String(fields[0])
        address = String(fields[1])
        source = String(fields[3])
        var body = fields[3][...]
        if body.first == "\"", let end = body.dropFirst().firstIndex(of: "\""),
           body[body.index(after: end)...].first == ":" {
            label = String(body[body.index(after: body.startIndex)..<end])
            body = body[body.index(end, offsetBy: 2)...]
        } else {
            label = ""
        }
        var quoted = false
        var commentStart: Substring.Index?
        for index in body.indices {
            if body[index] == "\"" { quoted.toggle() }
            let rest = body[index...]
            if !quoted && (index == body.startIndex || ": ".contains(body[body.index(before: index)]))
                && (rest == "REM" || rest.hasPrefix("REM ")) {
                commentStart = index
                break
            }
        }
        if let commentStart {
            code = String(body[..<commentStart]).trimmingCharacters(in: CharacterSet(charactersIn: ": "))
            comment = String(body[commentStart...].dropFirst(3)).trimmingCharacters(in: .whitespaces)
        } else {
            code = String(body)
            comment = ""
        }
    }
}

final class ProgramState: ObservableObject {
    @Published var lines: [ProgramLine] = []
}

struct ProgramView: View {
    @ObservedObject var program: ProgramState
    private let rowHeight: CGFloat = 17
    private let visibleLineCount = 16
    private let widths: [CGFloat] = [42, 86, 45, 292, 158]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            row(["Line", "Label", "Addr", "Code", "Comment"], header: true)
            Divider().overlay(LCDView.ink.opacity(0.3))
            ScrollView {
                if program.lines.isEmpty {
                    Text("No BASIC program in memory")
                        .frame(height: rowHeight)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.horizontal, 4)
                } else {
                    LazyVStack(alignment: .leading, spacing: 0) {
                        ForEach(program.lines) { line in
                            row([line.number, line.label, line.address, line.code, line.comment])
                        }
                    }
                }
            }
            .frame(height: CGFloat(visibleLineCount) * rowHeight)
        }
        .padding(5)
        .font(.system(size: 11, design: .monospaced))
        .foregroundStyle(LCDView.ink)
        .textSelection(.enabled)
        .background {
            LCDView.glass.overlay(PixelGrid(scale: 4).stroke(LCDView.gridInk, lineWidth: 0.5))
        }
        .clipShape(RoundedRectangle(cornerRadius: 4))
    }

    private func row(_ cells: [String], header: Bool = false) -> some View {
        HStack(spacing: 8) {
            ForEach(cells.indices, id: \.self) { index in
                Text(cells[index])
                    .fontWeight(header ? .bold : .regular)
                    .lineLimit(1)
                    .frame(width: widths[index], alignment: .leading)
                    .help(cells[index])
            }
        }
        .padding(.horizontal, 4)
        .frame(height: rowHeight)
    }
}
