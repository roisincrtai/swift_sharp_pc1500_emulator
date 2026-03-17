# PC-1500 Simulator

A Sharp PC-1500 pocket computer simulator written in Qt/C++.

## Overview

The Sharp PC-1500 (1982) is an 8-bit pocket computer featuring:
- **CPU**: Sharp LH5801 CMOS 8-bit microprocessor at 1.3 MHz (2.6 MHz crystal / 2)
- **ROM**: 16KB system ROM (SC61328F) at C000H-FFFFH
- **RAM**: 3.5KB — 2KB user RAM (4000H-47FFH) + 1.5KB system RAM (7800H-7BFFH)
- **LCD**: 156 x 7 dot matrix (LF8082GE), using four SC882G 4-bit display driver chips
- **I/O**: LH5811 I/O port controller for keyboard scanning, cassette tape, buzzer
- **Keyboard**: 62-key QWERTY layout with 16-column x 8-row matrix (PA0-PA7 + PB0-PB7 strobe, IN0-IN7 input)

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

The simulator will automatically scan the `rom/` directory (including subdirectories) for available ROM files. Select one from the dropdown to auto-load and start emulation, or use "Browse..." for a file dialog.

### Emulation Timing

The CPU runs at the original 1.3 MHz clock speed, synchronized to the host's real-time clock (RTC). The emulation timer fires at ~60Hz; each tick calculates how many CPU cycles should have elapsed based on wall-clock time and executes exactly that many. A safety cap of 65,000 cycles per tick prevents UI freezes. The effective MHz and actual measured IPS are shown in the Execution Status panel.

## ROM Directory Structure

```
pc1500simulator/
  rom/
    pc1500/
      sys1500.rom                  # PC-1500 system ROM (16KB, C000H-FFFFH)
      ce-150.rom                   # CE-150/CE-158 peripheral ROM (8KB, 8000H-9FFFH)
    ...                            # Any other .ROM/.bin/.dump files
```

The `rom/` directory is searched recursively in these locations (in order):
1. Next to the executable: `<exe_dir>/rom/`
2. One level up: `<exe_dir>/../rom/`
3. Two levels up: `<exe_dir>/../../rom/` (for macOS app bundles)
4. Current working directory: `<cwd>/rom/`

The ROM selector shows files with their relative paths from the rom/ directory.

### ROM Auto-Detection (`loadAuto()`)

The loader automatically detects ROM type and routes to the correct address range:

1. **Option module** (type 2, → 0000H-3FFFH): Byte 0 = 0x55 AND byte 4 is a valid ROM size code (0x04/0x08/0x10/0x20/0x40). These are BASIC cartridge ROMs (CE-159, CE-160, etc.).
2. **System ROM** (type 1, → C000H-FFFFH): Last 2 bytes form a reset vector ≥ C000H. The 16KB image is loaded at the end of ROM space so interrupt/reset vectors at FFF8H-FFFFH are correctly positioned. The PC-1500 system ROM coincidentally starts with 0x55 (LH5801 code), but byte 4 = 0xFD, so it does not match the option module pattern.
3. **Peripheral ROM** (type 3, → 8000H-BFFFH): CE-150 or CE-158 machine code ROMs. Detected as anything that starts with 0x55 but fails the option module check, or any exactly-8KB ROM with no valid reset vector.

CE-158 raw dumps (starting with `01 42 43 4F 4D` = "BCOM" header, 0x1C bytes) are automatically stripped before detection. 16KB dumps with an empty first half and data in the upper 8KB are detected and handled correctly.

Detection priority: option module → empty-first-half split → reset vector (system ROM) → peripheral ROM fallback → default system ROM.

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

**LDA Z-flag**: All LDA variants (register, indirect, ME1) set the Z flag based on the loaded value. This is required by the LH5801 specification and affects conditional branches throughout the ROM.

