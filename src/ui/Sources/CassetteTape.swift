import AudioToolbox
import AVFoundation
import Darwin
import Foundation

struct CassetteProgram {
    let image: [UInt8]
    let byteSamples: [ClosedRange<Double>]
}

struct CassetteCodePreview {
    struct Received: Equatable {
        let completedCount: Int
        let partialLine: String
    }

    private let text: [UInt8]
    private let lineEnds: [Int]
    private let characterSamples: [Double]

    init(text: [UInt8], byteOffsets: [Int], byteSamples: [ClosedRange<Double>]) {
        self.text = text
        lineEnds = text.indices.filter { text[$0] == 0x0A }
        var samples: [Double] = []
        samples.reserveCapacity(text.count)
        var firstByte = 0
        var firstCharacter = 0
        while firstCharacter < byteOffsets.count {
            let lastByte = byteOffsets[firstCharacter]
            var end = firstCharacter + 1
            while end < byteOffsets.count && byteOffsets[end] == lastByte { end += 1 }
            // BASIC keywords occupy one or two tape bytes but display as multiple characters.
            // Space those characters across the bytes that produced them.
            let characterCount = end - firstCharacter
            let byteCount = lastByte - firstByte + 1
            for character in 1...characterCount {
                let progress = Double(character * byteCount) / Double(characterCount)
                let index = Int(progress.rounded(.up)) - 1
                let byte = byteSamples[firstByte + index]
                let sample = byte.lowerBound + (byte.upperBound - byte.lowerBound) * (progress - Double(index))
                samples.append(sample)
            }
            firstByte = lastByte + 1
            firstCharacter = end
        }
        characterSamples = samples
    }

    func line(at sample: Double) -> String {
        let result = received(at: sample)
        if !result.partialLine.isEmpty || result.completedCount == 0 {
            return result.partialLine
        }
        // Hold a completed line until the next line starts arriving.
        let line = result.completedCount - 1
        let start = line > 0 ? lineEnds[line - 1] + 1 : 0
        return String(decoding: text[start..<lineEnds[line]], as: UTF8.self)
    }

    func received(at sample: Double) -> Received {
        let characterCount = count(atOrBefore: sample, in: characterSamples)
        let completedCount = count(atOrBefore: characterCount - 1, in: lineEnds)
        let start = completedCount > 0 ? lineEnds[completedCount - 1] + 1 : 0
        return Received(completedCount: completedCount,
                        partialLine: String(decoding: text[start..<characterCount], as: UTF8.self))
    }

    private func count<T: Comparable>(atOrBefore value: T, in values: [T]) -> Int {
        var lower = 0
        var upper = values.count
        while lower < upper {
            let middle = (lower + upper) / 2
            if values[middle] <= value { lower = middle + 1 }
            else { upper = middle }
        }
        return lower
    }
}

struct CassetteTape {
    let id = UUID()
    let url: URL
    let samples: [Float]
    let sampleRate: Double
    let peaks: [ClosedRange<Float>]
    let waveformPeak: Float
    let firstSignalSample: Int

    var duration: Double { Double(samples.count) / sampleRate }

