# User Instructions & Intent History

## 2026-03-16: Initial Project Creation

**User Intent**: Build a Sharp PC-1500 pocket computer simulator using Qt and C++.

**Requirements stated**:
1. Use Qt framework with C++ implementation
2. Provide a qmake `.pro` file for compilation
3. Simulate the keyboard (8x8 matrix with PA strobe / IN input)
4. Simulate the LCD screen (156 x 7 dot matrix)

**Reference material**: PC-1500 Technical Reference Manual (LH5801/LH5811 documentation) uploaded as PDF.

**Key technical decisions**:
- LH5801 CPU emulation with full instruction set (82 instructions + FD prefix)
- Memory map faithful to the PC-1500 hardware (ME0 + ME1 areas)
- LH5811 I/O port controller for keyboard scanning
- Qt Widgets for LCD rendering and clickable keyboard
- 60Hz emulation timer (~21,667 cycles per tick at 1.3MHz)

**Deliverables created**:
- `pc1500simulator.pro` — qmake project file
- `src/lh5801.h/.cpp` — CPU emulation
- `src/memory.h/.cpp` — Memory bus
- `src/ioport.h/.cpp` — I/O port controller
- `src/lcd.h/.cpp` — LCD display widget
- `src/keyboard.h/.cpp` — Keyboard widget
- `src/mainwindow.h/.cpp` — Main window
- `src/main.cpp` — Entry point
- `Readme.md` — Full architecture documentation

## 2026-03-16: LCD Blank Screen Debugging

**User Report**: "The LCD shows nothing" after loading ROM.

**Root Cause Identified**: Extensive CPU opcode mapping errors in `lh5801.cpp` preventing the ROM from executing past the first few instructions:
- Reset vector loads P=E000, first instruction `FD BE` (RIE) works
- Second instruction `B5 00` (LDI A, 0x00) was hitting default NOP case because 0xB5 was wrongly mapped
- 20+ specific opcode bugs identified and fixed

**Key fixes in executeMain()**:
- STA RH/RL opcodes corrected (0x08/0x0A, 0x18/0x1A, 0x28/0x2A)
- LDI A at correct opcode 0xB5 (was wrongly at 0x85)
- BHR+ at 0x85 (was wrongly mapped to LDI A)
- LOP at 0x88 with correct borrow detection
- NOP at 0x38 added
- Branch s-bit: forward (0x81/0x83) vs backward (0x91/0x93) corrected
- ANI/ORI/BII/ADI indirect added
- Conditional vector calls (C1/C3/C5/C7/C9/CB/CF) added

**Key fixes in executeFD()**:
- LDX register transfers (0x08/0x18/0x28/0x48/0x58) now do register-to-register
- ATT fixed: T = A (was doing A = T)
- TTA added (was missing)
- STX added (was missing)

**User confirmed**: "the rom should be ok"

## 2026-03-16: Feature Requests and Deep Review

**User Requests**:
1. Build output into `build/` directory
2. `make clean` should also delete `build/pc1500simulator.app`
3. Make simulated LCD larger
4. Add execution status panel (IPS, memory status, registers)
5. Cross-platform compile instructions in Readme.md (Windows, macOS, Linux)
6. Ultra deep code review

**Changes Made**:

### LCD Rendering Fix
Rewrote `lcd.cpp` with correct nybble-split mapping from Technical Reference Manual page 98:
- Display buffer 7600H-764DH: top 4 rows, low nybble = left 78 columns, high nybble = right 78 columns
- Display buffer 7700H-774DH: bottom 3 rows, same nybble split
- Previous code treated each byte as one column (wrong); now correctly splits into two columns per byte
- Scale increased from 4x to 6x for larger display

### Build System
- `.pro` file updated: DESTDIR=build, OBJECTS_DIR=build/obj, MOC_DIR=build/moc
- QMAKE_CLEAN includes `-r build/pc1500simulator.app` on macOS
- User must re-run `qmake` after .pro changes to regenerate Makefile

### Execution Status Panel
Added to main window below LCD:
- Speed: IPS (instructions per second) and effective MHz
- Registers: P, S, A, X, Y, U, T in hex
- Memory: ROM status and total cycle count
- Updates at 2Hz via separate QTimer
- Shows "PAUSED" when emulation is paused

