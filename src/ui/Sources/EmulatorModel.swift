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
final class PaperState: ObservableObject {
    @Published var paperImage: CGImage?
    @Published var paperRows = 0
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

    // MARK: Published UI state (changes rarely)
    @Published var paused = false
    @Published var statusMessage = "Select a ROM to begin emulation."
    @Published var romEntries: [ROMEntry] = []
    @Published var selectedROM: ROMEntry?

    // BASIC example programs (bundled from share/examples)
    @Published var exampleGroups: [ExampleGroup] = []
    @Published var loadingProgram = false
    private var loadingName = ""

    // CE-150 printer
    @Published var ce150Attached = false
    private var paperVersionShown: UInt32 = .max
    private var paperBuffer = [UInt8]()
    private var tickCount = 0
    private var lastLoadResult = 0

    private var romDir: URL?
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
        if let m = keyMonitor { NSEvent.removeMonitor(m) }
        if let o = resignObserver { NotificationCenter.default.removeObserver(o) }
    }

    // MARK: - Emulation loop

    private func onTick() {
        emu.tick()
        refreshLCD()
        tickCount += 1
        if ce150Attached && tickCount % 6 == 0 {   // paper at 10 Hz
            refreshPaper()
        }
        if loadingProgram && !emu.isTyping() {
            loadingProgram = false
            statusMessage = "\(loadingName) loaded. Type RUN and press ENTER."
        }
    }

    /// Rebuild the paper image when the printer has drawn something new.
    private func refreshPaper(force: Bool = false) {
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
    private static let paperPalette: [UInt8] = [
        0xFB, 0xF8, 0xEE,   // paper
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

    /// Search likely locations for the ROM directory (the copy bundled at
    /// build time first, then share/rom in the source tree), then scan it
    /// recursively for *.rom / *.ROM / *.bin / *.dump files.
    func scanROMDirectory() {
        var candidates: [URL] = []
        if let res = Bundle.main.resourceURL {
            candidates.append(res.appendingPathComponent("rom"))
        }
        // The app is built to <repo>/build/unsigned/<Config>/
        let exeDir = Bundle.main.bundleURL.deletingLastPathComponent()
        for up in ["", "../", "../../", "../../../"] {
            candidates.append(exeDir.appendingPathComponent(up + "share/rom"))
        }
        candidates.append(URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
            .appendingPathComponent("share/rom"))

        let fm = FileManager.default
        romDir = candidates.first { url in
            var isDir: ObjCBool = false
            return fm.fileExists(atPath: url.path, isDirectory: &isDir) && isDir.boolValue
        }?.standardizedFileURL

        guard let dir = romDir else {
            romEntries = []
            statusMessage = "Warning: ROM directory not found. Use Browse to load a ROM."
            return
        }

        let exts = Set(["rom", "bin", "dump"])
        var entries: [ROMEntry] = []
        if let it = fm.enumerator(at: dir, includingPropertiesForKeys: [.fileSizeKey]) {
            for case let url as URL in it {
                guard exts.contains(url.pathExtension.lowercased()) else { continue }
                let size = (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
                let rel = url.standardizedFileURL.path
                    .replacingOccurrences(of: dir.path + "/", with: "")
                let label = String(format: "%@  (%.1f KB)", rel, Double(size) / 1024.0)
                entries.append(ROMEntry(id: url.standardizedFileURL.path, label: label))
            }
        }
        entries.sort { $0.label < $1.label }
        romEntries = entries
        statusMessage = entries.isEmpty
            ? "No ROM files in \(dir.path)"
            : "Found \(entries.count) ROM(s) in \(dir.path)"
    }

    func loadROM(_ entry: ROMEntry) {
        // Keep the picker on whatever was chosen (system ROM or CE-150);
        // only a failed load goes back to the previous selection.
        if loadROMFile(path: entry.path) {
            selectedROM = entry
        } else {
            let current = selectedROM
            selectedROM = nil
            DispatchQueue.main.async { self.selectedROM = current }
        }
    }

    func browseForROM() {
        let panel = NSOpenPanel()
        panel.title = "Load PC-1500 ROM"
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        if let dir = romDir { panel.directoryURL = dir }
        if panel.runModal() == .OK, let url = panel.url {
            _ = loadROMFile(path: url.path)
        }
    }

    /// Returns true if the image was loaded (machine reset and running).
    @discardableResult
    private func loadROMFile(path: String) -> Bool {
        let type = emu.loadROMFile(std.string(path))
        lastLoadResult = Int(type)
        let name = URL(fileURLWithPath: path).lastPathComponent
        switch type {
        case 0:
            statusMessage = "Failed to load ROM: \(name)"
            return false
        case 2:
            statusMessage = "\(name): Option module loaded at 0000-3FFF. Need system ROM for full boot."
        case 3:
            statusMessage = "\(name): CE-158 peripheral ROM loaded at 8000-BFFF."
            ce150Attached = emu.isCE150Attached()
        case 4:
            ce150Attached = true
            refreshPaper(force: true)
            if emu.romLoaded() {
                statusMessage = "CE-150 printer connected; the PC-1500 restarted with it. "
                    + "Try LPRINT, LLIST, COLOR 0-3 (cassette is not emulated)."
            } else {
                statusMessage = "CE-150 printer connected. Now load a system ROM."
                return true
            }
        default:
            // A freshly reset PC-1500 has empty RAM, so the ROM asks for
            // NEW0 exactly like the real machine after a full reset.
            statusMessage = "\(name): System ROM loaded. On \"NEW0? :CHECK\" press ON, "
                + "then type NEW0 and ENTER to initialise memory. MODE toggles RUN/PRO."
        }
        paused = false
        refreshLCD(force: true)
        return true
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
        let machineTitle = ["pc1500": "PC-1500", "ce1500": "CE-150 printer"]
        exampleGroups = groups.keys.sorted(by: >).map { m in
            ExampleGroup(title: machineTitle[m] ?? m,
                         categories: groups[m]!.keys.sorted().map { c in
                             ExampleCategory(title: c.capitalized,
                                             programs: groups[m]![c]!.sorted { $0.label < $1.label })
                         })
        }
    }

    func loadProgram(_ entry: ROMEntry) { loadProgram(path: entry.path) }

    /// Type RUN + ENTER (the machine must be in RUN mode, as after loading).
    func runProgram() {
        guard emu.romLoaded() else { return }
        emu.typeText(std.string("RUN\n"))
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
        guard let source = try? String(contentsOfFile: path, encoding: .utf8)
                ?? String(contentsOfFile: path, encoding: .isoLatin1) else {
            statusMessage = "Cannot read \(name)."
            return
        }
        if paused { togglePause() }
        let lines = emu.loadProgram(std.string(source))
        loadingName = name
        loadingProgram = true
        var msg = "Typing \(name) (\(lines) lines)…"
        if name.lowercased().hasPrefix("ce1500") && !ce150Attached {
            msg += " This program needs the CE-150 printer: select CE-150.ROM in the ROM list."
        }
        statusMessage = msg
    }

    // MARK: - CE-150 printer

    func detachCE150() {
        emu.detachCE150()
        ce150Attached = false
        statusMessage = "CE-150 printer disconnected; the PC-1500 restarted."
    }

    func clearPaper() {
        emu.clearPaper()
        refreshPaper(force: true)
    }

    func setPaperFeedKey(pressed: Bool) {
        emu.setPaperFeedKey(pressed)
    }

    // MARK: - Control

    func reset() {
        emu.reset()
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
            if event.modifierFlags.contains(.command) { return event }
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