**ITA instruction**: Reads the CPU input port (IN0-IN7) dynamically via `IOPort::readKeyInput()`. The ROM's keyboard scanning routine writes different PA/PB strobe values and executes ITA multiple times per scan cycle; the read must reflect the current strobe state at the moment of execution, not a cached value.

**FD prefix**: Opcode 0xFD selects ME1 memory area access for the following instruction.

**S-register indexed opcodes (0x70-0x7F)**: The S register supports the same indexed operation pattern as X (0x40-0x4F), Y (0x50-0x5F), and U (0x60-0x6F). These include INC/DEC SH/SL, STA/LDA with S post-increment/decrement, LDA SH/SL immediate, ANI/ORI/BII/ADI (S) immediate, and CPI SH/SL immediate. The ROM's timer ISR uses 0x7B (ORI (S),i) at address E23E.

**Branch instruction encoding**: The s-bit (bit 4) determines forward (s=0, `P += offset`) vs backward (s=1, `P -= offset`), where offset is an unsigned byte.

**Interrupt vectors** (in ROM at FFF8H-FFFFH):
- Timer: FFF8H/FFF9H → E171H (timer ISR entry)
- MI (maskable): FFFAH/FFFBH → E22CH
- NMI: FFFCH/FFFDH → E22BH (RTI)
- RESET: FFFEH/FFFFH → E000H

**Timer interrupt handling**:
- The timer fires at 512Hz (every ~2539 CPU cycles at 1.3 MHz)
- Before vectoring to the ISR, the timer sets IF register (F00BH) bit 0 via `IOPort::setIFBit(0x01)`. The ROM ISR reads F00BH to determine the interrupt source. Setting bit 1 (serial/break) instead of or in addition to bit 0 causes the idle loop at E26C to skip keyboard scan AND display rendering via a BZR branch.
- `irqInhibit` mechanism: After SIE, ATT, or RTI instructions, interrupts are blocked for 1 instruction to prevent the timer from firing between SIE and the immediately following OFF instruction, which would cause stack overflow via nested ISR entry
- OFF-wake behavior: When the timer fires while the CPU is halted (OFF/HLT), it just wakes the CPU (clears halted state and IE flag) without pushing context or vectoring to the ISR. This is critical because the ISR uses SIE+OFF as a "sleep until next tick" mechanism — wake must resume execution at the instruction after OFF, not re-enter the ISR
- Normal interrupt (CPU running): Pushes T, PL, PH onto stack, clears IE, and vectors to the ISR entry point at E171H

**Timer ISR flow** (ROM addresses): E171 entry → save A,X,Y,U to system RAM → process display/keyboard scan → SIE+OFF (sleep until next tick) → wake → BCH- loops back → every ~257 ticks, RTI at E22B returns to BASIC interpreter code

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
| F000H-F00FH  | PC-1500 I/O port (LH5811, 16 registers)  |

Non-I/O ME1 addresses fall through to ME0 (same physical memory). This is required because FD-prefixed instructions (ME1 access) are used by the ROM for display buffer and system RAM access as well as I/O.

**Chip select** uses TC40H139F and TC40H138F decoders, driven by address lines AD8-AD15, BFO, and DME0.

**Display initialization**: The boot ROM writes 0x80 to system RAM address 7880H (display mode flags) at CA7A. Bit 7 indicates boot-up, but bit 6 (display enable) is only set at CBF5 after the user presses a key to dismiss the initial screen. The emulator forces bit 6 when bit 7 is written to 7880H, enabling the display rendering pipeline (E8CA) to write to the display buffer during initial boot. Without this, E8CA checks 7880H bit 6 at E8E0 and takes a simplified path that processes characters but never writes pixel data.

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

The widget uses a QImage framebuffer (156x7 pixels) that is built from the display buffer each frame, then scaled to the display with FastTransformation for crisp pixel-perfect rendering. Grid lines are drawn between pixels at scale >= 4x for a realistic LCD look. The LCD controller (SC882G) always renders the display buffer regardless of the CPU's DISP flip-flop; the DISP_ff only controls whether the CPU drives the display buffer, not whether the hardware shows it. Configurable scale factor (default 6x) with classic green LCD colours (bg: #A0B870, fg: #203010).

