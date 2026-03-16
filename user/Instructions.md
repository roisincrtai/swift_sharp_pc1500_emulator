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
