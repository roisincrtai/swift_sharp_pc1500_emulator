// EmulatorModel.swift - View model bridging SwiftUI to the C++ core.
//
// Owns the single PC1500Emulator instance (a C++ class imported as a
// Swift reference type via SWIFT_IMMORTAL_REFERENCE), drives it with a
// 60 Hz tick timer (the core is RTC-synchronized internally, so each
// tick runs exactly the cycles wall-clock time dictates at 1.3 MHz),
// decodes the 156x7 LCD framebuffer into a CGImage, scans for ROM
// files, and maps host keyboard events into the 16x8 key matrix.
import SwiftUI
import AppKit
import CoreGraphics
import AVFoundation
import UniformTypeIdentifiers
import PC1500Core
import CxxStdlib

struct ExampleCategory: Identifiable {
    var id: String { title }
    let title: String
    let programs: [ROMEntry]
}
struct ExampleGroup: Identifiable {
    var id: String { title }
    let title: String
    let categories: [ExampleCategory]
}

struct ROMEntry: Identifiable, Hashable {
    let id: String          // absolute path
    let label: String       // relative path + size
    var path: String { id }
}

/// Fast-changing UI state lives in small separate objects, so a change
/// re-renders only the view that shows it (not the whole window).
final class DisplayState: ObservableObject {
    @Published var frameImage: CGImage?
    @Published var indicators: UInt16 = 0
}
final class StatusState: ObservableObject {
    @Published var speedText = "-- IPS / -- MHz"
    @Published var registerText = "P=---- S=---- A=-- X=---- Y=---- U=---- T=--"
    @Published var memoryText = "ROM: None | Cycles: 0"
}
struct PlotterStatus: Equatable {
    let color: Int
    let x: Int
    let y: Int
}

final class PaperState: ObservableObject {
    @Published var paperImage: CGImage?
    @Published var paperRows = 0
    @Published var plotterStatus = PlotterStatus(color: 0, x: 0, y: 0)
}

struct CassetteReadPosition: Equatable {
    var fraction: Double = 0
    var isReading = false
}

final class CassetteReadState: ObservableObject {
    @Published var position = CassetteReadPosition()
    @Published var code: CassetteCodePreview?
    @Published var needsInitialization = false
}

enum CassetteLoadState {
    case idle, loading, failed(String)
}

final class EmulatorModel: ObservableObject {
    static let lcdWidth = 156
    static let lcdHeight = 7

    // The C++ emulator core (imported reference type; app-lifetime singleton)
    // create() returns PC1500Emulator* — the importer maps it to Optional;
    // it never returns null, so unwrap once here.
    let emu: PC1500Emulator = PC1500Emulator.create()!

    // Fast-changing state (observed only by the views that show it)
    let display = DisplayState()
    let status = StatusState()
    let paper = PaperState()
    let cassetteRead = CassetteReadState()
    let program = ProgramState()
    private var programVisible = false
    private var lastListing = ""
    private var lastTapeProgress: CassetteCodePreview.Received?
    private var tapeProgramLines: [ProgramLine] = []

    @Published private(set) var plotterEnabled = false
    @Published private(set) var cassetteEnabled = false
    @Published private(set) var cassetteTape: CassetteTape?
    @Published private(set) var cassettePlaying = false
    @Published private(set) var cassetteLoadState = CassetteLoadState.idle
    @Published private(set) var tapeBusy = false
    @Published private var cassetteLibrary: ScopedFileAccess?
    var cassetteFolder: URL { cassetteLibrary?.url ?? Self.defaultCassetteFolder }
    private var cassetteLibraryNeedsAccess = false
    private var mountedTapeAccess: ScopedFileAccess?
    private var cassetteProgram: CassetteProgram?
    private var cassetteAnalysis: Task<Void, Never>?
    private var tapePlayer: AVAudioPlayer?
    private var machineRevision = 0
    private var pendingTapeLoad: (image: [UInt8], name: String, deadline: Date)?
    private var nativeTapeReadFinished = false

    private static let basType = UTType(filenameExtension: "bas") ?? .plainText
    private static let romLibraryKey = "romLibraryBookmark"
    private static let cassetteLibraryKey = "cassetteLibraryBookmark"

    // MARK: Published UI state (changes rarely)
    @Published var paused = false
    @Published var statusMessage = "Select a ROM to begin emulation."
    @Published var romEntries: [ROMEntry] = []
    @Published var selectedROM: ROMEntry?

    // BASIC example programs (bundled from share/examples)
    @Published var exampleGroups: [ExampleGroup] = []
    @Published var loadingProgram = false
    private var loadingName = ""

    // CE-150 plotter
    @Published var ce150Attached = false
    private var paperVersionShown: UInt32 = .max
    private var paperBuffer = [UInt8]()
    private var tickCount = 0

    private var romLibrary: ScopedFileAccess?
    // Reset reloads the last ROM path even if the library picker has changed.
    private var loadedROMLibrary: ScopedFileAccess?
    private var tickTimer: Timer?
    private var statusTimer: Timer?
    private var keyMonitor: Any?
    private var resignObserver: Any?
    /// Matrix key pressed by each host keyCode, so the key-up releases
    /// exactly what the key-down pressed even when the key-up event carries
    /// no characters (synthetic input, IME/dead keys) — otherwise the key
    /// stays down in the matrix and the ROM ignores every later key.
    private var heldHostKeys: [UInt16: (Int, Int)] = [:]

    // IPS measurement
    private var lastInstructionCount: UInt64 = 0
    private var lastCycleCount: UInt64 = 0
    private var lastStatusDate = Date()

    private var framebuffer = [UInt8](repeating: 0, count: lcdWidth * lcdHeight)
    private var lastFramebuffer = [UInt8]()