### Keyboard (`keyboard.h/.cpp`)

The PC-1500 keyboard uses a 16-column x 8-row matrix:
- **Columns 0-7** (PA0-PA7): Output strobe from LH5811 port A (main keys: numbers, QWERTY letters, ENTER, SPC)
- **Columns 8-15** (PB0-PB7): Output strobe from LH5811 port B (special keys: arrows, CL, DEF, MODE, OFF, operators)
- **Rows** (IN0-IN7): Input read via CPU ITA instruction

The firmware scans columns by driving PA/PB lines low one at a time, then reading IN0-IN7 via ITA. The ON key is wired separately and readable via Port B register.

The widget provides:
1. Clickable on-screen buttons matching the PC-1500 layout
2. Host keyboard mapping (QWERTY, number keys, function keys, arrows)

### I/O Port Controller (`ioport.h/.cpp`)

Emulates the LH5811 peripheral controller with 16 registers at F000H-F00FH (per ASMIO.txt):

| Register | Address | Description |
|----------|---------|-------------|
| Port A   | F000H   | Key strobe output for columns 0-7 (PA0-PA7) |
| Port B   | F001H   | Key strobe output for columns 8-14 (PB0-PB6), ON key input (PB7) |
| Port C   | F002H   | Timer control, buzzer |
| Port F   | F003H   | Control register |
| Div Reset| F004H   | Divider Reset (write-only) |
| U Reg Out| F005H   | U register output / serial shift (write-only) |
| Serial   | F006H   | Serial transfer |
| Load Div | F007H   | Load divider to register F (write-only) |
| Port C2  | F008H   | Port C secondary (timer control, buzzer) |
| G Reg    | F009H   | G Register (bits 0-2 define interrupt timing interval) |
| MSK Reg  | F00AH   | MSK Register (interrupt mask, default 0x0A) |
| IF Reg   | F00BH   | IF Register (interrupt flags: bit 0 = timer, bit 1 = serial/break) |
| DDR A    | F00CH   | Port A data direction register |
| DDR B    | F00DH   | Port B data direction register |
| Port A rb| F00EH   | Port A data readback |
| Port B rb| F00FH   | Port B data readback |

The IF register (F00BH) is read-and-clear: reading returns the current value and resets it to 0. The timer interrupt sets only bit 0; bit 1 is for serial/break interrupts. This distinction is critical because the ROM's idle loop at E26C checks IF bit 1 — when set, it branches past keyboard scan AND display rendering.

The `readKeyInput()` method checks both Port A and Port B to determine which matrix columns are being scanned, then returns the combined row state of all active columns (active low logic with pull-ups).

### Main Window (`mainwindow.h/.cpp`)

Ties all components together with a 60Hz emulation timer. Each tick calculates how many CPU cycles should have elapsed based on real wall-clock time (using QElapsedTimer) and executes exactly that many cycles. This RTC synchronization ensures the emulation runs at the original PC-1500 speed of 1.3 MHz. A safety cap of 65,000 cycles per tick prevents UI freezes if the host falls behind.

**ROM Selection Panel**: Built-in ROM selector that recursively scans `rom/` for `.ROM`, `.rom`, `.bin`, `.dump` files in all subdirectories. Users select from a dropdown (showing relative paths) to auto-load, or "Browse..." for a file dialog. Reset and Pause/Resume buttons are included. The `activated()` signal is used so clicking an already-selected ROM re-triggers the load.

**Full Reset on Load**: Loading a ROM calls `Memory::clearAll()` to zero all RAM and display buffer before loading the ROM image. The ROM array is filled with 0xFF before loading to prevent stale data from a previously loaded ROM.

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

- Timer interrupt timing is approximate (512Hz derived from cycle counting)
- Second LH5811 I/O chip at B000-B00F on ME1 (CE-150 printer port) is not emulated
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
