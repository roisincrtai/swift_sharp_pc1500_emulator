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