    init(url: URL) throws {
        let file = try AVAudioFile(forReading: url, commonFormat: .pcmFormatFloat32, interleaved: false)
        let format = file.processingFormat
        // WAV stores its sample rate as an unsigned 32-bit integer.
        guard (1...Double(UInt32.max)).contains(format.sampleRate), format.channelCount > 0,
              let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: 8_192) else {
            throw TapeError.unsupportedAudioFormat
        }
        let stride = max(1, Int(format.sampleRate / 16_000))
        let maximumSamples = 72_000_000
        guard file.length <= Int64(maximumSamples) * Int64(stride) else {
            throw TapeError.audioTooLong
        }
        var signal: [Float] = []
        var offset = 0
        var channel: Int? = format.channelCount == 1 ? 0 : nil
        while true {
            do {
                try file.read(into: buffer)
            } catch let error as NSError
                where error.domain == NSOSStatusErrorDomain && error.code == Int(kAudioFileEndOfFileError) {
                break
            }
            let count = Int(buffer.frameLength)
            guard count > 0 else { break }
            guard let channels = buffer.floatChannelData else { throw TapeError.unsupportedAudioFormat }
            if channel == nil {
                // A silent lead-in gives no indication of which channel carries the tape.
                var strongest: Float = 0
                for candidate in 0..<Int(format.channelCount) {
                    let level = (0..<count).reduce(Float.zero) { sum, index in
                        let sample = channels[candidate][index]
                        return sum + (sample.isFinite ? abs(sample) : 0)
                    }
                    if level > strongest {
                        strongest = level
                        channel = candidate
                    }
                }
            }
            let track = channels[channel ?? 0]
            var index = offset
            while index < count {
                let sample = track[index]
                signal.append(sample.isFinite ? min(1, max(-1, sample)) : 0)
                index += stride
            }
            offset = index - count
            guard signal.count <= maximumSamples else { throw TapeError.audioTooLong }
        }
        guard !signal.isEmpty else { throw TapeError.emptyAudio }
        self.url = url
        samples = signal
        sampleRate = format.sampleRate / Double(stride)
        let bins = min(signal.count, 1_000)
        peaks = (0..<bins).map { bin in
            let slice = signal[bin * signal.count / bins..<(bin + 1) * signal.count / bins]
            return (slice.min() ?? 0)...(slice.max() ?? 0)
        }
        let peak = peaks.reduce(Float.zero) { max($0, abs($1.lowerBound), abs($1.upperBound)) }
        waveformPeak = peak > 0 ? peak : 1
        firstSignalSample = signal.firstIndex { abs($0) > peak * 0.02 } ?? 0
    }

    func basicImage() throws -> [UInt8] {
        try basicProgram().image
    }

    /// Decode the CE-150's FSK BASIC file and locate its program bytes on the tape.
    func basicProgram() throws -> CassetteProgram {
        var reader = try TapeReader(samples: samples, rate: sampleRate)
        let signature = Array(UInt8(0x10)...UInt8(0x17))
        while let marker = reader.nibble() {
            guard marker == 0x0A else { continue }
            let candidate = reader
            guard reader.bytes(signature.count) == signature else {
                reader = candidate
                continue
            }
            guard let fields = reader.bytes(32), reader.checksum(signature + fields) else {
                throw TapeError.corruptProgram
            }
            guard fields[0] == 1 else { throw TapeError.notBASIC }
            let length = Int(fields[28]) * 256 + Int(fields[29]) + 1
            guard length <= 0x7000 else { throw TapeError.corruptProgram }
            var image: [UInt8] = []
            var byteSamples: [ClosedRange<Double>] = []
            while image.count < length {
                try Task.checkCancellation()
                var block: [UInt8] = []
                for _ in 0..<min(80, length - image.count) {
                    guard let byte = reader.byte() else { throw TapeError.corruptProgram }
                    block.append(byte)
                    byteSamples.append(reader.byteSamples)
                }
                guard reader.checksum(block) else { throw TapeError.corruptProgram }
                image.append(contentsOf: block)
            }
            guard image.last == 0xFF, reader.bytes(1) == [0x55] else {
                throw TapeError.corruptProgram
            }
            return CassetteProgram(image: image, byteSamples: byteSamples)
        }
        throw TapeError.notBASIC
    }

    static func writeProgram(_ image: [UInt8], name: String, to url: URL) throws {
        guard !image.isEmpty, image.count <= 0x7000 else { throw TapeError.corruptProgram }
        let size = image.count - 1
        var header = Array(UInt8(0x10)...UInt8(0x17)) + [1]
        let nameBytes = name.uppercased().utf8.prefix(16).map { (32...90).contains($0) ? $0 : 0x20 }
        header += nameBytes + Array(repeating: 0, count: 16 - nameBytes.count)
        header += Array(repeating: 0, count: 11)
        header += [UInt8(size >> 8), UInt8(size & 0xFF), 0, 0]

        var writer = TapeWriter()
        writer.leader(seconds: 8.01)
        writer.nibble(0x0A)
        writer.block(header)
        writer.leader(seconds: 0.260)
        for start in stride(from: 0, to: image.count, by: 80) {
            writer.block(Array(image[start..<min(start + 80, image.count)]))
        }
        writer.leader(seconds: 0.262)
        writer.byte(0x55)
        writer.leader(seconds: 0.05)
        try writer.wav().write(to: url, options: .atomic)
    }

    static func writeRecording(_ frames: [UInt64], in directory: URL, at date: Date = Date()) throws -> URL {
        var writer = TapeWriter()
        var elapsed: UInt64 = 0
        for frame in frames {
            let start = frame >> 8
            if start > elapsed {
                writer.leader(seconds: Double(start - elapsed) / 1_300_000)
            }
            writer.serialFrame(UInt8(truncatingIfNeeded: frame))
            elapsed = start + 11 * 4_096
        }
        writer.leader(seconds: 0.05)

        let fileManager = FileManager.default
        let wav = writer.wav()
        let stagingURL = directory.appendingPathComponent(".\(UUID().uuidString).wav")
        try wav.write(to: stagingURL, options: .atomic)
        defer { try? fileManager.removeItem(at: stagingURL) }

        let timestamp = date.ISO8601Format().filter { $0 != "-" && $0 != ":" }
        var sequence = 1
        while true {
            let number = String(format: "%03ld", sequence)
            let url = directory.appendingPathComponent("cassette_\(timestamp)_\(number).wav")
            // Claim the filename atomically, even when multiple saves pick the same number.
            let error = stagingURL.withUnsafeFileSystemRepresentation { source in
                url.withUnsafeFileSystemRepresentation { destination in
                    renamex_np(source, destination, UInt32(RENAME_EXCL)) == 0 ? 0 : errno
                }
            }
            switch error {
            case 0:
                return url
            case EEXIST, EISDIR:
                break
            case ENOTSUP:
                do {
                    try wav.write(to: url, options: .withoutOverwriting)
                    return url
                } catch let error as CocoaError where error.code == .fileWriteFileExists {
                    break
                }
            default:
                throw NSError(domain: NSPOSIXErrorDomain, code: Int(error))
            }
            sequence += 1
        }
    }
}