    init() {
        romLibrary = try? ScopedFileAccess.restoreLibrary(key: Self.romLibraryKey, readOnly: true)
        do {
            cassetteLibrary = try ScopedFileAccess.restoreLibrary(key: Self.cassetteLibraryKey, readOnly: false)
        } catch {
            cassetteLibraryNeedsAccess = true
        }
        scanROMDirectory()
        scanExamples()
        installKeyMonitor()

        // 60 Hz emulation tick + LCD refresh
        tickTimer = Timer.scheduledTimer(withTimeInterval: 1.0 / 60.0,
                                         repeats: true) { [weak self] _ in
            self?.onTick()
        }
        // 2 Hz execution status refresh
        statusTimer = Timer.scheduledTimer(withTimeInterval: 0.5,
                                           repeats: true) { [weak self] _ in
            self?.onStatusUpdate()
        }
    }

    deinit {
        tickTimer?.invalidate()
        statusTimer?.invalidate()
        cassetteAnalysis?.cancel()
        if let m = keyMonitor { NSEvent.removeMonitor(m) }
        if let o = resignObserver { NotificationCenter.default.removeObserver(o) }
    }

    // MARK: - Emulation loop

    private func onTick() {
        emu.tick()
        refreshLCD()
        tickCount += 1
        if plotterEnabled && ce150Attached && tickCount % 6 == 0 {   // paper at 10 Hz
            refreshPaper()
        }
        if cassetteEnabled && cassetteTape != nil {
            refreshCassetteReadPosition()
        }
        if loadingProgram && !emu.isTyping() {
            loadingProgram = false
            statusMessage = "\(loadingName) loaded. Type RUN and press ENTER."
            refreshProgram()
        }
        finishNativeTapeLoad()
        finishTapeLoad()
        finishCassetteRecording()
    }

    /// Refresh pen status even when the carriage moves with the pen raised.
    private func refreshPaper(force: Bool = false) {
        let status = PlotterStatus(color: Int(emu.plotterPenColor()),
                                   x: Int(emu.plotterX()), y: Int(emu.plotterY()))
        if paper.plotterStatus != status { paper.plotterStatus = status }
        let version = emu.paperVersion()
        if !force && version == paperVersionShown { return }
        paperVersionShown = version
        let w = Int(emu.paperWidth()), h = Int(emu.paperHeight())
        if paper.paperRows != h { paper.paperRows = h }
        guard h > 0 else { paper.paperImage = nil; return }
        if paperBuffer.count != w * h {
            paperBuffer = [UInt8](repeating: 0, count: w * h)
        }
        paperBuffer.withUnsafeMutableBufferPointer { buf in
            emu.copyPaper(buf.baseAddress!)
        }
        paper.paperImage = Self.makePaperImage(paperBuffer, width: w, height: h)
    }

    /// Indexed-colour CGImage: 0 paper, 1 black, 2 blue, 3 green, 4 red.
    static let paperPalette: [UInt8] = [
        0xF7, 0xED, 0xCE,   // paper
        0x22, 0x22, 0x26,   // black
        0x1F, 0x4F, 0xD1,   // blue
        0x1D, 0x8A, 0x3A,   // green
        0xD2, 0x3A, 0x2A,   // red
    ]
    private static func makePaperImage(_ px: [UInt8], width: Int, height: Int) -> CGImage? {
        guard let space = paperPalette.withUnsafeBufferPointer({ table in
                  CGColorSpace(indexedBaseSpace: CGColorSpaceCreateDeviceRGB(),
                               last: 4, colorTable: table.baseAddress!)
              }),
              let provider = CGDataProvider(data: Data(px) as CFData) else { return nil }
        return CGImage(width: width, height: height,
                       bitsPerComponent: 8, bitsPerPixel: 8, bytesPerRow: width,
                       space: space, bitmapInfo: CGBitmapInfo(rawValue: 0),
                       provider: provider, decode: nil,
                       shouldInterpolate: false, intent: .defaultIntent)
    }

    private func refreshLCD(force: Bool = false) {
        var changed = force
        framebuffer.withUnsafeMutableBufferPointer { buf in
            emu.copyFramebuffer(buf.baseAddress!)
        }
        if framebuffer != lastFramebuffer {
            lastFramebuffer = framebuffer
            changed = true
        }
        if changed {
            display.frameImage = Self.makeLCDImage(from: framebuffer)
        }
        let ind = emu.indicatorBits()
        if ind != display.indicators { display.indicators = ind }
    }

    /// Build a 156x7 RGBA CGImage with the classic green LCD palette
    /// (bg #A0B870, fg #203010).
    private static func makeLCDImage(from fb: [UInt8]) -> CGImage? {
        let w = lcdWidth, h = lcdHeight
        var pixels = [UInt8](repeating: 0, count: w * h * 4)
        for i in 0..<(w * h) {
            let on = fb[i] != 0
            pixels[i * 4 + 0] = on ? 0x20 : 0xA0
            pixels[i * 4 + 1] = on ? 0x30 : 0xB8
            pixels[i * 4 + 2] = on ? 0x10 : 0x70
            pixels[i * 4 + 3] = 0xFF
        }
        guard let provider = CGDataProvider(data: Data(pixels) as CFData) else {
            return nil
        }
        return CGImage(width: w, height: h,
                       bitsPerComponent: 8, bitsPerPixel: 32,
                       bytesPerRow: w * 4,
                       space: CGColorSpaceCreateDeviceRGB(),
                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                       provider: provider, decode: nil,
                       shouldInterpolate: false, intent: .defaultIntent)
    }

