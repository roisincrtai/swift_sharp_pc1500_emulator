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
      lh5801.h           # LH5801 CPU header
      memory.h           # Memory bus (de-Qt'd: const char* paths instead of QFile)
      ioport.h           # LH5811 I/O port controller (PockEmul-verified)
      emulator.h         # PC1500Emulator facade — the only header Swift imports
  src/
    lh5801.cpp           # CPU implementation (ref/ + extensive fixes, see below)
    memory.cpp           # Memory bus (QFile/QByteArray → std::ifstream/std::vector)
    ioport.cpp           # I/O ports (rewritten per PockEmul's LH5810)
    emulator.cpp         # Facade: wiring, RTC-synced tick, PD1990AC pulse, LCD decode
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
- Constants: `LCD_WIDTH=156`, `LCD_HEIGHT=7`, `CPU_CLOCK_MHZ=1.3`, `TIME_PULSE_HALF_PERIOD=10156`, `MAX_CYCLES_PER_TICK=65000`

The facade owns `Memory`, `IOPort`, `LH5801` by value, wires `Memory::setIOPort()` and `LH5801::ioPort` in its constructor.

## Emulation Timing

The CPU runs at the original 1.3 MHz clock speed, synchronized to the host's real-time clock inside `PC1500Emulator::tick()` (using `std::chrono::steady_clock`). The UI calls `tick()` at ~60 Hz; each call computes how many CPU cycles should have elapsed since the RTC base (`elapsed_µs × 1.3`) and executes exactly that many. A safety cap of 65,000 cycles per tick prevents UI freezes (the RTC base is rebased when hit, preventing perpetual catch-up). Resuming from pause also rebases the RTC to avoid a burst of catch-up cycles.

`runCycles(n)` runs a fixed number of emulated cycles regardless of the host clock (used by `tick()` and by the headless test).

**Interrupts** are generated inside the core, as on the hardware — there is no periodic interrupt injected from outside the CPU:
- **LH5801 timer** (vector FFFAH → E22CH): the 9-bit polynomial counter `TM`, stepped every 64 CPU cycles (ΦF = 1.3 MHz / 64). The ROM's idle loop does `LDI A,57 / AM0 / SIE / HLT`; 057H is 63 counts → a wake-up every ~3.1 ms (~320 Hz) to scan the keyboard. The handler writes `AM0 00` (stops the counter) and returns.
- **LH5811 INT → MI** (vector FFF8H → E171H): asserted while `IF & MSK & 3` is non-zero. On a bare PC-1500 nothing raises IF bit 0 (that is the expansion-module IRQ line).
- **ON key**: its rising edge latches IF bit 1 (the ROM polls it at E451H and acknowledges with `ANI #(F00B),i`, so IF reads are NOT destructive); its level is OPB bit 7. ON also restarts the CPU after `OFF`.
- **PD1990AC time pulse**: PB5 toggles at 64 Hz from the cycle counter; the ROM times the cursor blink from it.

## ROM Handling

**First start**: every ROM load is a full reset with empty RAM, so the ROM shows `NEW0? :CHECK`, exactly like a real PC-1500 after a full reset. Press **ON**, then type **NEW0** and **ENTER** to initialise memory; **MODE** toggles RUN/PRO. Until NEW0 is done, BASIC walks garbage program memory and ENTER appears to hang for several seconds.

The app recursively scans for `*.rom / *.bin / *.dump` (case-insensitive) in the first existing of: `<bundle>/Contents/Resources/rom`, `<bundle dir>/rom`, `<bundle dir>/../rom`, `<bundle dir>/../../rom`, `<cwd>/rom`. Selecting an entry in the picker auto-loads it; "Browse…" opens an NSOpenPanel. Loading performs a full reset (`Memory::clearAll()` zeros all RAM and display buffer; the ROM array is pre-filled with 0xFF to prevent stale data).

### ROM Auto-Detection (`Memory::loadAuto()`)

