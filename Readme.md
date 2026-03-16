# PC-1500 Simulator

A Sharp PC-1500 pocket computer simulator written in Qt/C++.

## Overview

The Sharp PC-1500 (1982) is an 8-bit pocket computer featuring:
- **CPU**: Sharp LH5801 CMOS 8-bit microprocessor at 1.3 MHz (2.6 MHz crystal / 2)
- **ROM**: 16KB system ROM (SC61328F) at C000H-FFFFH
- **RAM**: 3.5KB — 2KB user RAM (4000H-47FFH) + 1.5KB system RAM (7800H-7BFFH)
- **LCD**: 156 x 7 dot matrix (LF8082GE), using four SC882G 4-bit display driver chips
- **I/O**: LH5811 I/O port controller for keyboard scanning, cassette tape, buzzer
- **Keyboard**: 62-key QWERTY layout with 8x8 matrix (PA0-PA7 strobe, IN0-IN7 input)

## Architecture

### Source Files

```
pc1500simulator.pro    # qmake project file
src/
  main.cpp             # Application entry point
  mainwindow.h/.cpp    # Main window: ties CPU, LCD, keyboard together
  lh5801.h/.cpp        # LH5801 CPU emulation (full instruction set)
  memory.h/.cpp        # Memory bus: ROM, RAM, display buffer, I/O routing
  ioport.h/.cpp        # LH5811 I/O port controller (keyboard matrix, ports)
  lcd.h/.cpp           # LCD display widget (156x7 dot rendering)
  keyboard.h/.cpp      # Keyboard widget (clickable + host key mapping)
```

### LH5801 CPU (`lh5801.h/.cpp`)

The CPU emulates all registers and the full instruction set:

**Registers:**
- `P` (16-bit): Program counter
- `S` (16-bit): Stack pointer
- `A` (8-bit): Accumulator
- `X`, `Y`, `U` (16-bit each): Data pointers / general purpose (each split into H/L bytes)
- `T` (8-bit): Status register — flags: C (carry), IE (interrupt enable), Z (zero), V (overflow), H (half carry)
- `TM` (9-bit): Timer counter
- `PU`, `PV`, `DISP`: Flip-flops (general purpose, LCD on/off)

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

**FD prefix**: Opcode 0xFD selects ME1 memory area access for the following instruction.

**Interrupt vectors** (in ROM at FFF8H-FFFFH):
- MI (maskable): FFF8H/FFF9H
- Timer: FFFAH/FFFBH
- NMI: FFFCH/FFFDH
- RESET: FFFEH/FFFFH

### Memory Map (`memory.h/.cpp`)

**ME0 area** (main memory, 64KB address space):

| Address Range | Size  | Contents                                      |
|---------------|-------|-----------------------------------------------|
| 0000H-3FFFH  | 16KB  | Option module (CE-159 ROM/RAM, CE-160)        |
| 4000H-47FFH  | 2KB   | Standard user RAM (HM6116)                    |
| 4800H-67FFH  | 8KB   | Optional expansion RAM (CE-151, CE-155)       |
| 6800H-6FFFH  | 2KB   | (Reserved / not used)                         |
| 7000H-75FFH  | 1.5KB | (Reserved / not used)                         |
| 7600H-76FFH  | 256B  | LCD display buffer — chips 1, 3 (left half)   |
| 7700H-77FFH  | 256B  | LCD display buffer — chips 2, 4 (right half)  |
| 7800H-7BFFH  | 1KB   | System RAM (stack, variables) (TC5514)        |
| 7C00H-7FFFH  | 1KB   | (Mirror of system RAM)                        |
| 8000H-BFFFH  | 16KB  | CE-150/CE-158 system program ROM              |
| C000H-FFFFH  | 16KB  | PC-1500 system ROM (SC61328F)                 |

**ME1 area** (I/O ports, selected by ME1 pin / FD prefix):

| Address Range | Contents                                  |
|---------------|-------------------------------------------|
| B000H-B0FFH  | CE-150 I/O port (16B)                     |
| D000H-D00FH  | CE-158 I/O port (16B)                     |
| F000H-F00FH  | PC-1500 I/O port (LH5811, 4 registers)   |

**Chip select** uses TC40H139F and TC40H138F decoders, driven by address lines AD8-AD15, BFO, and DME0.

### LCD Display (`lcd.h/.cpp`)

The 156 x 7 dot matrix display uses four SC882G chips (4-bit each, paired for 8-bit bus compatibility):
- Chips 1 & 3: mapped at 7600H-76FFH, drive rows 0-3
- Chips 2 & 4: mapped at 7700H-77FFH, drive rows 4-6