### Documentation
- Readme.md: Added platform-specific compile instructions for macOS (Homebrew), Ubuntu/Debian, Fedora, Arch Linux, Windows (MSVC + MinGW)
- Updated LCD section with correct nybble-split mapping documentation
- Updated build section with build/ output directory info

### Deep Review Results
Reviewed full lh5801.cpp against Technical Reference Manual pages 12-20, 54-65:
- Push/pop stack order: CORRECT (pushes low then high, pops high then low — LIFO)
- DCA BCD mask 0x1F0: CORRECT (captures high nybble + carry bit)
- DCS implementation: CORRECT (standard post-subtraction BCD adjustment)
- SBI carry parameter: CORRECT (true = no borrow for subtract immediate)
- FD prefix vector calls: Read from ME0 which is correct (vector table at FF00 is in ROM/ME0 space)
- No critical bugs found in the CPU emulation

## 2026-03-16: Speed Optimization & ROM Scanner Update

**User Reports**:
1. "i see on LCD" — LCD is now showing content (previous fixes worked)
2. "it might be just slow" — emulation is too slow at real-time 1.3MHz
3. "how can you make it faster?" — requested speed improvement
4. "the lcd seems not correct?" — LCD content doesn't look right

**Speed Optimizations**:
- Added speed multiplier selector (1x, 2x, 5x, 10x, 25x, 50x, 100x), default 10x
- Moved keyboard polling from per-instruction to once-per-tick (with periodic re-polls at high speeds every ~5000 cycles)
- LCD rendering switched from individual QPainter::fillRect calls to QImage framebuffer + scaled blit
- Grid lines drawn on LCD at scale >= 4x for realistic appearance

**LCD Rendering Changes**:
- Added DISP flip-flop check from CPU — blank LCD if DISP_ff is false
- QImage framebuffer (156x7) built from display buffer each frame
- Scaled with Qt::FastTransformation for crisp pixel-perfect rendering

**ROM Scanner Update**:
- Recursive scanning using QDirIterator::Subdirectories
- ROM selector shows relative paths from rom/ directory
- Identified subdirectory ROM contents:
  - LOGIC_jr_II/: HVAC calculation ROM module (4 x 17KB bank-switched EPROM dumps)
  - Pygmy_Rheem_Heat_Master/: Pygmy Software HVAC ROM (8KB + CE-158 raw dump)
  - CE-158_Raw_Dump_Files/: CE-158 RS232 module ROM hex dumps (reference only)

**Files Modified**:
- `src/mainwindow.h` — Added speed multiplier, speed combo, onSpeedChanged slot
- `src/mainwindow.cpp` — Speed selector UI, recursive ROM scanning, optimized emulation loop
- `src/lcd.h` — Added QImage framebuffer, CPU reference for DISP check
- `src/lcd.cpp` — QImage-based rendering, DISP flip-flop check, grid lines
- `Readme.md` — Updated with speed control, ROM subdirectory structure, rendering details

## 2026-03-16: RTC Timing, Auto-Load, Deep Bug Fix

**User Requests**:
1. "we don't need speed choice. we use baseline speed, synchronized by RTC, so original speed as PC1500."
2. "we don't need Load button, when we choose the rom, auto load, and also clear lcd."
3. "deep check. your implementation has bug."

**Changes Made**:

### RTC-Synchronized Timing
- Removed speed selector entirely (combo, label, slot, multiplier)
- CPU runs at exactly 1.3 MHz synchronized to QElapsedTimer (real-time clock)
- Each emulation tick calculates target cycles from elapsed wall-clock time
- Safety cap of 65,000 cycles per tick prevents UI freeze
- RTC base resets when emulation unpauses to avoid burst catch-up

### Auto-Load on ROM Selection
- Removed "Load" button from UI
- Connected `QComboBox::activated()` signal to auto-load (not `currentIndexChanged`)
- Using `activated()` so clicking already-selected item re-triggers load
- Full reset on load: `Memory::clearAll()` zeros all RAM and display buffer

### Deep Bug Audit — Bugs Found and Fixed

**1. System RAM mirroring (memory.cpp)**:
- Bug: `addr & 0x07FF` gives 2KB addressing
- Fix: `addr & 0x03FF` — real hardware has 1KB at 7800-7BFF mirrored at 7C00-7FFF