1. **Option module** (type 2, → 0000H-3FFFH): Byte 0 = 0x55 AND byte 4 is a valid ROM size code (0x04/0x08/0x10/0x20/0x40). BASIC cartridge ROMs (CE-159, CE-160, etc.).
2. **System ROM** (type 1, → C000H-FFFFH): Last 2 bytes form a reset vector ≥ C000H. The 16KB image is loaded at the END of ROM space so the vectors at FFF8H-FFFFH are correctly positioned. (The PC-1500 system ROM coincidentally starts with 0x55 — LH5801 code — but byte 4 = 0xFD, so it does not match the option-module pattern.)
3. **Peripheral ROM** (type 3, → 8000H-BFFFH): CE-158 machine code ROMs, i.e. anything starting with 0x55 that fails the option-module check.
4. **Unsupported** (type 4, nothing loaded): an exactly-8KB ROM with no 55H header and no reset vector, i.e. the CE-150 printer/cassette interface ROM (`CE-150.ROM`, `ce-150.rom`). It belongs at A000H-BFFFH and needs CE-150 hardware that is not emulated. It used to be loaded at 8000H and *stayed loaded* across later system-ROM loads and resets: the system ROM's expansion probe jumped into it and every boot crashed (PC in 8000-BFFF, stack inside the LCD buffer). A failed (0) or refused (4) load leaves the running machine untouched.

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

**Interrupt vectors** (TRM 2-3-1/2-3-2, confirmed by the ROM code): MI FFF8/FFF9 → E171H (LH5811 handler: reads F00B, polls expansion slots); timer FFFA/FFFB → E22CH (`AM0 00`, RTI); NMI FFFC/FFFD → E22BH (RTI); RESET FFFE/FFFF → E000H.

**Interrupt handling** (in `step()`):
- Timer: `clockTimer()` steps `TM` every 64 cycles: `TM' = (TM >> 1) | ((TM0 ^ TM4) << 8)` (matches the TRM "POLINOMINAL COUNTER" table, whose count number is the number of steps to 1FFH for a loaded value). Reaching 1FFH latches `timerIRQPending`; 000H is a lock-up state = stopped.
- Priority timer > MI. Entry: push T, PL, PH; clear IE; load P from the vector.
- `irqInhibit`: after SIE, ATT (if IE), or RTI (if IE) no interrupt is taken for 1 instruction, so `SIE; HLT` always reaches the HLT.
- **HLT**: stops until any interrupt request (timer or MI); it then vectors if IE is set, otherwise continues after HLT.
- **OFF**: stops the clock (timer included) until the ON key (`powerOn()`); execution resumes after OFF, which the ROM's power-off routine at E33FH expects (it then jumps back to the idle loop). The LCD is dark while off.

### Opcode corrections vs the reference implementation

The `ref/` CPU contained multiple fatal opcode bugs found by lockstep-comparing
against a PockEmul-derived oracle (see Verification) and diffing against the
MAME LH5801 core. All fixed in `core/`:

| Opcode(s) | Wrong (ref/) | Correct (MAME + PockEmul) |
|-----------|--------------|----------------------------|
| 0xC1/0xC3 | VCS/VCR (inverted) | VCR (C=0) / VCS (C=1) |
| 0xCD      | VVR (conditional)  | **VMJ — unconditional vector call** |
| 0xD8/0xDB | D8=ROL, DB illegal | D8 = VEJ, **0xDB = ROL** |
| 0xA8/0xB8/0xB0 | ADR X / SPV / RPV | **SPV / RPV** / illegal |
| 0xB1/0xB3 | SBI/ADI without carry | **SBC/ADC immediate (with carry)** |
| 0x41/0x43 | SIN decremented, SDE incremented | **SIN = store+increment, SDE = store+decrement** |
| 0x45/47/55/57/65/67 | LIN/LDE without Z | **LIN/LDE set Z from loaded value** |
| 0x30/32/34/36 | missing | SBC/ADC/LDA/CPA with implicit 0 |
| vector calls | left Z unchanged | **all vector ops clear Z afterwards** |
| FD C3..CF | bogus conditional vectors | illegal (vectors are main-page only) |
| FD DE (AM1) | TM bit-8 patch | **TM = A \| 0x100** |
| 0xD3/0xD7, FD D3/D7 (DRR/DRL) | wrong nibble shuffle | A' = M; M' = (A<<4)\|(M>>4) (DRR) / (M<<4)\|(A>>4) (DRL) |
| DCA/DCS | ad-hoc BCD | binary add (+0x66 for DCA) then DA adjust from C/H |
| ROL/ROR/SHL/SHR | H/V cleared | H/V computed per MAME/PockEmul |