    private func onStatusUpdate() {
        refreshProgram()
        refreshCassetteReadiness()
        if cassettePlaying && tapePlayer?.isPlaying != true {
            cassettePlaying = false
        }
        let p = String(format: "P=%04X", emu.regP())
        let s = String(format: "S=%04X", emu.regS())
        let a = String(format: "A=%02X", emu.regA())
        let x = String(format: "X=%04X", emu.regX())
        let y = String(format: "Y=%04X", emu.regY())
        let u = String(format: "U=%04X", emu.regU())
        let t = String(format: "T=%02X", emu.regT())
        status.registerText = "\(p) \(s) \(a) \(x) \(y) \(u) \(t)"
        status.memoryText = "ROM: \(emu.romLoaded() ? "Loaded" : "None") | Cycles: \(emu.totalCycles())"

        if paused {
            status.speedText = "PAUSED"
            return
        }
        if emu.isPoweredOff() {
            status.speedText = "POWERED OFF (press ON)"
            lastInstructionCount = emu.instructionCount()
            lastCycleCount = emu.totalCycles()
            lastStatusDate = Date()
            return
        }
        let now = Date()
        let elapsed = now.timeIntervalSince(lastStatusDate)
        if elapsed > 0 {
            let deltaInstr = emu.instructionCount() &- lastInstructionCount
            let deltaCycles = emu.totalCycles() &- lastCycleCount
            let ips = Double(deltaInstr) / elapsed
            let mhz = Double(deltaCycles) / elapsed / 1_000_000.0
            let ipsStr: String
            if ips > 1_000_000 {
                ipsStr = String(format: "%.2f MIPS", ips / 1_000_000)
            } else if ips > 1_000 {
                ipsStr = String(format: "%.1f KIPS", ips / 1_000)
            } else {
                ipsStr = String(format: "%.0f IPS", ips)
            }
            status.speedText = String(format: "%@ | %.3f MHz", ipsStr, mhz)
        }
        lastInstructionCount = emu.instructionCount()
        lastCycleCount = emu.totalCycles()
        lastStatusDate = now
    }

    // MARK: - ROM management

    /// Scan the user-selected library recursively for ROM images.
    func scanROMDirectory() {
        guard let dir = romLibrary?.url.standardizedFileURL else {
            romEntries = []
            statusMessage = "Use Set ROM Library to select the folder containing your ROMs."
            return
        }

        let fm = FileManager.default
        let exts = Set(["rom", "bin", "dump"])
        let prefix = dir.path.hasSuffix("/") ? dir.path : dir.path + "/"
        var entries: [ROMEntry] = []
        if let it = fm.enumerator(at: dir, includingPropertiesForKeys: [.fileSizeKey, .isRegularFileKey],
                                  options: [.skipsHiddenFiles]) {
            for case let url as URL in it {
                guard exts.contains(url.pathExtension.lowercased()) else { continue }
                guard let properties = try? url.resourceValues(forKeys: [.fileSizeKey, .isRegularFileKey]),
                      properties.isRegularFile == true else { continue }
                let size = properties.fileSize ?? 0
                let rel = String(url.standardizedFileURL.path.dropFirst(prefix.count))
                let label = String(format: "%@  (%.1f KB)", rel, Double(size) / 1024.0)
                entries.append(ROMEntry(id: url.standardizedFileURL.path, label: label))
            }
        }
        entries.sort { $0.label.localizedStandardCompare($1.label) == .orderedAscending }
        romEntries = entries
        if let selectedROM {
            self.selectedROM = entries.first { $0.id == selectedROM.id }
        }
        statusMessage = entries.isEmpty ? "No ROM files found in the selected library." : ""
    }

    func loadROM(_ entry: ROMEntry) {
        if loadROMSelection(entry) {
            selectedROM = entry
        }
    }

    private func loadROMSelection(_ entry: ROMEntry) -> Bool {
        let type = loadROMFile(path: entry.path)
        guard type != 0 else { return false }
        if type == 4 && !emu.romLoaded(), let system = companionSystemROM(for: entry),
           loadROMFile(path: system.path) == 1 {
            let name = URL(fileURLWithPath: system.path).lastPathComponent
            statusMessage = "\(name) loaded with CE-150. At NEW0? :CHECK, press ON, type NEW0, and press ENTER."
        }
        return true
    }

    private func companionSystemROM(for accessory: ROMEntry) -> ROMEntry? {
        let directory = URL(fileURLWithPath: accessory.path).deletingLastPathComponent()
        let siblings = romEntries.filter {
            URL(fileURLWithPath: $0.path).deletingLastPathComponent() == directory
        }
        return uniqueSystemROM(in: siblings) ?? uniqueSystemROM(in: romEntries)
    }

    private func uniqueSystemROM(in entries: [ROMEntry]) -> ROMEntry? {
        var match: (entry: ROMEntry, image: Data)?
        for entry in entries {
            let url = URL(fileURLWithPath: entry.path)
            guard (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) == 0x4000,
                  let image = try? Data(contentsOf: url), image.count == 0x4000,
                  image.withUnsafeBytes({
                      let bytes = $0.bindMemory(to: UInt8.self)
                      return PC1500Emulator.isPC1500SystemROM(bytes.baseAddress, Int32(bytes.count))
                  }) else { continue }
            if let match {
                if match.image != image { return nil }
            } else {
                match = (entry, image)
            }
        }
        return match?.entry
    }

    func chooseROMLibrary() {
        guard let folder = chooseDirectory("Set ROM Library", startingAt: romLibrary?.url,
                                           message: "Allow the emulator to read ROMs in the selected folder.") else { return }
        do {
            romLibrary = try folder.rememberLibrary(key: Self.romLibraryKey, readOnly: true)
            scanROMDirectory()
        } catch {
            statusMessage = "Could not access the ROM library. Choose it again with Set ROM Library."
        }
    }

