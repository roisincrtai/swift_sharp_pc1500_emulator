import AVFoundation
import Foundation

struct CassetteTape {
    let url: URL
    let samples: [Float]
    let sampleRate: Double
    let peaks: [ClosedRange<Float>]

    var duration: Double { Double(samples.count) / sampleRate }

    init(url: URL) throws {
        let file = try AVAudioFile(forReading: url, commonFormat: .pcmFormatFloat32, interleaved: false)
        let format = file.processingFormat
        guard format.sampleRate.isFinite, (8_000...384_000).contains(format.sampleRate) else {
            throw TapeError.unsupportedAudio
        }
        let stride = max(1, Int(format.sampleRate / 16_000))
        guard file.length > 0, file.length / Int64(stride) <= 72_000_000,
              let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: 8_192) else {
            throw TapeError.unsupportedAudio
        }
        var signal: [Float] = []
        var offset = 0
        var channel = 0
        while file.framePosition < file.length {
            try file.read(into: buffer)
            let count = Int(buffer.frameLength)
            guard let channels = buffer.floatChannelData, count > 0 else { break }
            if signal.isEmpty {
                channel = (0..<Int(format.channelCount)).max { a, b in
                    let first = (0..<count).reduce(Float.zero) { $0 + abs(channels[a][$1]) }
                    let second = (0..<count).reduce(Float.zero) { $0 + abs(channels[b][$1]) }
                    return first < second
                } ?? 0
            }
            var index = offset
            while index < count {
                let sample = channels[channel][index]
                signal.append(sample.isFinite ? min(1, max(-1, sample)) : 0)
                index += stride
            }
            offset = index - count
        }
        guard !signal.isEmpty else { throw TapeError.unsupportedAudio }
        self.url = url
        samples = signal
        sampleRate = format.sampleRate / Double(stride)
        let bins = min(signal.count, 1_000)
        peaks = (0..<bins).map { bin in
            let slice = signal[bin * signal.count / bins..<(bin + 1) * signal.count / bins]
            return (slice.min() ?? 0)...(slice.max() ?? 0)
        }
    }

    /// Decode the CE-150's FSK BASIC file, including the header and block checksums.
    func basicImage() throws -> [UInt8] {
        var reader = TapeReader(samples: samples, rate: sampleRate)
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
            while image.count < length {
                guard let block = reader.bytes(min(80, length - image.count)),
                      reader.checksum(block) else { throw TapeError.corruptProgram }
                image.append(contentsOf: block)
            }
            guard image.last == 0xFF, reader.bytes(1) == [0x55] else {
                throw TapeError.corruptProgram
            }
            return image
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

    static func writeRecording(_ frames: [UInt64], to url: URL) throws {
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
        try writer.wav().write(to: url, options: .atomic)
    }
}

enum TapeError: LocalizedError {
    case unsupportedAudio, notBASIC, corruptProgram

    var errorDescription: String? {
        switch self {
        case .unsupportedAudio: return "The WAV has no supported audio samples."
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

    init(samples: [Float], rate: Double) {
        let peak = samples.reduce(Float.zero) { max($0, abs($1)) }
        let hysteresis = max(0.00001, peak * 0.06)
        var crossing = 0.0
        var base: Float = 0
        var previous: Float = 0
        var armed = false
        var edges: [Double] = []
        for (i, sample) in samples.enumerated() {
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
                return value
            }
        }
        return nil
    }

    mutating func bytes(_ count: Int) -> [UInt8]? {
        var result: [UInt8] = []
        for _ in 0..<count {
            guard let low = nibble(), let high = nibble() else { return nil }
            result.append(low | (high << 4))
        }
        return result
    }

    mutating func checksum(_ bytes: [UInt8]) -> Bool {
        guard let checksum = self.bytes(2) else { return false }
        return bytes.reduce(0) { $0 + Int($1) } == Int(checksum[0]) * 256 + Int(checksum[1])
    }
}