### Memory Map (`memory.h/.cpp`)

**ME0 area** (main 64KB address space):

| Address Range | Size  | Contents                                      |
|---------------|-------|-----------------------------------------------|
| 0000H-3FFFH  | 16KB  | Option module (CE-159 ROM/RAM, CE-160)        |
| 4000H-47FFH  | 2KB   | Standard user RAM (HM6116)                    |
| 4800H-6FFFH  | 10KB  | Optional expansion RAM (CE-151, CE-155)       |
| 7000H-75FFH  | 1.5KB | **Mirror of the LCD display buffer** — addr → 7600H + (addr & 1FFH). The ROM's character renderer writes pixels through 74xxH! |
| 7600H-76FFH  | 256B  | LCD display buffer — chips 1, 3               |
| 7700H-77FFH  | 256B  | LCD display buffer — chips 2, 4               |
| 7800H-7BFFH  | 1KB   | System RAM (stack, variables) (TC5514)        |
| 7C00H-7FFFH  | 1KB   | Mirror of system RAM (`addr & 0x03FF`)        |
| 8000H-BFFFH  | 16KB  | CE-150/CE-158 system program ROM              |
| C000H-FFFFH  | 16KB  | PC-1500 system ROM (SC61328F), not writable   |

Backing arrays: `m_optionRAM[0x4000]`, `m_userRAM[0x3600]` (4000-6FFF used), `m_displayBuf[0x200]`, `m_systemRAM[0x400]`, `m_peripheralROM[0x4000]`, `m_rom[0x4000]`.

**ME1 area** (selected by ME1 pin / FD prefix):

| Address Range | Contents                                  |
|---------------|-------------------------------------------|
| F000H-F00FH  | PC-1500 I/O port (LH5811, 16 registers)   |
| everything else | open bus: reads FFH, writes ignored     |

