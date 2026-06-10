# PC-1500 Emulator (Swift + pure C++)

A Sharp PC-1500 pocket computer emulator for macOS. The emulator core is **pure C++17** (no Qt, no Apple frameworks); the UI is **Swift/SwiftUI**. The two are glued together with **Swift/C++ interoperability** through a Clang module map. Build system is **CMake** (Xcode generator on macOS).

A previous Qt/C++ implementation is preserved unmodified in `ref/` and serves as the behavioral reference; the C++ core in `core/` is a faithful port of it.

## Overview

The Sharp PC-1500 (1982) is an 8-bit pocket computer featuring:
- **CPU**: Sharp LH5801 CMOS 8-bit microprocessor at 1.3 MHz (2.6 MHz crystal / 2)
- **ROM**: 16KB system ROM (SC61328F) at C000H-FFFFH
- **RAM**: 3.5KB — 2KB user RAM (4000H-47FFH) + 1.5KB system RAM (7800H-7BFFH)
- **LCD**: 156 x 7 dot matrix (LF8082GE), using four SC882G 4-bit display driver chips
- **I/O**: LH5811 I/O port controller for keyboard scanning, cassette tape, buzzer
- **Keyboard**: 62-key QWERTY layout with 16-column x 8-row matrix (PA0-PA7 + PB0-PB7 strobe, IN0-IN7 input)

## Project Layout

```
CMakeLists.txt           # Top-level: project, output dirs, adds core/ and ui/
CMakePresets.json        # Presets: default/macos/macos-debug (Xcode), linux (core test only)
run_build.sh             # rm -rf build; cmake --preset macos; cmake --build --preset macos -j
core/                    # Pure C++17 emulator core — no Qt, no Apple dependencies
  CMakeLists.txt         # pc1500core static lib + pc1500coretest headless test
  include/
    module.modulemap     # `module PC1500Core` exposing PC1500Core/emulator.h to Swift
    PC1500Core/
      lh5801.h           # LH5801 CPU (verbatim from ref/)
      memory.h           # Memory bus (de-Qt'd: const char* paths instead of QFile)
      ioport.h           # LH5811 I/O port controller (verbatim from ref/)
      emulator.h         # PC1500Emulator facade — the only header Swift imports
  src/
    lh5801.cpp           # CPU implementation (ref/ + two documented fixes, see below)
    memory.cpp           # Memory bus (QFile/QByteArray → std::ifstream/std::vector)
    ioport.cpp           # I/O ports (verbatim from ref/)
    emulator.cpp         # Facade: wiring, RTC-synced tick, 512Hz timer IRQ, LCD decode
  test/
    coretest.cpp         # Headless smoke test (boots ROM, dumps LCD as ASCII, PASS/FAIL)
ui/                      # SwiftUI macOS app (pure Swift; C++ only via PC1500Core module)
  CMakeLists.txt         # MACOSX_BUNDLE target, interop flags, ROM bundling
  Info.plist.in          # Bundle plist template (hi-res capable, macOS 14+)
  Sources/
    PC1500App.swift      # @main App, Emulation menu (⌘R reset, ⌘P pause, ⌘L load)
    EmulatorModel.swift  # ObservableObject: owns PC1500Emulator, timers, ROM scan, key map
    ContentView.swift    # Window layout: ROM bar / LCD / status panel / keyboard
    LCDView.swift        # 156x7 CGImage at 6x scale, pixel grid, indicator row
    KeyboardView.swift   # On-screen key grid (ported keyDefs[]) + ON key
ref/                     # Reference Qt implementation (unmodified)
  src/                   # Qt sources (lh5801, memory, ioport, lcd, keyboard, mainwindow)
rom/pc1500/              # sys1500.rom (16KB system ROM), ce-150.rom (8KB peripheral)
rom/ROM1500/             # ASM listings of the system ROM (ASM1500/ASMADDR/ASMIO/ASMSBR)
reference_manual/        # PC-1500 Technical Reference Manual (PDF)
user/Instructions.md     # Timestamped user-intent history
```

## Building

### Prerequisites (macOS)
- Xcode 15+ (Swift 5.9+ for C++ interoperability)
- CMake 3.25+

### macOS (app)

```bash
./run_build.sh
# equivalent to:
#   rm -rf build
#   cmake --preset macos
#   cmake --build --preset macos -j
open build/unsigned/Release/PC1500Emulator.app
```

The app is ad-hoc signed (`CODE_SIGN_IDENTITY=-`). ROM images from `rom/` are copied into `PC1500Emulator.app/Contents/Resources/rom` at build time, so the app works out of the box.