    /// Loads one image and returns its core ROM type, or zero on failure.
    private func loadROMFile(path: String) -> Int32 {
        let type = emu.loadROMFile(std.string(path))
        let name = URL(fileURLWithPath: path).lastPathComponent
        guard type != 0 else {
            statusMessage = "Failed to load ROM: \(name)"
            return 0
        }
        if type != 4 { loadedROMLibrary = romLibrary }
        machineRevision += 1
        loadingProgram = false
        pendingTapeLoad = nil
        ce150Attached = emu.isCE150Attached()
        if !ce150Attached { plotterEnabled = false }
        switch type {
        case 2:
            statusMessage = "\(name): Option module loaded at 0000-3FFF. Load a system ROM to boot."
        case 3:
            statusMessage = "\(name): Peripheral ROM loaded at 8000-BFFF."
        case 4:
            plotterEnabled = true
            emu.setPlotterEnabled(true)
            refreshPaper(force: true)
            statusMessage = emu.romLoaded()
                ? "CE-150 plotter connected. The PC-1500 restarted."
                : "CE-150 connected. Select a 16 KB PC-1500 system ROM to boot."
        default:
            statusMessage = "\(name) loaded. On the NEW0? :CHECK prompt, press ON, type NEW0, and press ENTER."
        }
        paused = emu.isPaused()
        refreshLCD(force: true)
        refreshProgram()
        refreshCassetteCode()
        return type
    }

    // MARK: - BASIC programs

    /// List the BASIC examples bundled with the app (Resources/examples,
    /// copied from share/examples at build time), grouped by machine and
    /// category from the file name: <machine>_<category>_<name>.bas
    func scanExamples() {
        guard let dir = Bundle.main.resourceURL?.appendingPathComponent("examples"),
              let files = try? FileManager.default.contentsOfDirectory(
                  at: dir, includingPropertiesForKeys: nil)
        else { exampleGroups = []; return }

        var groups: [String: [String: [ROMEntry]]] = [:]
        for url in files where url.pathExtension.lowercased() == "bas" {
            let parts = url.deletingPathExtension().lastPathComponent
                .split(separator: "_", maxSplits: 2).map(String.init)
            let machine = parts.count > 0 ? parts[0] : "other"
            let category = parts.count > 1 ? parts[1] : "misc"
            let title = (parts.count > 2 ? parts[2] : url.lastPathComponent)
                .replacingOccurrences(of: "_", with: " ")
            groups[machine, default: [:]][category, default: []]
                .append(ROMEntry(id: url.path, label: title))
        }
        let machineTitle = ["pc1500": "PC-1500", "ce1500": "CE-150 plotter"]
        exampleGroups = groups.keys.sorted(by: >).map { m in
            ExampleGroup(title: machineTitle[m] ?? m,
                         categories: groups[m]!.keys.sorted().map { c in
                             ExampleCategory(title: c.capitalized,
                                             programs: groups[m]![c]!.sorted { $0.label < $1.label })
                         })
        }
    }

    func loadProgram(_ entry: ROMEntry) { loadProgram(path: entry.path) }

    func runProgram() {
        guard emu.romLoaded() else { return }
        guard !cassetteRead.position.isReading, !loadingProgram, pendingTapeLoad == nil else {
            statusMessage = "Wait for the program to finish loading."
            return
        }
        emu.runProgram()
        statusMessage = "RUN"
    }