**2. ROM stale data (memory.cpp)**:
- Bug: Loading a smaller ROM after a larger one left old bytes in the ROM array
- Fix: `memset(m_rom, 0xFF, sizeof(m_rom))` before loading new ROM

**3. RAM array sizes (memory.h)**:
- Bug: `m_userRAM[0x8000]` (32KB) but only 4000-75FF = 0x3600 bytes needed
- Bug: `m_systemRAM[0x800]` (2KB) but only 1KB of real RAM
- Fix: Corrected to `m_userRAM[0x3600]` and `m_systemRAM[0x400]`

**4. ITA instruction caching (lh5801.cpp)**:
- Bug: `A = inputPort;` reads a cached value set once per tick
- Fix: `A = ioPort->readKeyInput();` dynamically reads current keyboard state based on active PA/PB strobe
- Required adding `IOPort *ioPort` public member to LH5801 class and `#include "ioport.h"`

**5. Keyboard matrix column overflow (ioport.h/.cpp)**:
- Bug: `m_keyMatrix[8]` only supports 8 columns, but special keys (arrows, CL, DEF, MODE, OFF, operators) use columns 8-15
- Bug: `setKeyState()` silently rejected col > 7
- Bug: `readKeyInput()` only checked PA0-PA7 for columns 0-7
- Fix: Expanded to `m_keyMatrix[16]`, `setKeyState` accepts col 0-15
- Fix: `readKeyInput()` now checks PB0-PB7 for columns 8-15 in addition to PA0-PA7 for columns 0-7

**6. DISP_ff blanking LCD (lcd.cpp)** — fixed in earlier iteration:
- Bug: Added DISP_ff check that blanked LCD since DISP_ff starts false on reset
- Fix: Removed the check — SC882G hardware always renders regardless of DISP_ff

**Files Modified**:
- `src/lh5801.h` — Added `IOPort *ioPort` public member, forward declaration for IOPort
- `src/lh5801.cpp` — ITA instruction reads dynamically via `ioPort->readKeyInput()`, added `#include "ioport.h"`
- `src/ioport.h` — Expanded `m_keyMatrix[16]`, updated comments
- `src/ioport.cpp` — `setKeyState` accepts col 0-15, `readKeyInput()` checks PA and PB
- `src/keyboard.h` — Updated comment about column range (0-15 via PA+PB)
- `src/memory.h` — Fixed array sizes, added `clearAll()`
- `src/memory.cpp` — Fixed mirroring, ROM clearing, clearAll implementation
- `src/mainwindow.h` — RTC timing fields, removed speed selector
- `src/mainwindow.cpp` — RTC-synced emulation loop, auto-load via activated(), full reset
- `src/lcd.cpp` — Removed DISP_ff check
- `Readme.md` — Updated all sections for RTC timing, 16-column keyboard, auto-load
- `user/Instructions.md` — This entry

## 2026-03-16: ROM Loading & Auto-Detection (Session 3)

**User Intent**: The ROM files in `rom/` are chip dumps with headers, not plain loadable images. The loader must understand dump formats (CE-158 BCOM header, option module header structure) and route ROMs to the correct address ranges. User also obtained actual ROM files: `sys1500.rom` (16KB system ROM) and `ce-150.rom` (8KB peripheral ROM) placed in `rom/pc1500/`.

**Changes made**:

1. **`isOptionModuleROM()` fix**: Previously only checked byte 0 == 0x55, which false-positived on CE-158 machine code and the system ROM itself. Now also verifies byte 4 is a valid ROM size code (0x04/0x08/0x10/0x20/0x40).

2. **`loadPeripheralROM()` implemented**: New method loads CE-150/CE-158 peripheral ROMs into 8000H-BFFFH address range. Strips CE-158 BCOM header if present. Previously declared in memory.h but not implemented.

3. **`loadAuto()` updated**: Now returns type 3 for peripheral ROMs. Detection priority:
   - Option module (0x55 + valid size code) → type 2, loads at 0000H-3FFFH
   - Empty-first-half 16KB dump with data in upper 8K → routes to option or peripheral
   - Valid reset vector ≥ C000H → type 1 system ROM, loads at C000H-FFFFH
   - 0x55 start but not option module → type 3 peripheral ROM
   - Exactly 8KB with no reset vector → type 3 peripheral ROM
   - Default fallback → type 1 system ROM