### Headless core test (any platform)

```bash
cmake --preset linux            # or macos
cmake --build --preset linux -j
./build/unsigned/Release/pc1500coretest rom/pc1500/sys1500.rom [seconds]
```

The test loads a ROM, emulates N wall-clock-synced seconds, dumps CPU registers, the indicator bytes and the 156x7 framebuffer as ASCII, and reports PASS if the CPU is executing in ROM space and display activity occurred (lit pixels or nonzero indicator bytes 764E/764F).

### Output layout

- `build/artifacts/` — CMake binaryDir (intermediates)
- `build/unsigned/<Config>/` — app bundle / test executable
- `build/lib/<Config>/` — static libraries

## Swift / C++ Interoperability

The design rule: **Swift implements only the UI; the emulator is pure C++.** No Objective-C(++) bridging headers — direct Swift/C++ interop:

1. `core/include/module.modulemap` declares:
   ```
   module PC1500Core {
       header "PC1500Core/emulator.h"
       requires cplusplus
       export *
   }
   ```
2. The Swift target compiles with (see `ui/CMakeLists.txt`):
   - `-cxx-interoperability-mode=default` (enables C++ interop)
   - `-parse-as-library` (for the `@main` SwiftUI entry point)
   - `-I <repo>/core/include` (so the importer finds the module map)
3. Swift sources do `import PC1500Core` and `import CxxStdlib` (the latter for `std.string`, constructed from a Swift `String` as `std.string(path)`).
4. `PC1500Emulator` is annotated `SWIFT_IMMORTAL_REFERENCE` (from `<swift/bridging>`, with a no-op fallback macro when that header is absent, e.g. building the core on Linux). Swift therefore imports it as a **reference type** — never copied. This is essential: the CPU object holds raw pointers into `Memory`/`IOPort`, so C++ copy (value) semantics in Swift would be fatal. Instances are created with the `PC1500Emulator.create()` factory and live for the app's lifetime (immortal — never deallocated).
5. The Swift app links the `pc1500core` static library.

### Facade API (`core/include/PC1500Core/emulator.h`)

`PC1500Emulator` is the single class Swift talks to:

- `static PC1500Emulator *create()` — factory (the returned pointer is imported as `Optional` in Swift; unwrapped once at creation since it never returns null)
- `int loadROMFile(const std::string&)` — auto-detect + load; 0=error, 1=system ROM, 2=option module, 3=peripheral ROM; full reset + unpause on success. Remembers the path for `reset()` re-loads.
- `void reset()` / `void setPaused(bool)` / `bool isPaused()`
- `void tick()` — advance emulation to "now"; call at ~60 Hz (see Timing)
- `void setKey(int col, int row, bool pressed)` — matrix cols 0-15, rows 0-7
- `void setOnKey(bool)` — ON key (wired to PB7 input, not in the matrix)
- `void clearAllKeys()`
- `void copyFramebuffer(uint8_t *dest)` — decodes the display buffer into 156x7 row-major bytes (0/1); Swift passes an `UnsafeMutablePointer<UInt8>`
- `uint8_t displayBufferByte(int offset)` — raw display buffer access (0x000-0x1FF)
- `uint16_t indicatorBits()` — low byte 764EH, high byte 764FH
- Status: `totalCycles()`, `instructionCount()`, `regP/S/A/X/Y/U/T()`
- Constants: `LCD_WIDTH=156`, `LCD_HEIGHT=7`, `CPU_CLOCK_MHZ=1.3`, `TIMER_IRQ_INTERVAL=2539`, `MAX_CYCLES_PER_TICK=65000`

The facade owns `Memory`, `IOPort`, `LH5801` by value, wires `Memory::setIOPort()` and `LH5801::ioPort` in its constructor.

## Emulation Timing

The CPU runs at the original 1.3 MHz clock speed, synchronized to the host's real-time clock inside `PC1500Emulator::tick()` (using `std::chrono::steady_clock`). The UI calls `tick()` at ~60 Hz; each call computes how many CPU cycles should have elapsed since the RTC base (`elapsed_µs × 1.3`) and executes exactly that many. A safety cap of 65,000 cycles per tick prevents UI freezes (the RTC base is rebased when hit, preventing perpetual catch-up). Resuming from pause also rebases the RTC to avoid a burst of catch-up cycles.