Each byte at address `7600H + col` holds the column pixel data:
- Bits 0-3: pixel rows 0-3 (chip 1/3)
- At `7700H + col`, bits 0-2: pixel rows 4-6 (chip 2/4)

The widget renders at a configurable scale factor (default 4x) with classic green LCD colours.

### Keyboard (`keyboard.h/.cpp`)

The PC-1500 keyboard is an 8-column x 8-row matrix:
- **Columns** (PA0-PA7): Output strobe from LH5811 port A
- **Rows** (IN0-IN7): Input read via CPU input port

The firmware scans one column at a time by driving PA low, then reading IN0-IN7. The ON key bypasses the matrix and is wired directly to PB7.

The widget provides:
1. Clickable on-screen buttons matching the PC-1500 layout
2. Host keyboard mapping (QWERTY, number keys, function keys, arrows)

### I/O Port Controller (`ioport.h/.cpp`)

Emulates the LH5811 peripheral controller with 4 registers:
- **Port A** (F000H): Key strobe output (PA0-PA7)
- **Port B** (F001H): Miscellaneous I/O (PB7 = ON key input, PB2 = CMT input)
- **Port C** (F002H): Timer control, buzzer
- **Port F** (F003H): Control register

### Main Window (`mainwindow.h/.cpp`)

Ties all components together with a 60Hz emulation timer. Each tick executes ~21,667 CPU cycles (1.3 MHz / 60) then refreshes the LCD.

**ROM Selection Panel**: The main window includes a built-in ROM selector that scans the `rom/` directory for `.ROM`, `.rom`, `.bin`, and `.dump` files. Users can select from a dropdown and click "Load", or use "Browse..." for a file dialog. The panel also has Reset and Pause/Resume buttons.

The `rom/` directory is searched in these locations (in order):
1. Next to the executable: `<exe_dir>/rom/`
2. One level up: `<exe_dir>/../rom/`
3. Current working directory: `<cwd>/rom/`

## Building

### Prerequisites
- Qt 5.15+ or Qt 6.x with Widgets module
- C++17 compiler (g++, clang++, MSVC)

### Build Steps
```bash
# Using qmake (Qt 5)
qmake pc1500simulator.pro
make

# Using qmake6 (Qt 6)
qmake6 pc1500simulator.pro
make

# Alternatively with CMake-style Qt6
mkdir build && cd build
qmake ../pc1500simulator.pro
make -j$(nproc)
```

### Running
```bash
./pc1500simulator
```

The simulator will automatically scan the `rom/` directory for available ROM files. Select one from the dropdown and click **Load** to start emulation.

## ROM Directory Structure

```
pc1500simulator/
  rom/
    PC-1500.ROM     # Main system ROM (16KB, loaded at C000H-FFFFH)
    CE-150.ROM      # CE-150 printer ROM (8KB, loaded at A000H-BFFFH)
    ...             # Any other .ROM/.bin/.dump files
```

The ROM files must contain valid reset vectors at FFFEH/FFFFH.

## Key Bindings

| PC Key       | PC-1500 Key  |
|--------------|-------------|
| A-Z          | A-Z         |
| 0-9          | 0-9         |
| Enter        | ENTER       |
| Space        | SPC         |
| Backspace    | CL          |
| Arrow keys   | Cursor keys |
| F1-F6        | F1-F6       |
| Ctrl+R       | Reset       |
| Ctrl+P       | Pause       |

## Known Limitations

- CPU instruction set is partially implemented (core instructions working, some edge cases TBD)
- Timer interrupt timing is approximate
- No cassette tape (CMT) emulation
- No CE-150 printer emulation
- No buzzer/sound emulation
- Display buffer mapping may need adjustment for specific ROM versions

## Design Decisions

- **Qt Widgets** chosen for cross-platform GUI with minimal dependencies
- **qmake** build system for simplicity and Qt integration
- **C++17** for smart pointers, structured bindings, and modern idioms
- **60Hz timer** drives emulation — simple and sufficient for this CPU speed
- **Modular design**: CPU, memory, I/O, LCD, keyboard are independent classes communicating through clean interfaces

## References

- Sharp PC-1500 Technical Reference Manual (LH5801 / LH5811 documentation)
- LH5801 instruction set tables (pages 54-62 of the technical reference)
- PC-1500 memory map (pages 93-96 of the technical reference)
- Key matrix and key code chart (page 109 of the technical reference)
