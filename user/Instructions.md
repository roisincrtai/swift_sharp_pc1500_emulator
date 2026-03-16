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