**Timer interrupt**: inside the run loop, when `totalCycles` crosses the next 512 Hz boundary (every ~2539 cycles), the facade sets IF register bit 0 via `IOPort::setIFBit(0x01)` and calls `LH5801::triggerTimerIRQ()`. Bit 0 = timer; bit 1 (serial/break) must NOT be set by the timer — the ROM's idle loop at E26C checks IF bit 1 and skips keyboard scan AND display rendering when set.

## ROM Handling

The app recursively scans for `*.rom / *.bin / *.dump` (case-insensitive) in the first existing of: `<bundle>/Contents/Resources/rom`, `<bundle dir>/rom`, `<bundle dir>/../rom`, `<bundle dir>/../../rom`, `<cwd>/rom`. Selecting an entry in the picker auto-loads it; "Browse…" opens an NSOpenPanel. Loading performs a full reset (`Memory::clearAll()` zeros all RAM and display buffer; the ROM array is pre-filled with 0xFF to prevent stale data).

### ROM Auto-Detection (`Memory::loadAuto()`)

1. **Option module** (type 2, → 0000H-3FFFH): Byte 0 = 0x55 AND byte 4 is a valid ROM size code (0x04/0x08/0x10/0x20/0x40). BASIC cartridge ROMs (CE-159, CE-160, etc.).
2. **System ROM** (type 1, → C000H-FFFFH): Last 2 bytes form a reset vector ≥ C000H. The 16KB image is loaded at the END of ROM space so the vectors at FFF8H-FFFFH are correctly positioned. (The PC-1500 system ROM coincidentally starts with 0x55 — LH5801 code — but byte 4 = 0xFD, so it does not match the option-module pattern.)
3. **Peripheral ROM** (type 3, → 8000H-BFFFH): CE-150/CE-158 machine code ROMs. Anything starting with 0x55 that fails the option-module check, or any exactly-8KB ROM with no valid reset vector.

CE-158 raw dumps (starting with `01 42 43 4F 4D` = "BCOM", 0x1C-byte header) are stripped before detection. 16KB dumps with an empty first half and data in the upper 8KB are detected and routed correctly.

Detection priority: option module → empty-first-half split → reset vector (system ROM) → peripheral ROM fallback → default system ROM.

## Architecture — C++ Core

### LH5801 CPU (`lh5801.h/.cpp`)

**Registers:**
- `P` (16-bit): Program counter
- `S` (16-bit): Stack pointer (reset to 7BFFH, top of system RAM)
- `A` (8-bit): Accumulator
- `X`, `Y`, `U` (16-bit each): Data pointers / general purpose (each split into H/L bytes)
- `T` (8-bit): Status register — flags: C=0x01 (carry), IE=0x02 (interrupt enable), Z=0x04 (zero), V=0x08 (overflow), H=0x10 (half carry)
- `TM` (9-bit): Timer counter
- `PU_ff`, `PV_ff`, `DISP_ff`, `BF_ff`: Flip-flops

**Instruction set** (82 instructions, 9 formats from 1-byte to 5-byte):
- Arithmetic/logical: ADC, SBC, ADI, SBI, AND, ORA, EOR, ANI, ORI, EAI, INC, DEC, CPA, CPI, BIT, BII
- BCD: DCA, DCS
- Load/Store: LDA, LDI, STA, LDE, LIN, SDE, SIN, LDX, STX, PSH, POP, ATT, TTA
- Block transfer: TIN, CIN
- Rotate/shift: ROL, ROR, SHL, SHR, DRL, DRR, AEX
- Jump: JMP, BCH, BCS, BCR, BVS, BVR, BHS, BHR, BZS, BZR, LOP
- Subroutine: SJP, VEJ (28 vector entries), VMJ, VCS, VCR, VHS, VHR, VZS, VZR, VVS
- Return: RTN, RTI
- CPU control: NOP, HLT, OFF, SEC, REC, SDP, RDP, SPU, RPU, SPV, RPV, SIE, RIE, AM0, AM1, CDV, ATP, ITA

**LDA Z-flag**: All 14 LDA variants set the Z flag from the loaded value (LH5801 spec; conditional branches in the ROM depend on it).

**ITA instruction**: Reads the CPU input port (IN0-IN7) dynamically via `IOPort::readKeyInput()` (through the `LH5801::ioPort` pointer). The ROM's keyboard scan writes different PA/PB strobe values and executes ITA multiple times per cycle; the read must reflect the strobe state at the moment of execution.

**FD prefix**: Opcode 0xFD selects ME1 memory area access for the following instruction.