    /// Type a BASIC program into the machine (ON, PRO mode, NEW0, lines,
    /// RUN mode). The keystrokes are paced on emulated time.
    func loadProgram(path: String) {
        let name = URL(fileURLWithPath: path).lastPathComponent
        guard emu.romLoaded() else {
            statusMessage = "Load a system ROM before loading a program."
            return
        }
        guard let source = (try? String(contentsOfFile: path, encoding: .utf8))
                ?? (try? String(contentsOfFile: path, encoding: .isoLatin1)) else {
            statusMessage = "Cannot read \(name)."
            return
        }
        guard !loadingProgram && pendingTapeLoad == nil else {
            statusMessage = "Wait for the current program load to finish."
            return
        }
        let listing = source
            .replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "\t", with: " ")
            .trimmingCharacters(in: CharacterSet(charactersIn: "\u{FEFF}"))
        guard listing.split(separator: "\n").contains(where: { line in
            guard let first = line.first(where: { $0 != " " }) else { return false }
            return ("0"..."9").contains(first)
        }) else {
            statusMessage = "\(name) has no numbered BASIC lines."
            return
        }
        if paused { togglePause() }
        let lines = emu.loadProgram(std.string(listing))
        loadingName = name
        loadingProgram = true
        var msg = "Typing \(name) (\(lines) lines)…"
        if name.lowercased().hasPrefix("ce1500") && !ce150Attached {
            msg += " This program needs the CE-150 plotter: select CE-150.ROM in the ROM list."
        }
        statusMessage = msg
    }

    func setProgramVisible(_ visible: Bool) {
        programVisible = visible
        refreshProgram()
    }

    private func refreshProgram() {
        guard programVisible, pendingTapeLoad == nil else { return }
        if cassetteEnabled, cassetteRead.position.isReading, let tape = cassetteTape {
            let sample = cassetteRead.position.fraction * Double(tape.samples.count)
            let progress = cassetteRead.code?.received(at: sample)
            guard !program.isReceiving || progress != lastTapeProgress else { return }
            lastTapeProgress = progress
            if !program.isReceiving { program.isReceiving = true }
            var lines = Array(tapeProgramLines.prefix(progress?.completedCount ?? 0))
            if let partial = progress?.partialLine, !partial.isEmpty {
                lines.append(ProgramLine(tapeText: partial[...]))
            }
            program.lines = lines
            return
        }

        let wasReceiving = program.isReceiving
        if wasReceiving {
            program.isReceiving = false
            lastTapeProgress = nil
        }
        let listing = String(emu.basicListing())
        guard wasReceiving || listing != lastListing else { return }
        lastListing = listing
        program.lines = listing.split(separator: "\n").compactMap(ProgramLine.init)
    }

    func openBAS() {
        guard let file = chooseFile("Load Program (BAS)", type: Self.basType) else { return }
        file.use { loadProgram(path: $0.path) }
    }

    func saveBAS() {
        let lines = String(emu.basicListing()).split(separator: "\n").compactMap(ProgramLine.init)
        guard !lines.isEmpty, !loadingProgram, pendingTapeLoad == nil else {
            statusMessage = "Load or enter a BASIC program before saving."
            return
        }
        guard let file = saveFile("Save as BAS", type: Self.basType, name: "Program.bas") else { return }
        do {
            let source = lines.map { "\($0.number) \($0.source)" }.joined(separator: "\n")
            try file.use { try (source + "\n").write(to: $0, atomically: true, encoding: .utf8) }
            statusMessage = "Saved \(file.url.lastPathComponent)."
        } catch {
            statusMessage = "Could not save BAS. \(error.localizedDescription)"
        }
    }

    // MARK: - Cassette

    private static var defaultCassetteFolder: URL {
        let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        return support.appendingPathComponent("PC1500Emulator/Cassette", isDirectory: true)
    }

    func setCassetteEnabled(_ enabled: Bool) {
        cassetteEnabled = enabled
        emu.setCassetteEnabled(enabled)
        refreshCassetteReadPosition()
        if enabled {
            do {
                try createCassetteFolder()
                if cassetteLibraryNeedsAccess {
                    statusMessage = "Using the app’s Cassette folder. Use Set Cassette Library to grant access again."
                }
            } catch {
                statusMessage = "Could not create the cassette folder. Choose another folder in Cassette."
            }
        } else {
            stopCassettePlayback()
        }
    }

    private func createCassetteFolder() throws {
        try FileManager.default.createDirectory(at: cassetteFolder, withIntermediateDirectories: true)
    }

    private func setMountedTape(_ tape: CassetteTape, access: ScopedFileAccess?) {
        stopCassettePlayback()
        cassetteAnalysis?.cancel()
        cassetteProgram = nil
        cassetteRead.code = nil
        tapeProgramLines = []
        tape.samples.withUnsafeBufferPointer {
            emu.mountCassette($0.baseAddress!, Int32($0.count), tape.sampleRate)
        }
        refreshCassetteReadPosition()
        mountedTapeAccess = access
        cassetteTape = tape
        cassetteLoadState = .idle
        refreshCassetteReadiness()
        cassetteAnalysis = Task.detached(priority: .utility) { [weak self] in
            guard let program = try? tape.basicProgram(), !Task.isCancelled else { return }
            DispatchQueue.main.async { [weak self] in
                guard let self, self.cassetteTape?.id == tape.id else { return }
                self.cassetteProgram = program
                self.refreshCassetteCode()
            }
        }
    }

    private func refreshCassetteCode() {
        lastTapeProgress = nil
        guard let cassetteProgram, emu.romLoaded() else {
            cassetteRead.code = nil
            tapeProgramLines = []
            return
        }
        let source = cassetteProgram.image.withUnsafeBufferPointer {
            emu.decodeBasicSource($0.baseAddress, Int32($0.count))
        }
        let text = String(source.text)
        tapeProgramLines = text.split(separator: "\n").map(ProgramLine.init(tapeText:))
        cassetteRead.code = CassetteCodePreview(text: Array(text.utf8),
                                                byteOffsets: source.byteOffsets.map(Int.init),
                                                byteSamples: cassetteProgram.byteSamples)
    }

    private func refreshCassetteReadPosition() {
        let position = CassetteReadPosition(fraction: emu.cassetteReadPosition(),
                                            isReading: emu.cassetteIsReading())
        if !cassetteEnabled || position.fraction == 0 || position.isReading {
            nativeTapeReadFinished = false
        } else if cassetteRead.position.isReading {
            nativeTapeReadFinished = true
        }
        if cassetteRead.position != position { cassetteRead.position = position }
        if position.isReading || program.isReceiving { refreshProgram() }
    }

    private func refreshCassetteReadiness() {
        guard cassetteEnabled, cassetteTape != nil, ce150Attached, emu.romLoaded(),
              emu.basicIdle(), !cassetteRead.position.isReading else { return }
        let needsInitialization = basicBytes().isEmpty
        if cassetteRead.needsInitialization != needsInitialization {
            cassetteRead.needsInitialization = needsInitialization
        }
    }

    private func finishCassetteRecording() {
        let count = Int(emu.cassetteRecordingSize())
        guard cassetteEnabled, !tapeBusy, count > 0 else { return }
        do {
            try createCassetteFolder()
        } catch {
            statusMessage = "Could not write to the cassette folder. Choose another folder in Cassette."
            return
        }

        var recording = [UInt64](repeating: 0, count: count)
        recording.withUnsafeMutableBufferPointer { emu.takeCassetteRecording($0.baseAddress!) }
        let frames = recording
        let folder = cassetteFolder
        writeTape(access: cassetteLibrary) { try CassetteTape.writeRecording(frames, in: folder) }
    }

    func chooseCassetteLibrary() {
        guard let folder = chooseDirectory("Set Cassette Library", startingAt: cassetteFolder,
                                           message: "Allow the emulator to read and save WAV files in the selected folder.") else { return }
        do {
            if folder.url.standardizedFileURL == Self.defaultCassetteFolder.standardizedFileURL {
                cassetteLibrary = nil
                UserDefaults.standard.removeObject(forKey: Self.cassetteLibraryKey)
            } else {
                cassetteLibrary = try folder.rememberLibrary(key: Self.cassetteLibraryKey, readOnly: false)
            }
            cassetteLibraryNeedsAccess = false
            statusMessage = ""
        } catch {
            statusMessage = "Could not access the cassette library. Choose it again with Set Cassette Library."
        }
    }

    func showCassetteLibrary() {
        do {
            try createCassetteFolder()
            if !NSWorkspace.shared.open(cassetteFolder) {
                statusMessage = "Could not open the cassette library."
            }
        } catch {
            statusMessage = "Could not open the cassette library. \(error.localizedDescription)"
        }
    }

    func mountCassette() {
        guard !tapeBusy,
              let file = chooseFile("Load Cassette (WAV)", type: .wav, directory: cassetteFolder) else { return }
        openTape(file, loadProgram: false)
    }

    func openWAV() {
        guard !tapeBusy, canLoadTapeProgram(),
              let file = chooseFile("Load Program (WAV)", type: .wav, directory: cassetteFolder) else { return }
        openTape(file, loadProgram: true)
    }

    private func openTape(_ file: ScopedFileAccess, loadProgram: Bool) {
        stopCassettePlayback()
        if !cassetteEnabled { setCassetteEnabled(true) }
        tapeBusy = true
        cassetteLoadState = .loading
        statusMessage = "Reading \(file.url.lastPathComponent)…"
        let revision = machineRevision
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let result = Result { try file.use { try CassetteTape(url: $0) } }
            DispatchQueue.main.async {
                guard let self else { return }
                self.tapeBusy = false
                switch result {
                case let .success(tape):
                    self.setMountedTape(tape, access: file)
                    self.statusMessage = "Mounted \(file.url.lastPathComponent)."
                    if loadProgram && self.machineRevision == revision { self.loadMountedProgram() }
                case let .failure(error):
                    let message = "Could not open the WAV. \(error.localizedDescription)"
                    self.cassetteLoadState = .failed(message)
                    self.statusMessage = message
                }
            }
        }
    }

    private func canLoadTapeProgram() -> Bool {
        guard emu.romLoaded() else {
            statusMessage = "Load a system ROM before loading a program."
            return false
        }
        guard !loadingProgram, pendingTapeLoad == nil else {
            statusMessage = "Wait for the current program load to finish."
            return false
        }
        return true
    }

    func loadMountedProgram() {
        guard !tapeBusy, let tape = cassetteTape, canLoadTapeProgram() else { return }
        tapeBusy = true
        statusMessage = "Decoding \(tape.url.lastPathComponent)…"
        let revision = machineRevision
        let cachedImage = cassetteProgram?.image
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let result = Result { try cachedImage ?? tape.basicImage() }
            DispatchQueue.main.async {
                guard let self else { return }
                self.tapeBusy = false
                guard self.machineRevision == revision else { return }
                switch result {
                case let .success(image):
                    guard self.canLoadTapeProgram() else { return }
                    if self.paused { self.togglePause() }
                    self.queueTapeProgram(image, name: tape.url.lastPathComponent)
                case let .failure(error):
                    self.statusMessage = error.localizedDescription
                }
            }
        }
    }

    private func finishNativeTapeLoad() {
        guard nativeTapeReadFinished, emu.basicIdle(), pendingTapeLoad == nil else { return }
        nativeTapeReadFinished = false
        // On a cold boot, CLOAD can write BASIC over the uninitialized reserve area.
        guard !emu.basicMemoryInitialized(), let tape = cassetteTape else { return }
        let image = basicBytes()
        guard image.count > 1 else { return }
        queueTapeProgram(image, name: tape.url.lastPathComponent)
    }

    private func queueTapeProgram(_ image: [UInt8], name: String) {
        if !emu.basicMemoryInitialized() || basicBytes().isEmpty {
            // Let the ROM restore BASIC and reserve memory before putting the saved bytes back.
            _ = emu.loadProgram(std.string(""))
        }
        pendingTapeLoad = (image, name, Date().addingTimeInterval(6))
        statusMessage = "Loading \(name)…"
    }

    private func finishTapeLoad() {
        guard let pendingTapeLoad, !paused else { return }
        if emu.basicIdle(), !basicBytes().isEmpty {
            let loaded = pendingTapeLoad.image.withUnsafeBufferPointer {
                emu.replaceBasicImage($0.baseAddress!, Int32($0.count))
            }
            self.pendingTapeLoad = nil
            statusMessage = loaded
                ? "\(pendingTapeLoad.name) loaded. Type RUN and press ENTER."
                : "The tape program is invalid or exceeds available BASIC memory."
            refreshProgram()
        } else if Date() > pendingTapeLoad.deadline {
            self.pendingTapeLoad = nil
            statusMessage = "The PC-1500 did not become ready for cassette loading."
        }
    }

    private func basicBytes() -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: 0x7000)
        let count = bytes.withUnsafeMutableBufferPointer {
            Int(emu.copyBasicImage($0.baseAddress!, Int32($0.count)))
        }
        return Array(bytes.prefix(count))
    }

    func saveWAV() {
        guard !tapeBusy else { return }
        let image = basicBytes()
        guard image.count > 1, !loadingProgram, pendingTapeLoad == nil else {
            statusMessage = "Load or enter a BASIC program before saving."
            return
        }
        if !cassetteEnabled { setCassetteEnabled(true) }
        guard let file = saveFile("Save as WAV", type: .wav, name: "Program.wav",
                                 directory: cassetteFolder) else { return }
        let url = file.url
        writeTape(access: file) {
            try CassetteTape.writeProgram(image, name: url.deletingPathExtension().lastPathComponent, to: url)
            return url
        }
    }

    private func writeTape(access: ScopedFileAccess?, write: @escaping () throws -> URL) {
        tapeBusy = true
        statusMessage = "Saving cassette…"
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let result = Result { try CassetteTape(url: write()) }
            DispatchQueue.main.async {
                guard let self else { return }
                self.tapeBusy = false
                switch result {
                case let .success(tape):
                    self.setMountedTape(tape, access: access)
                    self.statusMessage = "Saved \(tape.url.lastPathComponent)."
                case let .failure(error):
                    self.statusMessage = "Could not save WAV. \(error.localizedDescription)"
                }
            }
        }
    }

    func toggleCassettePlayback() {
        if cassettePlaying {
            stopCassettePlayback()
        } else if let cassetteTape {
            do {
                tapePlayer = try AVAudioPlayer(contentsOf: cassetteTape.url)
                cassettePlaying = tapePlayer?.play() == true
                if !cassettePlaying { statusMessage = "Could not play the cassette." }
            } catch {
                statusMessage = "Could not play the cassette. \(error.localizedDescription)"
            }
        }
    }

    private func stopCassettePlayback() {
        tapePlayer?.stop()
        tapePlayer = nil
        cassettePlaying = false
    }

    private func chooseDirectory(_ title: String, startingAt directory: URL?, message: String) -> ScopedFileAccess? {
        let panel = NSOpenPanel()
        panel.title = title
        panel.message = message
        panel.prompt = "Allow Access"
        panel.directoryURL = directory
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        return panel.runModal() == .OK ? panel.url.map(ScopedFileAccess.init(selectedURL:)) : nil
    }

    private func chooseFile(_ title: String, type: UTType, directory: URL? = nil) -> ScopedFileAccess? {
        let panel = NSOpenPanel()
        panel.title = title
        panel.directoryURL = directory
        panel.allowedContentTypes = [type]
        return panel.runModal() == .OK ? panel.url.map(ScopedFileAccess.init(selectedURL:)) : nil
    }

    private func saveFile(_ title: String, type: UTType, name: String, directory: URL? = nil) -> ScopedFileAccess? {
        let panel = NSSavePanel()
        panel.title = title
        panel.directoryURL = directory
        panel.allowedContentTypes = [type]
        panel.nameFieldStringValue = name
        panel.canCreateDirectories = true
        return panel.runModal() == .OK ? panel.url.map(ScopedFileAccess.init(selectedURL:)) : nil
    }

    // MARK: - CE-150 plotter

    private func isPlotterROM(_ entry: ROMEntry) -> Bool {
        let url = URL(fileURLWithPath: entry.path)
        let name = url.deletingPathExtension().lastPathComponent.lowercased()
        return name.replacingOccurrences(of: "-", with: "").replacingOccurrences(of: "_", with: "") == "ce150"
    }

    func setPlotterEnabled(_ enabled: Bool) {
        if enabled && !ce150Attached {
            guard let entry = romEntries.first(where: isPlotterROM) else {
                statusMessage = "Choose a ROM library containing CE-150.rom to enable the plotter."
                return
            }
            guard loadROMSelection(entry), ce150Attached else { return }
        }
        emu.setPlotterEnabled(enabled)
        plotterEnabled = enabled
        if enabled { refreshPaper(force: true) }
    }


    func detachCE150() {
        emu.detachCE150()
        machineRevision += 1
        ce150Attached = false
        plotterEnabled = false
        pendingTapeLoad = nil
        loadingProgram = false
        refreshProgram()
        refreshCassetteCode()
        statusMessage = "CE-150 plotter disconnected; the PC-1500 restarted."
    }

    func clearPaper() {
        emu.clearPaper()
        refreshPaper(force: true)
    }

    func savePlotterPDF() {
        guard let file = saveFile("Save as PDF", type: .pdf, name: "Plotter.pdf") else { return }
        let rows = Int(emu.paperHeight())
        guard rows > 0 else {
            statusMessage = "There is no plotter output to save."
            return
        }

        let width = Int(emu.paperWidth())
        let top = Int(emu.plotterPaperTop())
        var segments = [PlotterSegment](repeating: PlotterSegment(), count: Int(emu.plotterSegmentCount()))
        segments.withUnsafeMutableBufferPointer {
            if let destination = $0.baseAddress { emu.copyPlotterSegments(destination) }
        }

        do {
            let pdf = try PlotterPDF.render(width: width, rows: rows, top: top,
                                            segments: segments, palette: Self.paperPalette)
            try file.use { try pdf.write(to: $0, options: .atomic) }
            statusMessage = "Saved \(file.url.lastPathComponent)."
        } catch {
            statusMessage = "Could not save PDF. \(error.localizedDescription)"
        }
    }

    func setPaperFeedKey(pressed: Bool) {
        emu.setPaperFeedKey(pressed)
    }

    // MARK: - Control

    func reset() {
        emu.reset()
        machineRevision += 1
        pendingTapeLoad = nil
        loadingProgram = false
        refreshProgram()
        paused = emu.isPaused()
        statusMessage = "CPU reset."
    }

    func togglePause() {
        let newPaused = !emu.isPaused()
        emu.setPaused(newPaused)
        paused = newPaused
        statusMessage = newPaused ? "Emulation paused." : "Emulation resumed."
    }

    // MARK: - Keyboard

    func setKey(col: Int, row: Int, pressed: Bool) {
        emu.setKey(Int32(col), Int32(row), pressed)
    }

    func setOnKey(pressed: Bool) {
        emu.setOnKey(pressed)
    }

    /// ON as a tap: the ROM reacts to the press edge, and a self-timed
    /// release cannot get stuck if the button's mouse-up is lost.
    func tapOnKey() {
        emu.setOnKey(true)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { [weak self] in
            self?.emu.setOnKey(false)
        }
    }

    /// Host (Mac) keyboard -> PC-1500 matrix.
    /// Matrix codes verified against PockEmul (col = KS strobe bit 0-7,
    /// row = IN bit 0-7); see KeyboardView.swift for the full table.
    private static let hostCharMap: [Character: (Int, Int)] = [
        "q": (6, 5), "w": (1, 5), "e": (4, 5), "r": (5, 5),
        "t": (7, 5), "y": (0, 5), "u": (2, 5), "i": (3, 5),
        "o": (3, 2), "p": (5, 2),
        "a": (6, 3), "s": (1, 3), "d": (4, 3), "f": (5, 3),
        "g": (7, 3), "h": (0, 3), "j": (2, 3), "k": (3, 3),
        "l": (3, 1),
        "z": (6, 6), "x": (1, 6), "c": (4, 6), "v": (5, 6),
        "b": (7, 6), "n": (0, 6), "m": (2, 6),
        "0": (2, 7), "1": (2, 0), "2": (0, 0), "3": (7, 0),
        "4": (2, 1), "5": (0, 1), "6": (7, 1),
        "7": (2, 2), "8": (0, 2), "9": (7, 2),
        " ": (5, 7), ".": (1, 0), "-": (1, 1), "+": (4, 0),
        "*": (4, 1), "/": (4, 2), "=": (5, 0),
        "(": (3, 6), ")": (3, 0),
    ]

    /// macOS virtual key codes for special keys.
    /// Mac characters that are SHIFT + key on the PC-1500. SHIFT there is a
    /// latch (tap SHIFT, then the key), so these are sent as two taps.
    private static let shiftKey = (0, 4)
    private static let hostShiftedCharMap: [Character: (Int, Int)] = [
        ",": (1, 1),  // SHIFT -
        ";": (4, 0),  // SHIFT +
        ":": (4, 1),  // SHIFT *
        "?": (4, 2),  // SHIFT /
        "@": (5, 0),  // SHIFT =
        "<": (3, 6),  // SHIFT (
        ">": (3, 0),  // SHIFT )
        "^": (5, 7),  // SHIFT SPACE
        "!": (1, 4),  // SHIFT F1
        "\"": (4, 4), // SHIFT F2
        "#": (5, 4),  // SHIFT F3
        "$": (7, 4),  // SHIFT F4
        "%": (2, 4),  // SHIFT F5
        "&": (3, 4),  // SHIFT F6
    ]

    private static let hostKeyCodeMap: [UInt16: (Int, Int)] = [
        36: (3, 7),   // Return -> ENTER
        76: (3, 7),   // Keypad Enter -> ENTER
        51: (6, 2),   // Delete -> CL
        123: (5, 1),  // Left
        124: (6, 0),  // Right
        126: (0, 7),  // Up
        125: (7, 7),  // Down
        122: (1, 4),  // F1
        120: (4, 4),  // F2
        99: (5, 4),   // F3
        118: (7, 4),  // F4
        96: (2, 4),   // F5
        97: (3, 4),   // F6
    ]

    private func installKeyMonitor() {
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .keyUp]) {
            [weak self] event in
            guard let self else { return event }
            // Leave Cmd shortcuts (menus) alone
            if event.modifierFlags.contains(.command) || NSApp.modalWindow != nil
                || event.window?.firstResponder is NSTextView { return event }
            return self.handleKeyEvent(event) ? nil : event
        }
        // Key-ups are not delivered once the app loses focus: release all.
        resignObserver = NotificationCenter.default.addObserver(
            forName: NSApplication.didResignActiveNotification,
            object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            // Mouse-ups and key-ups can be lost across a focus change:
            // release held keys (ON and on-screen keys too), but let a
            // program that is being typed in continue.
            self.heldHostKeys.removeAll()
            self.emu.releaseHeldKeys()
        }
    }

    /// Returns true if the event was consumed.
    private func handleKeyEvent(_ event: NSEvent) -> Bool {
        if event.type == .keyUp {
            if let (col, row) = heldHostKeys.removeValue(forKey: event.keyCode) {
                setKey(col: col, row: row, pressed: false)
                return true
            }
            return false
        }

        if event.isARepeat { return heldHostKeys[event.keyCode] != nil } // swallow auto-repeat

        let ch = event.charactersIgnoringModifiers?.lowercased().first

        // Symbols that need the PC-1500 SHIFT latch: send SHIFT tap + key tap
        if let ch, let (col, row) = Self.hostShiftedCharMap[ch] {
            let (sc, sr) = Self.shiftKey
            setKey(col: sc, row: sr, pressed: true)
            setKey(col: sc, row: sr, pressed: false)
            setKey(col: col, row: row, pressed: true)
            setKey(col: col, row: row, pressed: false)
            return true
        }

        let mapped: (Int, Int)?
        if let m = Self.hostKeyCodeMap[event.keyCode] {
            mapped = m
        } else if let ch {
            mapped = Self.hostCharMap[ch]
        } else {
            mapped = nil
        }
        guard let (col, row) = mapped else { return false }

        // Injected text (automation, text expanders, some IMEs) arrives as
        // key-downs with keyCode 0 and NO key-ups. keyCode 0 is physically
        // only the "A" key, so anything else on it is a tap: press and
        // release now — the core paces both on emulated time.
        if event.keyCode == 0 && ch != "a" {
            setKey(col: col, row: row, pressed: true)
            setKey(col: col, row: row, pressed: false)
            return true
        }

        // A new key-down on a keyCode that is still held (missed key-up):
        // release the old matrix key first.
        if let (oc, or) = heldHostKeys[event.keyCode] {
            setKey(col: oc, row: or, pressed: false)
        }
        heldHostKeys[event.keyCode] = (col, row)
        setKey(col: col, row: row, pressed: true)
        return true
    }
}
