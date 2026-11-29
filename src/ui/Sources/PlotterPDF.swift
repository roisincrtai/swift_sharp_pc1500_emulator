import CoreGraphics
import Foundation
import PC1500Core

enum PlotterPDF {
    private static let stepSize: CGFloat = 1.5
    private static let margin: CGFloat = 12
    private static let rowsPerPage = 480

    static func render(width: Int, rows: Int, top: Int, segments: [PlotterSegment],
                       palette: [UInt8]) throws -> Data {
        let buffer = NSMutableData()
        var firstBox = pageBox(width: width, rows: min(rows, rowsPerPage))
        guard let consumer = CGDataConsumer(data: buffer as CFMutableData),
              let context = CGContext(consumer: consumer, mediaBox: &firstBox, nil) else {
            throw RenderError.createContext
        }

        var colors: [CGColor] = []
        for index in stride(from: 0, to: palette.count, by: 3) {
            let red = CGFloat(palette[index]) / 255
            let green = CGFloat(palette[index + 1]) / 255
            let blue = CGFloat(palette[index + 2]) / 255
            colors.append(CGColor(red: red, green: green, blue: blue, alpha: 1))
        }
        for offset in stride(from: 0, to: rows, by: rowsPerPage) {
            let count = min(rowsPerPage, rows - offset)
            let firstRow = top + offset
            var box = pageBox(width: width, rows: count)
            let boxData = withUnsafeBytes(of: &box) { Data($0) }
            context.beginPDFPage([kCGPDFContextMediaBox as String: boxData] as CFDictionary)
            context.saveGState()

            let paper = CGRect(x: margin, y: margin,
                               width: CGFloat(width) * stepSize, height: CGFloat(count) * stepSize)
            context.setFillColor(colors[0])
            context.fill(paper)
            context.clip(to: paper)
            context.translateBy(x: paper.minX, y: paper.maxY)
            context.scaleBy(x: stepSize, y: -stepSize)
            context.setLineWidth(1)
            context.setLineCap(.round)
            context.setLineJoin(.round)

            var ink: Int?
            var lastPoint: CGPoint?
            for segment in segments {
                let start = Int(segment.y0)
                let end = Int(segment.y1)
                guard max(start, end) >= firstRow, min(start, end) < firstRow + count else { continue }
                let color = Int(segment.color) + 1
                if ink != color {
                    context.strokePath()
                    context.setStrokeColor(colors[color])
                    context.setFillColor(colors[color])
                    ink = color
                    lastPoint = nil
                }

                let first = CGPoint(x: CGFloat(segment.x0) + 0.5, y: CGFloat(start - firstRow) + 0.5)
                let last = CGPoint(x: CGFloat(segment.x1) + 0.5, y: CGFloat(end - firstRow) + 0.5)
                if first == last {
                    context.strokePath()
                    context.fillEllipse(in: CGRect(x: first.x - 0.5, y: first.y - 0.5, width: 1, height: 1))
                    lastPoint = nil
                } else {
                    if lastPoint != first { context.move(to: first) }
                    context.addLine(to: last)
                    lastPoint = last
                }
            }
            context.strokePath()

            context.restoreGState()
            context.endPDFPage()
        }
        context.closePDF()
        return buffer as Data
    }

    private static func pageBox(width: Int, rows: Int) -> CGRect {
        CGRect(x: 0, y: 0, width: CGFloat(width) * stepSize + 2 * margin,
               height: CGFloat(rows) * stepSize + 2 * margin)
    }

    private enum RenderError: LocalizedError {
        case createContext

        var errorDescription: String? { "Could not create the PDF drawing context." }
    }
}