enum TapeError: LocalizedError {
    case unsupportedAudioFormat, emptyAudio, audioTooLong, notBASIC, corruptProgram

    var errorDescription: String? {
        switch self {
        case .unsupportedAudioFormat: return "The WAV audio format could not be decoded."
        case .emptyAudio: return "The WAV contains no audio frames."
        case .audioTooLong: return "The WAV exceeds the cassette’s audio length limit."
        case .notBASIC: return "No PC-1500 BASIC recording was found in the WAV."
        case .corruptProgram: return "The PC-1500 recording is incomplete or has a checksum error."
        }
    }
}

// The LH5811 sends a start bit, four data bits in low-bit-first order,
// then six mark bits. Four 1.27 kHz or eight 2.54 kHz cycles encode one bit.
private struct TapeWriter {
    static let rate: UInt32 = 20_312
    private var audio = Data()
    private static let tones: [Data] = [4, 8].map { cycles in
        var bytes = Data()
        for sample in 0..<64 {
            let angle = Double(sample * cycles) * 2 * Double.pi / 64
            bytes.appendLE(UInt16(bitPattern: Int16(sin(angle) * 23_000)))
        }
        return bytes
    }

    mutating func leader(seconds: Double) {
        for _ in 0..<Int((seconds * Double(Self.rate) / 64).rounded()) {
            audio.append(Self.tones[1])
        }
    }

    mutating func nibble(_ value: UInt8) {
        serialFrame(value | 0xF0)
    }

    mutating func serialFrame(_ value: UInt8) {
        audio.append(Self.tones[0])
        for bit in 0..<8 {
            audio.append(Self.tones[Int((value >> bit) & 1)])
        }
        for _ in 0..<2 {
            audio.append(Self.tones[1])
        }
    }

    mutating func byte(_ value: UInt8) {
        nibble(value & 0x0F)
        nibble(value >> 4)
    }

    mutating func block(_ values: [UInt8]) {
        for value in values { byte(value) }
        let checksum = values.reduce(0) { $0 + Int($1) }
        byte(UInt8((checksum >> 8) & 0xFF))
        byte(UInt8(checksum & 0xFF))
    }