**S-register indexed opcodes (0x70-0x7F)**: Same indexed pattern as X (0x40-0x4F), Y (0x50-0x5F), U (0x60-0x6F): INC/DEC SH/SL (0x70/72/74/76), STA (S-)/(S+) (0x71/73), LDA (S+)/(S-) (0x75/77), LDA SH/SL,i (0x78/7A), ANI/ORI (S),i (0x79/7B), CPI SH/SL,i (0x7C/7E), BII (S),i (0x7D), ADI (S),i (0x7F). The ROM's timer ISR uses 0x7B at E23E.

**Branch encoding**: s-bit (bit 4) selects forward (s=0, `P += offset`) vs backward (s=1, `P -= offset`); offset is an unsigned byte.

**Interrupt vectors** (in ROM): Timer FFF8/FFF9 → E171H; MI FFFA/FFFB → E22CH; NMI FFFC/FFFD → E22BH (RTI); RESET FFFE/FFFF → E000H.

**Timer interrupt handling** (critical behaviors, in `triggerTimerIRQ()` / `step()`):
- `irqInhibit`: after SIE, ATT (if IE), or RTI (if IE), interrupts are blocked for 1 instruction. Prevents the timer firing between SIE and the following OFF, which would nest ISR entries and overflow the stack. Decremented at the start of each `step()`.
- **OFF-wake**: when the timer fires while the CPU is halted (OFF/HLT), it only clears the halted state and the IE flag — **no context push, no vectoring**. The ISR uses SIE+OFF as "sleep until next tick"; execution must resume at the instruction after OFF. Pushing context here leaks 9 bytes of stack per tick and corrupts system RAM. (The `ref/` source predates this fix even though `ref`'s docs describe it; the port applies it.)
- **Halted cycle accounting**: `step()` while halted advances `totalCycles` by 5. This is required because the 512 Hz timer is driven by `totalCycles` — if it froze during HLT/OFF the CPU could never be woken. (Also fixed relative to the `ref/` source.)
- Normal (running) interrupt: push T, PL, PH; clear IE; vector to E171H.

**Timer ISR flow** (ROM addresses): E171 entry → save A,X,Y,U to system RAM → process display/keyboard → SIE+OFF (sleep) → wake → BCH- loops → every ~257 ticks RTI at E22B returns to the BASIC interpreter.

### Memory Map (`memory.h/.cpp`)

**ME0 area** (main 64KB address space):

| Address Range | Size  | Contents                                      |
|---------------|-------|-----------------------------------------------|
| 0000H-3FFFH  | 16KB  | Option module (CE-159 ROM/RAM, CE-160)        |
| 4000H-47FFH  | 2KB   | Standard user RAM (HM6116)                    |
| 4800H-67FFH  | 8KB   | Optional expansion RAM (CE-151, CE-155)       |
| 6800H-75FFH  | —     | (Reserved / not used)                         |
| 7600H-76FFH  | 256B  | LCD display buffer — chips 1, 3               |
| 7700H-77FFH  | 256B  | LCD display buffer — chips 2, 4               |
| 7800H-7BFFH  | 1KB   | System RAM (stack, variables) (TC5514)        |
| 7C00H-7FFFH  | 1KB   | Mirror of system RAM (`addr & 0x03FF`)        |
| 8000H-BFFFH  | 16KB  | CE-150/CE-158 system program ROM              |
| C000H-FFFFH  | 16KB  | PC-1500 system ROM (SC61328F), not writable   |

Backing arrays: `m_optionRAM[0x4000]`, `m_userRAM[0x3600]` (4000-75FF), `m_displayBuf[0x200]`, `m_systemRAM[0x400]`, `m_peripheralROM[0x4000]`, `m_rom[0x4000]`.

**ME1 area** (selected by ME1 pin / FD prefix):

| Address Range | Contents                                  |
|---------------|-------------------------------------------|
| B000H-B00FH  | CE-150 I/O port (stub: reads 0x00)        |
| D000H-D00FH  | CE-158 I/O port (stub: reads 0x00)        |
| F000H-F00FH  | PC-1500 I/O port (LH5811, 16 registers)   |

Non-I/O ME1 addresses **fall through to ME0** (same physical memory) — required because FD-prefixed instructions are used by the ROM for display buffer and system RAM access too.

**Display initialization intercept**: the boot ROM writes 0x80 to 7880H (display mode flags) at CA7A, but bit 6 (display enable) is normally only set at CBF5 after a key press. `writeME0` forces bit 6 whenever bit 7 is written to 7880H, enabling the rendering pipeline (E8CA) during initial boot.

### I/O Port Controller (`ioport.h/.cpp`)

LH5811 with 16 registers at F000H-F00FH (per ASMIO.txt):

| Register | Address | Description |
|----------|---------|-------------|
| Port A   | F000H   | Key strobe output, columns 0-7 (PA0-PA7) |
| Port B   | F001H   | Key strobe columns 8-14 (PB0-PB6); ON key input on PB7 (read returns `portB & ~0x80` when ON pressed) |
| Port C   | F002H   | Timer control, buzzer |
| Port F   | F003H   | Control register |
| Div Reset| F004H   | Divider Reset (write-only, reads 0) |
| U Reg Out| F005H   | U register output / serial shift (write-only, reads 0) |
| Serial   | F006H   | Serial transfer (reads 0) |
| Load Div | F007H   | Load divider to register F (write-only, reads 0) |
| Port C2  | F008H   | Port C secondary (timer control, buzzer) |
| G Reg    | F009H   | G Register (bits 0-2 = interrupt timing interval) |
| MSK Reg  | F00AH   | MSK Register (interrupt mask) |
| IF Reg   | F00BH   | IF Register — **read-and-clear**; bit 0 = timer, bit 1 = serial/break |
| DDR A    | F00CH   | Port A data direction |
| DDR B    | F00DH   | Port B data direction |
| Port A rb| F00EH   | Port A data readback |
| Port B rb| F00FH   | Port B data readback |

`readKeyInput()`: active-low with pull-ups — result starts at 0xFF; for every PA bit driven low, AND-out `~keyMatrix[col]` (cols 0-7); for every PB bit driven low, same for cols 8-15. `setKeyState(col 0-15, row 0-7, pressed)` maintains the 16x8 matrix.

### LCD Decoding (`emulator.cpp copyFramebuffer`, from TRM page 98)

**Top 4 rows** (buffer offsets 0x00-0x4D = 7600H-764DH, 78 bytes):
- Low nybble (D0-D3): column = offset (left half, 0-77), bits = rows 0-3
- High nybble (D4-D7): column = 78 + offset (right half), bits = rows 0-3

**Bottom 3 rows** (offsets 0x100-0x14D = 7700H-774DH):
- Low nybble (D0-D2): column = offset, bits = rows 4-6 (D3 unused)
- High nybble (D4-D6): column = 78 + offset, bits = rows 4-6 (D7 unused)

**Indicators** at 764EH-764FH (offsets 0x4E/0x4F), exposed as `indicatorBits()` (low byte 764E, high byte 764F). The SC882G always renders the buffer regardless of the CPU DISP flip-flop (DISP_ff only gates the CPU driving the buffer).

## Architecture — SwiftUI App (`ui/Sources/`)

### EmulatorModel (ObservableObject)
- Owns the `PC1500Emulator.create()` singleton.
- 60 Hz `Timer` → `emu.tick()` → `copyFramebuffer` into a `[UInt8]` → builds a 156x7 RGBA `CGImage` (bg #A0B870, fg #203010 — classic green LCD) → publishes `frameImage` + `indicators`.
- 2 Hz `Timer` → status: IPS/KIPS/MIPS + effective MHz from instruction/cycle deltas; registers P,S,A,X,Y,U,T in hex; cycle count; "PAUSED" when paused.
- ROM scan (`scanROMDirectory`), `loadROM(entry)`, `browseForROM()` (NSOpenPanel), `reset()`, `togglePause()`.
- Host keyboard: an `NSEvent.addLocalMonitorForEvents(.keyDown/.keyUp)` monitor. Cmd-modified events pass through (menus). Mapped events are consumed (return nil); auto-repeat keyDowns are swallowed. Mapping (same as ref/ keyboard.cpp `mapHostKey`):
  - Letters: Q(5,0) W(5,1) E(5,2) R(5,3) T(5,4) Y(5,5) U(5,6) I(5,7) / O(3,0) P(3,1) A(3,2) S(3,3) D(3,4) F(3,5) G(3,6) H(3,7) / J(1,1) K(1,2) L(1,3) M(1,4) N(1,5) Z(1,6) X(1,7)
  - Digits: 0(0,0) 1(2,0) 2(2,1) 3(2,2) 4(4,0) 5(4,1) 6(4,2) 7(6,0) 8(6,1) 9(6,2)
  - Return/keypad-Enter→ENTER(0,6), Space→SPC(0,2), Delete→CL(8,5)
  - Arrows: ←(8,0) →(12,3) ↑(9,1) ↓(11,2); F1(1,5) F2(2,6) F3(3,7) F4(4,6) F5(5,7) F6(6,6)
  - (keycodes: 36/76 return, 51 delete, 123-126 arrows, 122/120/99/118/96/97 F1-F6)

### Views
- **ContentView**: VStack — ROM bar (Picker auto-loads on selection + Browse… + Reset + Pause/Resume), LCDView, "Execution Status" GroupBox (Speed/Regs/Mem rows, monospaced), KeyboardView, status message line. `.fixedSize()` + `windowResizability(.contentSize)`.
- **LCDView**: indicator labels (approximate bit mapping: 764E bits 0-7 = BUSY, SHIFT, KANA, SML, III, II, I, DEF; 764F bits 0,1,2,5,6 = DE, G, RAD, RUN, PRO) above the panel; the CGImage scaled 6x with `.interpolation(.none)`; a `PixelGrid` Shape overlay (1px lines every 6px, #90A860 at 31% alpha); dark gray bezel (#505050), padding = 3x scale.
- **KeyboardView**: absolute grid (cell 50x35, 4pt gap, 8 cols x 10 rows) of `KeyButton`s from the ported `keyDefs[]` table (label, matrix col/row, grid x/y/w/h) — identical codes to ref/ keyboard.cpp, including the 2-wide ENTER, SPC and SHIFT keys — plus a red **ON** key (gx7,gy5) that calls `setOnKey` instead of the matrix. Press/release via `DragGesture(minimumDistance: 0)` onChanged/onEnded.
- **PC1500App**: `@main`, `@StateObject` model injected via `environmentObject`, Emulation menu (Reset ⌘R, Pause/Resume ⌘P, Load ROM… ⌘L, Rescan).

## Key Bindings

| Mac Key       | PC-1500 Key  |
|---------------|--------------|
| A-Z           | A-Z          |
| 0-9           | 0-9          |
| Return        | ENTER        |
| Space         | SPC          |
| Delete        | CL           |
| Arrow keys    | Cursor keys  |
| F1-F6         | F1-F6        |
| ⌘R            | Reset        |
| ⌘P            | Pause/Resume |
| ⌘L            | Load ROM…    |

## Verification

`pc1500coretest` (built on any platform) boots `sys1500.rom` and verifies: CPU executing in ROM space (idle loop around E26C-E2AA), stable stack, timer ISR running, indicator bytes written (observed 764E=0x40, 764F=0x23 after ~1s emulated). Current known state (inherited from the reference implementation): the boot screen's character pixel data is not yet written to the display buffer by the ROM rendering path (E8CA/E315 checks) — indicators update but the 156x7 area stays blank until that emulation issue is resolved.

## Known Limitations

- LCD character rendering: see Verification above — pending emulation-accuracy work in the ROM display path (carried over from ref/).
- Timer interrupt timing is approximate (512 Hz derived from cycle counting).
- Second LH5811 at B000-B00F on ME1 (CE-150 printer port) not emulated (stub).
- No cassette tape (CMT), printer, or buzzer emulation.
- Indicator bit-to-label mapping in the UI is approximate.
- The on-screen keyboard layout is the simplified grid from the reference implementation; some matrix codes there are dubious (e.g. F1 and N share (1,5)).

## Design Decisions

- **Pure C++ core / Swift UI split**: the core has zero UI or platform dependencies (only `<cstdint> <cstring> <chrono> <fstream> <string> <vector>`), so it is testable headlessly on Linux and reusable.
- **SWIFT_IMMORTAL_REFERENCE** facade instead of value semantics: internal raw pointers make copying unsafe; the app needs exactly one emulator for its lifetime.
- **RTC sync inside the core** (`tick()`), not the UI: keeps Swift to a dumb 60 Hz caller; identical timing logic on every platform/frontend.
- **modulemap + static lib** rather than ObjC wrappers: one header (`emulator.h`) defines the entire interop surface.
- **CMake + Xcode generator**: required for Swift; presets keep `run_build.sh` to three lines.
- `ref/` kept intact as ground truth for behavior and for the ROM/manual assets.

## References

- Sharp PC-1500 Technical Reference Manual (`reference_manual/`) — LH5801/LH5811, instruction tables (pp. 54-62), memory map (pp. 93-96), display buffer (p. 98), key matrix (p. 109)
- System ROM ASM listings (`rom/ROM1500/ASM*.txt`), notably ASMIO.txt for the LH5811 register map
- Reference Qt implementation (`ref/src/`)
