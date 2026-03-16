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

## Building

### Prerequisites

- Qt 5.15+ or Qt 6.x with Widgets module
- C++17 compiler (g++, clang++, MSVC)
- qmake (included with Qt)

### macOS

Install Qt via Homebrew, then build:

```bash
# Install Qt (if not already installed)
brew install qt

# Build the simulator
cd pc1500simulator
qmake pc1500simulator.pro
make -j$(sysctl -n hw.ncpu)

# Run (app bundle is in build/)
open build/pc1500simulator.app
# or
./build/pc1500simulator.app/Contents/MacOS/pc1500simulator
```

If you installed Qt 6 via Homebrew and `qmake` is not in PATH:
```bash
/opt/homebrew/bin/qmake pc1500simulator.pro   # Apple Silicon
# or
/usr/local/bin/qmake pc1500simulator.pro      # Intel Mac
```

### Linux (Ubuntu/Debian)

```bash
# Install Qt development libraries
sudo apt install qt6-base-dev build-essential
# or for Qt 5:
sudo apt install qtbase5-dev build-essential

# Build the simulator
cd pc1500simulator
qmake6 pc1500simulator.pro    # Qt 6
# or: qmake pc1500simulator.pro   # Qt 5
make -j$(nproc)

# Run
./build/pc1500simulator
```

### Linux (Fedora/RHEL)

```bash
# Install Qt development libraries
sudo dnf install qt6-qtbase-devel gcc-c++ make
# or for Qt 5:
sudo dnf install qt5-qtbase-devel gcc-c++ make

# Build
cd pc1500simulator
qmake6 pc1500simulator.pro
make -j$(nproc)

# Run
./build/pc1500simulator
```

### Linux (Arch Linux)

```bash
sudo pacman -S qt6-base base-devel
cd pc1500simulator
qmake6 pc1500simulator.pro
make -j$(nproc)
./build/pc1500simulator
```

### Windows (MSVC + Qt)