4. **`mainwindow.cpp` status messages**: Updated both `onBrowseROM()` and `onRomActivated()` to show "Peripheral ROM" type and CE-158 address range message for type 3 loads.

5. **ROM files verified**:
   - `sys1500.rom`: 16KB, starts with 0x55 (LH5801 code), byte 4=0xFD (not option module), reset vector=0xE000 → correctly detected as system ROM
   - `ce-150.rom`: 8KB, starts with 0xC0, no valid reset vector → correctly detected as peripheral ROM

**Files Modified**:
- `src/memory.cpp` — `isOptionModuleROM()` fix, `loadPeripheralROM()` implementation, `loadAuto()` type 3 path
- `src/mainwindow.cpp` — Status messages for type 3 peripheral ROM
- `Readme.md` — ROM directory structure and auto-detection documentation
- `user/Instructions.md` — This entry

## 2026-03-16: Deep LCD Debugging — Critical CPU Fixes (Sessions 4-6)

**User Request**: "deep audit think why the simulator loads the roms but not able to see on lcd"

**Root Cause Analysis**: The LCD was blank because three critical CPU emulation bugs prevented the timer ISR from executing correctly. The timer ISR is responsible for scanning the keyboard and writing display data to the LCD buffer. Without a working timer ISR, the display buffer stays empty.

### Bug 1: Missing S-register indexed opcodes (0x70-0x7F)

**Problem**: The ROM's timer ISR at E23E uses opcode 0x7B (ORI (S),i) to set flags in system RAM via the stack pointer. The entire 0x70-0x7F opcode range was missing from `executeMain()` — these follow the same pattern as X (0x40-0x4F), Y (0x50-0x5F), and U (0x60-0x6F) but applied to the S register.

**Fix**: Added all 16 S-register opcodes (0x70-0x7F) to `lh5801.cpp`:
- 0x70/0x72/0x74/0x76: INC/DEC SL/SH
- 0x71/0x73: STA (S-)/STA (S+)
- 0x75/0x77: LDA A,(S+)/LDA A,(S-)
- 0x78/0x7A: LDA SH,i / LDA SL,i
- 0x79/0x7B: ANI (S),i / ORI (S),i
- 0x7C/0x7E: CPI SH,i / CPI SL,i
- 0x7D: BII (S),i
- 0x7F: ADI (S),i

### Bug 2: No IRQ inhibit after SIE/ATT/RTI

**Problem**: The timer ISR uses the sequence `SIE; OFF` to re-enable interrupts and sleep until the next timer tick. Without an inhibit mechanism, the timer could fire between SIE and OFF, causing the ISR to re-enter itself recursively. This caused immediate stack overflow (9 bytes consumed per nested entry) and crashed the emulation within seconds.

**Fix**: Added `irqInhibit` member variable (int) to LH5801 class:
- Set to 1 after SIE (FD 0x81), RTI (0x8A if IE set), and ATT (FD 0xEC if IE set)
- Decremented at the start of each `step()` call
- `triggerTimerIRQ()` checks `irqInhibit > 0` and returns early if set
- This provides a 1-instruction window after SIE where the timer cannot fire, allowing the OFF instruction to execute first

### Bug 3: Incorrect OFF-wake timer behavior