ME1 is a **separate** I/O address space — RAM and ROM respond to ME0 only. (Instrumented runs show the ROM's only other ME1 accesses are the CE-150's LH5811 at B00A/B00B and #DE00/#DC00.) This matters: the MI handler reads #DE00 and, unless it gets FFH, scans every expansion slot for a 55H signature on every interrupt. An earlier version mirrored ME0 here, which returned ROM bytes and made BASIC run at half speed.

### I/O Port Controller (`ioport.h/.cpp`)

LH5811 register map at F000H-F00FH, verified against PockEmul's LH5810 implementation (NOT the layout assumed by ref/ — there are no data ports at F000H-F003H):

| Register | Address | Description |
|----------|---------|-------------|
| —        | F000-F003 | Unused (read 0) |
| RESET    | F004H   | Divider reset (write-only) |
| U        | F005H   | Serial shift register |
| L        | F006H   | Serial latch |
| F        | F007H   | Control register |
| OPC      | F008H   | Port C output (timer control, buzzer bit 6) |
| G        | F009H   | Clock divider select (bits 0-2), clock out enable (bit 4) |
| MSK      | F00AH   | Interrupt mask: bit0 = external IRQ, bit1 = PB7/ON |
| IF       | F00BH   | Interrupt flags: bit0 = timer/ext IRQ, bit1 = **ON key**, bit3 = serial TD. **Plain read** — the ROM acknowledges by clearing bits with `ANI #(F00B),i` |
| DDA      | F00CH   | Port A direction — **the ROM writes the keyboard strobe pattern here (KS = DDA)** |
| DDB      | F00DH   | Port B direction |
| OPA      | F00EH   | Port A output latch |
| OPB      | F00FH   | Port B: bit7 = **ON key input (1 = pressed)**, bit5 = PD1990AC time pulse, bit3 = export model (wired 1), bit4 = GND (0) |

**Keyboard**: 8 strobe columns (KS0-7 = DDA bits, ACTIVE HIGH) x 8 rows (IN0-7). `readKeyInput()` (the CPU ITA instruction) ORs the pressed-row bits of every strobed column and returns the result INVERTED (idle = 0xFF, pressed key reads 0). Matrix (col: rows 0-7):

```
col0: 2 5 8 H SHIFT Y N ↑        col4: + * / D F2 E C RCL
col1: . - OFF S F1 W X RSV       col5: = ← P F F3 R V SPACE
col2: 1 4 7 J F5 U M 0           col6: → MODE CL A DEF Q Z SML
col3: ) L O K F6 I ( ENTER       col7: 3 6 9 G F4 T B ↓
```

The ON key is not in the matrix: it drives PB7 (OPB bit 7) and its rising edge latches IF bit 1.

**PD1990AC time pulse**: the real-time-clock chip's TP output is wired to PB5; the ROM derives cursor-blink timing from it. The facade toggles it at ~64 Hz from the cycle counter (`(totalCycles / 10156) & 1`).

### LCD Decoding (`emulator.cpp copyFramebuffer`)

Verified against PockEmul's `Lcdc_pc1500`: each PAIR of consecutive buffer
bytes holds one 7-pixel COLUMN per nybble plane —
`column = nyb(buf[ind]) | nyb(buf[ind+1]) << 4`, bit b = row b. The screen
is four 39-column quarters:

| Buffer range | Nybble | Columns |
|--------------|--------|---------|
| 7600-764D | low  | 0-38    |
| 7700-774D | low  | 39-77   |
| 7600-764D | high | 78-116  |
| 7700-774D | high | 117-155 |

**Indicators** at 764EH/764FH, exposed as `indicatorBits()` (low byte 764E):
764E — bit0 BUSY, 1 SHIFT, 2 KANA, 3 SMALL, 4 III, 5 II, 6 I, 7 DEF;
764F — bit0 DE, 1 G, 2 RAD, 4 RESERVE, 5 PRO, 6 RUN.

### Boot behavior

Cold boot shows the memory-check prompt "NEW0? :CHECK" with a blinking
cursor. Press **ON** to dismiss it and reach the BASIC ">" prompt; typed
characters echo with an underline cursor, ENTER evaluates (results print
right-aligned).

## Architecture — SwiftUI App (`ui/Sources/`)

### EmulatorModel (ObservableObject)
- Owns the `PC1500Emulator.create()` singleton.
- 60 Hz `Timer` → `emu.tick()` → `copyFramebuffer` into a `[UInt8]` → builds a 156x7 RGBA `CGImage` (bg #A0B870, fg #203010 — classic green LCD) → publishes `frameImage` + `indicators`.
- 2 Hz `Timer` → status: IPS/KIPS/MIPS + effective MHz from instruction/cycle deltas; registers P,S,A,X,Y,U,T in hex; cycle count; "PAUSED" when paused.
- ROM scan (`scanROMDirectory`), `loadROM(entry)`, `browseForROM()` (NSOpenPanel), `reset()`, `togglePause()`.
- Host keyboard: an `NSEvent.addLocalMonitorForEvents(.keyDown/.keyUp)` monitor. Cmd-modified events pass through (menus). Mapped events are consumed (return nil); auto-repeat keyDowns are swallowed. Letters/digits/symbols map via `hostCharMap`, special keys via `hostKeyCodeMap` (Return/keypad-Enter→ENTER(3,7), Delete→CL(6,2), arrows ←(5,1) →(6,0) ↑(0,7) ↓(7,7), F1-F6) — all using the verified matrix in KeyboardView.swift.

### Views
- **ContentView**: VStack — ROM bar (Picker auto-loads on selection + Browse… + Reset + Pause/Resume), LCDView, "Execution Status" GroupBox (Speed/Regs/Mem rows, monospaced), KeyboardView, status message line. `.fixedSize()` + `windowResizability(.contentSize)`.
- **LCDView**: indicator labels (PockEmul-verified mapping; see LCD Decoding above) above the panel; the CGImage scaled 6x with `.interpolation(.none)`; a `PixelGrid` Shape overlay (1px lines every 6px, #90A860 at 31% alpha); dark gray bezel (#505050), padding = 3x scale.
- **KeyboardView**: absolute grid (cell 50x36, 4pt gap, 14 cols x 5 rows) of `KeyButton`s laid out like the physical PC-1500 (function/control/arrow row, QWERTY rows + numeric pad, modifier row with wide SPC/ENTER) using the verified matrix codes, plus a red **ON** key that calls `setOnKey`. Press/release via `DragGesture(minimumDistance: 0)` onChanged/onEnded.
- **PC1500App**: `@main`, `@StateObject` model injected via `environmentObject`, Emulation menu (Reset ⌘R, Pause/Resume ⌘P, Load ROM… ⌘L, Rescan).

## Key Bindings

| Mac Key       | PC-1500 Key  |
|---------------|--------------|
| A-Z           | A-Z          |
| 0-9           | 0-9          |
| Return        | ENTER        |
| Space         | SPC          |
| . - + * / = ( ) | same        |
| Delete        | CL           |
| Arrow keys    | Cursor keys  |
| F1-F6         | F1-F6        |
| ⌘R            | Reset        |
| ⌘P            | Pause/Resume |
| ⌘L            | Load ROM…    |

## Verification

Three layers were used while developing the core (all reproducible):

1. **Headless smoke test** (`pc1500coretest`, built on any platform): boots `sys1500.rom` for N emulated seconds and dumps the framebuffer as ASCII. A correct build renders the "NEW0? :CHECK" boot screen (~164 lit pixels) with indicator bytes 764E=40, 764F=23.
2. **Lockstep differential testing**: the CPU was run instruction-by-instruction against a reference LH5801 interpreter transcribed from PockEmul, on two identical machines, comparing P/S/A/X/Y/U/T/halted each step. Clean for 4M+ instructions through boot and interaction. (The oracle is a debugging tool, not part of the repository.)
3. **Cross-reference**: opcode semantics diffed against the MAME `lh5801` core; I/O, keyboard, LCD and memory-mirror behavior verified against PockEmul's `pc1500`/`lh5810`/`Lcdc_pc1500` sources.

**Verification program** (`user/verify.bas`, all unshifted keys, so it can be typed on the Mac keyboard): after ON / `NEW0` ⏎, enter the lines in PRO mode, press MODE (RUN), type `RUN` ⏎ → `385` (sum of squares 1..10); ⏎ → `2` (SQR 2*SQR 2). Verified both headlessly and in the app.

**Keyboard input pacing**: `setKey()` events are queued and applied on emulated time with a minimum 50 ms hold / 40 ms gap, because the ROM needs a key down for a few 3 ms scans and up for 8 scans, while host key-down/up pairs can arrive within one UI tick. The app releases host keys by keyCode (not characters), releases everything when the app loses focus, and treats injected key-downs (keyCode 0 with no key-up) as taps.

Interactive behavior verified headlessly: boot → "NEW0? :CHECK" → ON dismisses → ">" prompt → typed characters echo with blinking underline cursor → ENTER evaluates and prints results right-aligned.

## Known Limitations

- Expansion modules: option modules (0000-3FFF) and 55H-headed CE-158 ROMs (8000-) can be loaded, but no expansion I/O is emulated. The CE-150 interface ROM is refused (type 4), because its printer/cassette hardware is not emulated.
- PD1990AC real-time clock: only the PB5 time pulse is emulated (no date/time readout).
- Second LH5811 at B000-B00F on ME1 (CE-150 printer port) not emulated (stub).
- No cassette tape (CMT), printer, or buzzer emulation.
- SHIFT/SML handling relies on the emulated ROM (host Shift key is not mapped; use the on-screen SHIFT key).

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
- MAME `lh5801` CPU core and PockEmul `pc1500`/`lh5810`/`Lcdc_pc1500` (behavioral cross-references)