    func wav() -> Data {
        var data = Data("RIFF".utf8)
        data.appendLE(UInt32(36 + audio.count))
        data.append(contentsOf: "WAVEfmt ".utf8)
        data.appendLE(UInt32(16))
        data.appendLE(UInt16(1))  // PCM
        data.appendLE(UInt16(1))  // Mono
        data.appendLE(Self.rate)
        data.appendLE(Self.rate * 2)
        data.appendLE(UInt16(2))
        data.appendLE(UInt16(16))
        data.append(contentsOf: "data".utf8)
        data.appendLE(UInt32(audio.count))
        data.append(audio)
        return data
    }
}

private extension Data {
    mutating func appendLE<T: FixedWidthInteger>(_ integer: T) {
        var littleEndian = integer.littleEndian
        Swift.withUnsafeBytes(of: &littleEndian) { append(contentsOf: $0) }
    }
}

private struct TapeReader {
    private let edges: [Double]
    private var bit: Double
    private var cursor = 1
    private var nibbleStart = 0.0
    private(set) var byteSamples = 0.0...0.0

    init(samples: [Float], rate: Double) throws {
        let peak = samples.reduce(Float.zero) { max($0, abs($1)) }
        let hysteresis = max(0.00001, peak * 0.06)
        var crossing = 0.0
        var base: Float = 0
        var previous: Float = 0
        var armed = false
        var edges: [Double] = []
        for (i, sample) in samples.enumerated() {
            if i % 8_192 == 0 { try Task.checkCancellation() }
            base += (sample - base) * 0.005
            let value = sample - base
            if value <= -hysteresis { armed = true }
            if armed && previous < 0 && value >= 0 {
                crossing = Double(i - 1) + Double(-previous / (value - previous))
            }
            if armed && value >= hysteresis {
                edges.append(crossing)
                armed = false
            }
            previous = value
        }
        self.edges = edges
        bit = rate / 317.38
    }

    mutating func nibble() -> UInt8? {
        while cursor + 1 < edges.count {
            let startIndex = cursor
            cursor += 1
            let start = edges[startIndex]
            let duration = edges[startIndex + 1] - start
            guard duration > bit * 0.17, duration < bit * 0.35,
                  start - edges[startIndex - 1] < bit * 0.18 else { continue }

            // Recalibrate the bit period from an uninterrupted pilot tone.
            if startIndex >= 32 {
                let pilot = (start - edges[startIndex - 32]) / 4
                if abs(pilot - bit) < bit * 0.09 { bit = pilot }
            }

            var index = startIndex
            var value: UInt8 = 0
            var valid = true
            for cell in 0..<10 {
                let lower = start + bit * (Double(cell) + 0.18)
                let upper = start + bit * (Double(cell) + 0.81)
                var short = 0
                var long = 0
                while index + 1 < edges.count {
                    let period = edges[index + 1] - edges[index]
                    let center = edges[index] + period / 2
                    if center > upper { break }
                    if center >= lower {
                        if period >= bit * 0.075 && period < bit * 0.18 { short += 1 }
                        if period >= bit * 0.18 && period < bit * 0.35 { long += 1 }
                    }
                    index += 1
                }
                if (short + long < 2) || (cell == 0 && short >= long)
                    || (cell >= 5 && short <= long) {
                    valid = false
                    break
                }
                if (1...4).contains(cell) && short > long {
                    value |= 1 << (cell - 1)
                }
            }
            if valid {
                cursor = max(cursor, index)
                nibbleStart = start
                return value
            }
        }
        return nil
    }

    mutating func byte() -> UInt8? {
        guard let low = nibble() else { return nil }
        let start = nibbleStart
        guard let high = nibble() else { return nil }
        byteSamples = start...(nibbleStart + bit * 5)
        return low | (high << 4)
    }

    mutating func bytes(_ count: Int) -> [UInt8]? {
        var result: [UInt8] = []
        for _ in 0..<count {
            guard let value = byte() else { return nil }
            result.append(value)
        }
        return result
    }

    mutating func checksum(_ bytes: [UInt8]) -> Bool {
        guard let checksum = self.bytes(2) else { return false }
        return bytes.reduce(0) { $0 + Int($1) } == Int(checksum[0]) * 256 + Int(checksum[1])
    }
}