1. Install [Qt](https://www.qt.io/download-qt-installer) with MSVC kit
2. Open **Qt Creator** or use the **Qt Command Prompt**:

```cmd
cd pc1500simulator
qmake pc1500simulator.pro
nmake
rem or: mingw32-make (if using MinGW)

rem Run
build\pc1500simulator.exe
```

### Windows (MinGW + Qt)

```cmd
cd pc1500simulator
qmake pc1500simulator.pro -spec win32-g++
mingw32-make -j%NUMBER_OF_PROCESSORS%
build\pc1500simulator.exe
```

### Clean Build

```bash
make clean          # Removes object files AND build/pc1500simulator.app (macOS)
make distclean      # Also removes the Makefile (requires re-running qmake)
```

After modifying the `.pro` file, re-run qmake to regenerate the Makefile:
```bash
qmake pc1500simulator.pro
make -j$(nproc)
```

### Build Output

All build artifacts go into the `build/` directory:
- `build/pc1500simulator` (Linux) or `build/pc1500simulator.app` (macOS) or `build/pc1500simulator.exe` (Windows)
- `build/obj/` — object files
- `build/moc/` — Qt meta-object compiled files
- `build/rcc/` — Qt resource compiled files

## Running

```bash
./build/pc1500simulator      # Linux
open build/pc1500simulator.app  # macOS
build\pc1500simulator.exe    # Windows
```

The simulator will automatically scan the `rom/` directory (including subdirectories) for available ROM files. Select one from the dropdown and click **Load** to start emulation.

### Speed Control

The speed selector allows running the emulation at various multiples of the original 1.3 MHz clock speed: 1x, 2x, 5x, 10x, 25x, 50x, 100x. Default is 10x for faster boot and responsiveness. The effective MHz and actual measured IPS are shown in the Execution Status panel.

## ROM Directory Structure

```
pc1500simulator/
  rom/
    PC-1500.ROM                    # Main system ROM (16KB, loaded at C000H-FFFFH)
    CE-150.ROM                     # CE-150 printer ROM (8KB, loaded at A000H-BFFFH)
    LOGIC_jr_II/                   # HVAC calculation ROM module (4 x 17KB bank-switched)
      Logic_Jr_II_CE158_5805_Raw.bin
      Logic_Jr_II_CE158_5806_Raw.bin
      Logic_Jr_II_CE158_5809_Raw.bin
      Logic_Jr_II_CE158_580A_Raw.bin
    Pygmy_Rheem_Heat_Master/       # Pygmy Software HVAC ROM (8KB + CE-158 dump)
      Pygmy_Software_Rheem Heat Master_8K_RAW.bin
      Pygmy_Software_Rheem Heat Master_CE158_RAW.bin
    CE-158_Raw_Dump_Files/         # CE-158 RS232 module ROM hex dumps (reference only)
    ...                            # Any other .ROM/.bin/.dump files
```

The `rom/` directory is searched recursively in these locations (in order):
1. Next to the executable: `<exe_dir>/rom/`
2. One level up: `<exe_dir>/../rom/`
3. Two levels up: `<exe_dir>/../../rom/` (for macOS app bundles)
4. Current working directory: `<cwd>/rom/`

The ROM selector shows files with their relative paths from the rom/ directory. The main PC-1500.ROM (16KB) must contain valid reset vectors at FFFEH/FFFFH. Smaller ROM files are loaded at the end of the C000-FFFF address space so the reset vector is correctly positioned.

## Architecture

### Source Files

```
pc1500simulator.pro    # qmake project file (build output -> build/)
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

**Branch instruction encoding**: The s-bit (bit 4) determines forward (s=0, `P += offset`) vs backward (s=1, `P -= offset`), where offset is an unsigned byte.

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
| 7600H-76FFH  | 256B  | LCD display buffer — chips 1, 3               |
| 7700H-77FFH  | 256B  | LCD display buffer — chips 2, 4               |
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

The 156 x 7 dot matrix display uses four SC882G 4-bit display driver chips. The display buffer layout (from Technical Reference Manual page 98):

**Top 4 rows** (addresses 7600H-764DH, 78 bytes):
- Low nybble (D0-D3): columns 0-77 (left half), 4 bits per column = rows 0-3
- High nybble (D4-D7): columns 78-155 (right half), 4 bits per column = rows 0-3
- Chip 1 receives D0-D3 via V2 chip select
- Chip 3 receives D4-D7 via V2 chip select

**Bottom 3 rows** (addresses 7700H-774DH, 78 bytes):
- Low nybble (D0-D2): columns 0-77, 3 bits per column = rows 4-6 (D3 unused)
- High nybble (D4-D6): columns 78-155, 3 bits per column = rows 4-6 (D7 unused)
- Chip 2 receives D0-D3 via V3 chip select
- Chip 4 receives D4-D7 via V3 chip select

**Indicator symbols** at addresses 764EH-764FH control status indicators (DEF, RUN, PRO, SHIFT, BUSY, etc.).

The widget uses a QImage framebuffer (156x7 pixels) that is built from the display buffer each frame, then scaled to the display with FastTransformation for crisp pixel-perfect rendering. Grid lines are drawn between pixels at scale >= 4x for a realistic LCD look. The DISP flip-flop from the CPU is checked — if display is off, the LCD shows blank green. Configurable scale factor (default 6x) with classic green LCD colours (bg: #A0B870, fg: #203010).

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

Ties all components together with a 60Hz emulation timer. Each tick executes `BASE_CYCLES_PER_TICK * speedMultiplier` CPU cycles then refreshes the LCD. At 1x speed this is ~21,667 cycles per tick (1.3 MHz / 60). Keyboard input is polled once per tick (with additional polls every ~5000 cycles at high speed multipliers for responsiveness).

**ROM Selection Panel**: Built-in ROM selector that recursively scans `rom/` for `.ROM`, `.rom`, `.bin`, `.dump` files in all subdirectories. Users select from a dropdown (showing relative paths) and click "Load", or "Browse..." for a file dialog. Reset and Pause/Resume buttons are included.

**Speed Control**: Dropdown selector for speed multiplier (1x through 100x). Default is 10x for faster ROM boot. The actual effective MHz is shown in the status panel.

**Execution Status Panel**: Real-time display of:
- Instructions per second (IPS/KIPS/MIPS) and effective MHz
- CPU registers (P, S, A, X, Y, U, T) in hexadecimal
- Memory/ROM status and total cycle count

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

- Timer interrupt timing is approximate
- No cassette tape (CMT) emulation
- No CE-150 printer emulation
- No buzzer/sound emulation
- LCD display buffer mapping follows the nybble-split model from the Technical Reference Manual page 98; if the ROM writes to the buffer differently than expected, pixel positions may be off

## Design Decisions

- **Qt Widgets** chosen for cross-platform GUI with minimal dependencies
- **qmake** build system for simplicity and Qt integration
- **C++17** for smart pointers, structured bindings, and modern idioms
- **60Hz timer** drives emulation — simple and sufficient for this CPU speed
- **Modular design**: CPU, memory, I/O, LCD, keyboard are independent classes communicating through clean interfaces
- **Build output** goes to `build/` directory to keep the source tree clean

## References

- Sharp PC-1500 Technical Reference Manual (LH5801 / LH5811 documentation)
- LH5801 instruction set tables (pages 54-62 of the technical reference)
- PC-1500 memory map (pages 93-96 of the technical reference)
- LCD display buffer layout (page 98 "Memory map VI — Display buffer")
- Key matrix and key code chart (page 109 of the technical reference)