**Problem**: When the timer fires while the CPU is halted (after OFF), the original implementation pushed a full interrupt context (T, PL, PH) onto the stack and vectored to the ISR — the same as a normal running interrupt. Since the ISR uses SIE+OFF as a "sleep until next tick" loop (via BCH- at E2AA), each wake pushed 9 extra bytes (3 for the interrupt + 6 for the ISR's register saves). This caused a stack leak of 9 bytes per tick, corrupting system RAM within seconds.

**Fix**: Modified `triggerTimerIRQ()` to handle halted state differently:
- **Halted (OFF/HLT)**: Just clear halted flag + clear IE flag, then return. No stack push, no vectoring. The CPU resumes at the instruction after OFF.
- **Running**: Normal interrupt behavior — push T/PL/PH, clear IE, vector to ISR at E171H.

This matches the real hardware behavior where OFF-wake simply resumes execution.

### Verification Approach

A standalone C boot tracer (`mini_trace.c`, ~730 lines) was written to trace the ROM's boot sequence instruction-by-instruction. This identified the exact ROM addresses where missing/broken opcodes were hit and confirmed the stack behavior. The tracer also found and fixed several additional opcode bugs in its own implementation (0xED was ADI instead of BII, 0xEF was EOR instead of ADI, etc.) — the C++ emulator already had these correct.

After all three fixes, the C tracer shows stable stack operation, RTI executing every ~257 timer ticks, and the BASIC interpreter running its command loop (VEJ CC at D826). Display indicator bytes (764E=0x41, 764F=0x43) are being written correctly.

**Files Modified**:
- `src/lh5801.h` — Added `int irqInhibit` member, `void triggerTimerIRQ()` declaration
- `src/lh5801.cpp` — Added 0x70-0x7F opcodes, irqInhibit mechanism in step()/SIE/RTI/ATT, OFF-wake behavior in triggerTimerIRQ()
- `Readme.md` — Added S-register opcodes, timer interrupt handling, ISR flow documentation
- `user/Instructions.md` — This entry

**Build Status**: Code compiles cleanly (verified with g++ syntax check). Full Qt build requires macOS (project uses qmake + Qt6). User needs to rebuild: `qmake pc1500simulator.pro && make -j$(sysctl -n hw.ncpu)`

**Pending after session 4-6**:
- Rebuild and test on macOS to verify LCD shows "READY" prompt
- If display still blank: investigate VEJ CC handler, potential need for second LH5811 at B000-B00F
- Keyboard layout redesign (requested in earlier session, not yet started)

## 2026-03-16: Deep LCD Debugging Part 2 — I/O Register Map & Display Init (Sessions 7-8)

**User Request**: Continued "deep audit think why the simulator loads the roms but not able to see on lcd"

**Root Cause Analysis (continued)**: Using the standalone boot tracer (`trace_emu.c`), the following critical issues were identified and fixed in the tracer, then propagated to the main emulator:

### Fix 1: LH5811 I/O Register Map (F008-F00F) — ioport.h/.cpp

**Problem**: The I/O port register map was wrong. F008-F00B were mapped as data direction registers (DDR A/B/C/F), but per ASMIO.txt the correct mapping is:
- F008 = Port C secondary (timer control, buzzer)
- F009 = G Register (interrupt timing interval)
- F00A = MSK Register (interrupt mask)
- F00B = IF Register (interrupt flags: bit 0 = timer, bit 1 = serial/break)
- F00C = Port A DDR
- F00D = Port B DDR
- F00E = Port A data readback
- F00F = Port B data readback

The ROM reads F00B (IF register) in the timer ISR to determine interrupt source, and in the idle loop at E451 to check for serial activity. With wrong mapping, the ISR and idle loop got garbage values.

**Fix**: Complete rewrite of IOPort register map. Added m_portC2, m_G, m_MSK, m_IF member variables. IF register has read-and-clear behavior. Added setIFBit()/clearIFBit()/getIF() public methods.

### Fix 2: Timer IF Register Bit Assignment — mainwindow.cpp

**Problem**: The timer interrupt was not setting any IF register bits. The ROM ISR at E17E reads F00B (IF register) and checks bit 0 for timer. The idle loop at E26C checks IF bit 1 — when bit 1 is set, it branches past keyboard scan AND display rendering. If both bits are set (as was happening in an intermediate fix in the tracer), the idle loop skips the display update path entirely.

**Fix**: Before calling triggerTimerIRQ(), the main emulation loop now calls `ioPort->setIFBit(0x01)` to set ONLY bit 0 (timer). Bit 1 (serial/break) must NOT be set by the timer.

### Fix 3: ME1 Fallthrough to ME0 — memory.cpp

**Problem**: ME1 reads/writes to non-I/O addresses (not F000-F00F, B000-B00F, D000-D00F) returned 0xFF instead of accessing the same physical memory as ME0. The ROM uses FD-prefixed instructions for display buffer and system RAM access, and these were all reading/writing 0xFF.

**Fix**: readME1() and writeME1() now fall through to readME0()/writeME0() for any address that's not an I/O port range.

### Fix 4: LDA Z-Flag — lh5801.cpp

**Problem**: None of the LDA instruction variants set the Z flag. The LH5801 specification requires LDA to set Z based on the loaded value. This affected conditional branches throughout the ROM that depend on Z after loading a value.

**Fix**: Added `setZFlag(A)` to all 14 LDA variants (main page: 0x04/0x14/0x24, 0x84/0x94/0xA4, 0x05/0x15/0x25, 0xA5; FD page: 0x05/0x15/0x25, 0xA5).

### Fix 5: Display Initialization (7880 bit 6) — memory.cpp

**Problem**: The boot ROM writes 0x80 to address 7880H (display mode flags) at CA7A during VMJ $44. Bit 6 of 7880H controls whether E8CA writes to the display buffer. CBF5 (ORI ($7880), $40) sets bit 6, but it's only reached after a user key press dismisses the initial screen. Without bit 6, E8CA takes a simplified path that processes characters but never writes pixel data to the display buffer.

**Fix**: Write intercept in Memory::writeME0(): when 7880H is written with bit 7 set, bit 6 is also forced. This enables the display rendering pipeline during initial boot without requiring a simulated key press.

### Display Rendering Pipeline (Reference)

The full display pipeline discovered through tracing:

1. Timer ISR (E171) fires at 512Hz → saves context → processes timer/keyboard
2. ISR returns to idle loop (E269-E2AA)
3. Idle loop checks F00B bit 1 at E451/E26C — if set, SKIPS display
4. If bit 1 clear → E26E (keyboard scan) → E2C4 (display rendering)
5. E2C4 checks 7B0E bit 0 (display update pending)
6. E303-E315 checks 787C bit 0 (display column rendering enable)
7. E8CA (VMJ $44 handler) checks 7880 bit 6 at E8E0/E8FA
8. Font table at FCA0+ (5 bytes per character from 0x20)
9. Character data written to display buffer at 7600-774D

### Verification

The standalone tracer (trace_emu.c) confirmed that with all fixes applied:
- IF register reads correctly at F00B (bit 0 only for timer)
- E2C4 render path IS reached (after IF bit fix)
- E8CA display refresh writes to display buffer (5 bytes at 7601-7609 = 0x40 each)
- Display indicator bytes 764E/764F get written

**Files Modified**:
- `src/ioport.h` — Added m_portC2, m_G, m_MSK, m_IF members; setIFBit/clearIFBit/getIF methods; corrected register map comments; removed m_ddrC and m_ddrF (not real registers)
- `src/ioport.cpp` — Complete rewrite of read()/write() with correct 16-register map; IF read-and-clear; updated constructor
- `src/memory.cpp` — ME1 fallthrough to ME0; 7880 bit 6 display init intercept; B000/D000 I/O stubs
- `src/mainwindow.cpp` — Timer sets IF bit 0 via ioPort->setIFBit(0x01) before triggerTimerIRQ()
- `src/lh5801.cpp` — LDA Z-flag for all 14 variants; removed debug trace code from step()
- `Readme.md` — Updated I/O register map table, ME1 fallthrough, display init, timer IF bit, LDA Z-flag
- `user/Instructions.md` — This entry

**Build Status**: Syntax-checked on Linux with g++ stubs. Full Qt build requires macOS: `qmake pc1500simulator.pro && make -j$(sysctl -n hw.ncpu)`

**Pending**:
- Rebuild and test on macOS to verify LCD display
- E315 check of 787C bit 0 may still block full character rendering (need to verify after rebuild)
- Keyboard layout redesign (requested in earlier session, not yet started)
- Comprehensive opcode audit (cycle counts, OFF behavior refinement)

## 2026-06-10: Rewrite as Swift + pure C++ (Swift/C++ interop, CMake)

**User Intent**: Re-implement the PC-1500 emulator using Apple's Swift + pure C++:
1. Swift is used ONLY for the UI; the emulator itself must be pure C++ (no Qt).
2. Swift/C++ interoperability through `.modulemap` files (no ObjC bridging).
3. CMake build system. The user copied CMake configurations from another
   project (SwiftISCSI) to be adapted for this project.
4. The previous Qt implementation lives in `ref/` and is the behavioral reference.
5. Mid-session: rename `app/` to `ui/`.

**Deliverables created**:
- `core/` — pure C++17 static library `pc1500core`:
  - `lh5801.h/.cpp`, `ioport.h/.cpp` ported verbatim from ref/
  - `memory.h/.cpp` de-Qt'd (QFile/QByteArray → std::ifstream/std::vector)
  - `emulator.h/.cpp` — new PC1500Emulator facade (SWIFT_IMMORTAL_REFERENCE):
    wiring, RTC-synced tick() at 1.3 MHz, 512 Hz timer IRQ (IF bit 0),
    LCD framebuffer decode, key matrix + ON key, register/status access
  - `include/module.modulemap` — exposes `module PC1500Core` to Swift
  - `test/coretest.cpp` — headless smoke test (ASCII LCD dump, PASS/FAIL)
- `ui/` — SwiftUI app (PC1500App, EmulatorModel, ContentView, LCDView,
  KeyboardView; Info.plist.in), built with -cxx-interoperability-mode=default,
  -parse-as-library, -I core/include; links pc1500core; ROMs from rom/
  copied into the bundle Resources at build time
- `CMakeLists.txt`, `core/CMakeLists.txt`, `ui/CMakeLists.txt`,
  `CMakePresets.json` (default/macos/macos-debug Xcode + linux core-test)
  adapted from the copied SwiftISCSI configuration; run_build.sh unchanged

**Two CPU fixes applied during porting** (ref/ source predated its own docs):
1. `triggerTimerIRQ()` OFF-wake: halted CPU is only woken (halted=false,
   IE cleared) with NO context push / vectoring — ref/ pushed context,
   which leaks 9 bytes of stack per 512 Hz tick.
2. `step()` while halted now advances totalCycles (+5); previously it froze,
   so the cycle-driven timer IRQ could never fire to wake the CPU → deadlock.

**Verification** (headless, Linux sandbox): core compiles cleanly; boots
sys1500.rom; CPU reaches the documented idle loop (E26C-E2AA), timer ISR
runs, stack stable, indicators written (764E=0x40, 764F=0x43→0x40/0x23 over
time); LCD pixel area still blank — same pending emulation-accuracy issue
(E8CA/E315 display path) carried over from the reference implementation.

**Pending**:
- Build/run the SwiftUI app on macOS (Xcode required; cannot be built in the
  Linux sandbox): `./run_build.sh`
- LCD character rendering emulation issue (inherited from ref/)

## 2026-06-10: Blank LCD — deep emulation debugging (post Swift+C++ rewrite)

**User Report**: "display has nothing." (after the Swift/C++ app built and ran)

**Method**: Headless instrumented builds of the C++ core; opcode diff against
the MAME lh5801 core; lockstep differential testing against a PockEmul-derived
oracle CPU (state compared every instruction; clean for 4M+ instructions when
done); I/O, keyboard, LCD and memory behavior verified against PockEmul's
pc1500/lh5810/Lcdc_pc1500 sources.

**Root causes found and fixed** (each independently fatal to boot/display):

1. CPU opcode bugs (lh5801.cpp): 0xC1/0xC3 vector-call conditions inverted;
   0xCD was conditional VVR instead of unconditional VMJ (BASIC's dispatcher);
   0xD8 mapped to ROL instead of VEJ and ROL missing at 0xDB; 0xA8/0xB8 were
   ADR-X/SPV instead of SPV/RPV; SBI/ADI A,i ignored carry; SIN/SDE
   post-inc/dec swapped (0x41/0x43 etc.); LIN/LDE didn't set Z; 0x30-0x36
   implicit-zero ops missing; vector calls didn't clear Z; bogus FD-page
   vector calls removed; AM1 fixed to TM=A|0x100; DRR/DRL nibble semantics;
   DCA/DCS rewritten as binary-add + DA adjustment; rotate/shift H/V flags.
2. Memory map (memory.cpp): 7000H-75FFH must MIRROR the LCD display buffer
   (addr → 7600H + (addr & 1FFH)) — the ROM's character renderer writes
   pixels through 74xxH. Previously these writes vanished into user RAM.
   Removed the bogus "7880 bit 6" write-intercept hack.
3. I/O controller (ioport.cpp, rewritten): correct LH5811 register layout
   (RESET/U/L/F/OPC/G/MSK/IF/DDA/DDB/OPA/OPB at F004-F00F; nothing at
   F000-F003). Keyboard strobe is the DDA register (F00C), ACTIVE HIGH,
   result inverted; 8x8 matrix with PockEmul-verified key codes (the ref/
   matrix table was wrong). IF register is a plain read (ROM clears bits
   via ANI) — the old read-and-clear destroyed the ON-key flag. OPB returns
   ON key on bit7 (1=pressed), export-model bit3, PD1990AC time pulse bit5.
4. Facade (emulator.cpp): ON key raises IF bit 1 while held; PD1990AC time
   pulse toggled at ~64 Hz from the cycle counter (cursor blink timing);
   LCD decode rewritten — byte PAIRS form 7-pixel columns, four 39-column
   quarters (7600lo/7700lo/7600hi/7700hi) per PockEmul's Lcdc_pc1500
   (the TRM-page-98 interpretation in ref/ was wrong).
5. UI: KeyboardView layout + EmulatorModel host key map redone with the
   correct matrix; LCDView indicator bits fixed (764E: BUSY SHIFT KANA SMALL
   III II I DEF; 764F: DE G RAD RESERVE PRO RUN).

**Result**: Boot renders "NEW0? :CHECK" with blinking cursor; ON dismisses to
the BASIC ">" prompt; typing echoes with cursor; ENTER evaluates (results
right-aligned). Verified headlessly; Readme.md updated throughout.

## 2026-11-28: "It doesn't run correctly" — interrupts, ME1, CE-150, NEW0

**User Report**: "fix this emulator. it doesn't run correctly"

**Findings** (headless scripted-keystroke harness + ROM disassembly + TRM):

1. **Crash on every boot after picking CE-150.ROM**: the 8 KB CE-150
   interface ROM was auto-detected as a "peripheral ROM", loaded at 8000H
   (real location A000H) and never cleared by later system-ROM loads or
   Reset. The boot's expansion probe jumped into it → CPU in 8000-BFFF,
   stack in the LCD buffer, striped/garbage LCD. Now refused (type 4) with a
   status message; failed/refused loads leave the running machine alone;
   loads and Reset also reset the LH5811 registers.
2. **ME1 mirrored ME0**: unmapped ME1 reads returned ME0 (ROM) bytes. The
   MI handler reads #DE00 and, unless FFH, scans all expansion slots every
   interrupt → BASIC ran at half speed. ME1 is now open bus (FFH) except
   the LH5811 at F000-F00F. Instrumented runs confirmed the ROM never uses
   ME1 for RAM/display.
3. **Wrong interrupt model**: a fake 512 Hz *maskable* interrupt (FFF8,
   IF bit 0) ran the peripheral ISR constantly; the README had timer/MI
   vectors swapped. Replaced with the LH5801's real 9-bit polynomial timer
   (TRM 2-3-1 table: TM' = TM>>1 | (TM0^TM4)<<8, one step per 64 cycles,
   IRQ at 1FFH, vector FFFA) and MI = LH5811 IF&MSK (vector FFF8). ROM
   idles with AM0 57H = 63 counts ≈ 3.1 ms wake-ups. HLT wakes on any
   request; OFF sleeps until ON (LCD dark), resuming at the ROM's E33F
   power-off routine. ON is edge-triggered into IF bit 1.
4. **NEW0 required**: RAM is empty after every load (as after a real full
   reset), so "NEW0? :CHECK" must be answered with ON, NEW0, ENTER; before
   that BASIC walks garbage program memory and ENTER seems to hang. The
   status bar now says so.
5. **Host keys lost / stuck in the app**: key-down/up pairs arriving
   within one 60 Hz tick were never seen by the ROM, and key-ups were
   resolved by characters (empty for injected input) so a key stayed down
   and blocked all further input. The core now queues key events on
   emulated time (50 ms hold / 40 ms gap); the app releases by keyCode,
   on focus loss, and treats keyCode-0 injected key-downs as taps.
6. run_build.sh was not executable. The ROM picker no longer shows a
   refused ROM as selected.

**Verification program**: `user/verify.bas` (sum of squares 1..10 → 385,
SQR 2*SQR 2 → 2), typed on the Mac keyboard into the rebuilt app and run.

**Result**: empty FOR loop ×300: 11.3 s → 3.65 s emulated; arithmetic
(7, 3.5, SQR 2), program entry/RUN, BREAK via ON ("BREAK IN 20"), OFF→ON,
faster typing (40 ms/key vs 60 ms) all verified headlessly; app rebuilt.
