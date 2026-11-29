# Sharp PC-1500 Emulator

An emulator of the Sharp PC-1500 pocket computer (1982) for macOS. The emulator core is portable **C++17** with no UI or platform dependencies; the user interface is **SwiftUI**, connected to the core through **Swift/C++ interoperability**. The build system is **CMake**.

## Building

### Prerequisites

- macOS 14+ with Xcode 15+ (Swift 5.9+, required for C++ interoperability)
- CMake 3.25+

The headless core test also builds on Linux with any C++17 compiler.

### macOS app

```bash
./build.sh
open build/unsigned/Release/PC1500Emulator.app
```

`build.sh` configures the macOS preset and builds the Release app and headless tools. After the build succeeds, `deploy.sh` packages the BASIC examples into the existing Release app bundle. The app is ad-hoc signed with macOS App Sandbox enabled. Xcode derived data stays under `build/`. Other presets include `macos-debug` for a debug build and `linux` for the headless core.

Supply your own ROM files. Use **Set ROM Library** to choose their folder, then select a system ROM from the drop-down. Confirm **Allow Access** in the macOS folder chooser. The app remembers its read-only access to the ROM library. On a cold boot, the machine shows `NEW0? :CHECK`. Press **ON**, type `NEW0`, and press **ENTER**. **MODE** switches between RUN and PRO.

- **BASIC programs.** Expand **Program** below the keyboard. Use **Load Example** to choose a bundled program, **Load Program (BAS)** to open a numbered listing, or **Save as BAS** to export the current listing. The auxiliary Program LCD has a fixed 16-line viewport and scrolls through longer listings from BASIC memory. Use **Emulation ▸ Run Program** (⇧⌘R) to run the program.
- **CE-150 plotter.** Check **Plotter** or select `CE-150.rom` in the ROM drop-down. If you connect the CE-150 first, the app looks for a single system ROM beside it, then in the selected library. If no match is clear, choose the system ROM in the drop-down. Connecting the peripheral restarts a running PC-1500. The paper and its pen status appear in the right-hand **Devices** panel. **Save as PDF** exports the retained pen strokes as vectors and splits long paper output across pages. Unchecking **Plotter** stops drawing and hides the paper.
- **Cassette.** Check **Cassette** to open it in **Devices**, above the plotter when both are enabled. Use **Set Cassette Library** and confirm **Allow Access** to grant and remember read/write access to a directory. **Show Cassette Library** opens it in Finder. The default is `Application Support/PC1500Emulator/Cassette` inside the app’s sandbox container. **Load Cassette (WAV)** mounts the tape, displays its waveform, and shows **Ready**. With the CE-150 ROM connected, `CLOAD` reads the tape and the vertical marker tracks the current position. When the tape is idle, select a point in the overview to inspect the waveform. The calculator’s `CSAVE` saves a new `cassette_<timestamp>_<seq>.wav` in the cassette library. **Emulation ▸ Load Program (WAV)** loads a BASIC recording directly.

The ten tape test programs are in **Program ▸ Load Example ▸ PC-1500 ▸ Cassette**. Use `CSAVE` to record one, then `CLOAD` and `RUN` to check for `TAPE nn OK`.

### Direct macOS distribution

Sign in to Xcode and select your Apple Developer team. The script archives the Release app and exports it with Xcode’s automatic **Developer ID** signing. Xcode can use a local identity or a cloud-managed certificate if the account has access. The ZIP goes under `build/distribution/`.

```bash
sh src/scripts/macos/distribute.sh
```

To notarize the release, create a Keychain profile once and pass it through `PC1500_NOTARY_PROFILE`.

```bash
xcrun notarytool store-credentials pc1500-notary
PC1500_NOTARY_PROFILE=pc1500-notary sh src/scripts/macos/distribute.sh
```

The script staples the accepted ticket before creating `PC1500Emulator-<version>-2-macos.zip`. With no notarization credentials or with `--package-only`, the signed ZIP has an `-unnotarized` suffix. See `sh src/scripts/macos/distribute.sh --help` for team, bundle identifier, API key, and build number options.

### Headless core test

```bash
cmake --preset linux        # or: cmake --preset macos
cmake --build --preset linux -j
./build/unsigned/Release/pc1500coretest "/path/to/your/roms/SYS-1500.rom" [emulated-seconds]
```

The test boots the ROM for the given emulated time (default 4 s, independent of the host clock), prints the CPU registers and indicator bytes, dumps the 156×7 LCD as ASCII, and reports `PASS` if the CPU is running in ROM and the display is active.

### Headless BASIC runner

```bash
./build/unsigned/Release/pc1500basrun --rom "/path/to/your/roms/SYS-1500.rom" \
    [--ce150 "/path/to/your/roms/CE-150.rom"] [--time 30] [--input 5]... \
    [--enter-every 2] [--paper out.ppm] [--paper-ascii] share/examples/<program>.bas
```

`pc1500basrun` loads a program with the same loader as the app, types `RUN`, and prints each distinct LCD screen as text (decoded by matching the ROM's own character glyphs). `--input` lines are typed in turn for `INPUT` statements; `--enter-every` answers `PRINT` pauses; `--paper` writes the CE-150 paper as a PPM image. It exits with status 3 if a BASIC `ERROR` appears.

### Output layout

| Path | Contents |
|------|----------|
| `build/artifacts/` | CMake build tree |
| `build/unsigned/<Config>/` | App bundle and test executable |
| `build/lib/<Config>/` | Static libraries |

## Architecture

```
CMakeLists.txt, CMakePresets.json, build.sh, deploy.sh
src/
  core/                         C++17 emulator core (static library pc1500core)
    include/module.modulemap    Clang module "PC1500Core" exposing emulator.h to Swift
    include/PC1500Core/
      emulator.h                PC1500Emulator facade: the only header Swift imports
      lh5801.h                  LH5801 CPU
      memory.h                  Memory bus (ME0 / ME1)
      ioport.h                  LH5811 I/O port controller
      ce150.h                   CE-150 peripheral: LH5810, plotter mechanics, paper
    src/                        Implementations
    test/coretest.cpp           Headless boot test (pc1500coretest)
    test/basrun.cpp             Headless BASIC runner (pc1500basrun)
  ui/                           SwiftUI app (macOS only)
    Sources/PC1500App.swift     App entry point, Emulation menu
    Sources/EmulatorModel.swift ObservableObject owning the emulator
    Sources/ContentView.swift   Window layout
    Sources/LCDView.swift       LCD panel and indicator symbols
    Sources/KeyboardView.swift  On-screen keyboard
    Sources/PaperView.swift     CE-150 paper panel
    Sources/PlotterPDF.swift    Vector PDF export from pen strokes
    Sources/ProgramView.swift   LCD-style live BASIC listing
    Sources/CassetteView.swift  WAV cassette controls and waveform
    Sources/CassetteTape.swift  WAV input and PC-1500 tape encoding
share/
  hardware_reference/           Sharp PC-1500 documentation
  icon/                         App icon: app_icon.svg (source), AppIcon.icns, make_icns.sh
  examples/                     BASIC example programs (pc1500_*, ce1500_*)
```

### Core / UI split

Swift implements only the user interface; all emulation is in C++. There is no Objective-C bridging layer:

1. `src/core/include/module.modulemap` declares `module PC1500Core { header "PC1500Core/emulator.h"; requires cplusplus; export * }`.
2. The Swift target compiles with `-cxx-interoperability-mode=default`, `-parse-as-library` and `-I src/core/include`, and links `pc1500core`.
3. Swift sources `import PC1500Core` and `import CxxStdlib` (for `std.string`).
4. `PC1500Emulator` is annotated `SWIFT_IMMORTAL_REFERENCE`, so Swift imports it as a reference type and never copies it (the CPU holds raw pointers into the memory and I/O objects). It is created once with `PC1500Emulator.create()` and lives for the app's lifetime. Without `<swift/bridging>` (e.g. on Linux) the macro expands to nothing.

### Facade API (`emulator.h`)

| Call | Purpose |
|------|---------|
| `create()` | Factory |
| `loadROMFile(path)` | Detect and load a ROM image: 0 error, 1 system ROM, 2 option module, 3 peripheral ROM, 4 CE-150 plotter ROM. Types 1–3 reset and start the machine; type 4 connects the CE-150 and cold-boots if a system ROM is loaded |
| `reset()`, `setPaused()`, `isPaused()` | Execution control |
| `tick()` | Run the cycles that elapsed in real time since the last call (1.3 MHz), capped at 65,000 cycles per call |
| `runCycles(n)` | Run exactly `n` emulated cycles (deterministic) |
| `setKey(col, row, pressed)`, `setOnKey(pressed)`, `clearAllKeys()` | Keyboard input |
| `typeText(text)`, `loadProgram(source)`, `isTyping()` | Type text / enter a whole BASIC program through the key queue |
| `isCE150Attached()`, `detachCE150()`, `setPaperFeedKey()` | CE-150 plotter |
| `paperWidth()`, `paperHeight()`, `copyPaper(dest)`, `paperVersion()`, `clearPaper()` | Printed paper raster (0 blank, 1–4 black, blue, green, red) |
| `copyFramebuffer(dest)` | Decode the LCD into 156×7 bytes (0/1, row-major) |
| `indicatorBits()` | Indicator symbols (low byte 764EH, high byte 764FH) |
| `isPoweredOff()` | True after the ROM executed `OFF` |
| `totalCycles()`, `instructionCount()`, `regP()` … `regT()` | Status for the UI |

The facade owns the `Memory`, `IOPort` and `LH5801` objects and wires them together.

### Timing

The CPU runs at 1.3 MHz (2.6 MHz crystal ÷ 2). The UI calls `tick()` at 60 Hz; the core measures elapsed host time with `std::chrono::steady_clock` and executes the corresponding number of cycles. Resuming from pause re-bases the clock to avoid a burst of catch-up cycles.

When the ROM is idle it waits in `HLT` for the CPU timer. `runCycles` then skips ahead in one step (`LH5801::idleSkip`) instead of executing anything, stopping at the timer interrupt, the next queued key event or the next 64 Hz time-pulse edge. In the app, fast-changing state (LCD image, status text, paper) lives in separate observable objects and is only republished when it changes, so an idle machine costs a few percent of one CPU core.

### LH5801 CPU (`lh5801.h/.cpp`)

Registers: `P` (program counter), `S` (stack pointer), `A`, `X`, `Y`, `U`, `T` (flags C=01H, IE=02H, Z=04H, V=08H, H=10H) and the 9-bit timer `TM`. Each `step()` executes one instruction (main page or `FD`-prefixed page) and returns its cycle count. `FD`-prefixed instructions access the ME1 space.

**Interrupts** (all generated inside the core):

| Source | Vector | Condition |
|--------|--------|-----------|
| Timer | FFFAH | `TM` reaches 1FFH |
| Maskable interrupt (MI) | FFF8H | LH5811 interrupt output: `IF & MSK & 3` |
| NMI | FFFCH | Not used on the PC-1500 |
| Reset | FFFEH | Power-on / reset |

- **Timer**: a 9-bit polynomial counter stepped once every 64 CPU cycles: `TM' = (TM >> 1) | ((TM0 xor TM4) << 8)`, matching the counter table in the technical reference manual. Reaching 1FFH latches a request; 000H keeps the counter stopped. The ROM's idle loop loads 057H (63 steps, about 3.1 ms) and halts, so the keyboard is scanned roughly 320 times per second.
- Entry pushes `T` and `P`, clears IE and loads `P` from the vector. The timer has priority over MI. No interrupt is taken in the instruction immediately after `SIE`, `ATT` or `RTI`.
- **HLT** stops until any interrupt request arrives; **OFF** stops the clock until the ON key is pressed, then execution continues after `OFF`. The LCD is blank while off.

### Memory map (`memory.h/.cpp`)

**ME0** (main address space):

| Address | Contents |
|---------|----------|
| 0000–3FFF | Option module ROM/RAM |
| 4000–6FFF | User RAM (2 KB standard at 4000–47FF, expansion above) |
| 7000–75FF | Mirror of the LCD buffer (address → 7600 + (address & 1FF)) |
| 7600–77FF | LCD display buffer |
| 7800–7BFF | System RAM (mirrored at 7C00–7FFF) |
| 8000–BFFF | Peripheral ROM area |
| C000–FFFF | System ROM (read-only) |

**ME1** is a separate I/O space. The LH5811 responds at F000–F00F and, when attached, the CE-150's LH5810 at B000–B00F; all other ME1 addresses read FFH and ignore writes.

**ROM detection** (`Memory::loadAuto`): a 55H header with a valid size code at byte 4 is an option module (0000H); a reset vector ≥ C000H in the last two bytes is a system ROM (loaded so that it ends at FFFFH); other 55H-headed images are peripheral ROMs (8000H); 8 KB images without a header or reset vector are the CE-150 ROM (A000H). CE-158 dump headers are stripped before detection. The CE-150 ROM is decoded only while the CPU's PV flip-flop is clear (bank 0): the system ROM scans for module headers in both banks.

### LH5811 I/O controller (`ioport.h/.cpp`)

| Register | Address | Function |
|----------|---------|----------|
| RESET | F004 | Divider reset |
| U, L | F005, F006 | Serial shift register / latch |
| F | F007 | Control |
| OPC | F008 | Port C output |
| G | F009 | Clock divider select |
| MSK | F00A | Interrupt mask (bit 0 external IRQ, bit 1 ON key) |
| IF | F00B | Interrupt flags (bit 0 external IRQ, bit 1 ON key); reads are not destructive, the ROM clears bits explicitly |
| DDA | F00C | Keyboard strobe pattern |
| DDB | F00D | Port B direction |
| OPA | F00E | Port A output |
| OPB | F00F | Port B: bit 7 ON key level, bit 5 PD1990AC time pulse (64 Hz), bit 3 export model |

**Keyboard**: an 8×8 matrix. Columns are strobed through DDA (active high); the CPU's `ITA` instruction reads the OR of the pressed rows of all strobed columns, inverted (idle = FFH).

```
col0: 2 5 8 H SHIFT Y N UP       col4: + * / D F2 E C RCL
col1: . - OFF S F1 W X RSV       col5: = LEFT P F F3 R V SPACE
col2: 1 4 7 J F5 U M 0           col6: RIGHT MODE CL A DEF Q Z SML
col3: ) L O K F6 I ( ENTER       col7: 3 6 9 G F4 T B DOWN
```

The ON key is outside the matrix: its level is OPB bit 7 and its rising edge sets IF bit 1. Key events passed to `setKey()` are queued and applied on emulated time with a minimum hold of 50 ms and a minimum gap of 40 ms, so the ROM's scanning and debounce see every key regardless of how quickly host events arrive.

### LCD (`PC1500Emulator::copyFramebuffer`)

The 156×7 display is driven from the buffer at 7600–77FF. Each pair of consecutive bytes forms one 7-pixel column per nibble plane (`column = nibble(buf[i]) | nibble(buf[i+1]) << 4`, bit *b* = row *b*). The screen consists of four 39-column quarters:

| Buffer | Nibble | Columns |
|--------|--------|---------|
| 7600–764D | low | 0–38 |
| 7700–774D | low | 39–77 |
| 7600–764D | high | 78–116 |
| 7700–774D | high | 117–155 |

Indicator symbols: 764EH — bit 0 BUSY, 1 SHIFT, 2 KANA, 3 SMALL, 4 III, 5 II, 6 I, 7 DEF; 764FH — bit 0 DE, 1 G, 2 RAD, 4 RESERVE, 5 PRO, 6 RUN.

### CE-150 colour plotter (`ce150.h/.cpp`)

The CE-150 has its own LH5810 I/O controller at ME1 B000–B00F and an 8 KB ROM at A000–BFFF (plotter driver and the `LPRINT`, `LLIST`, `GRAPH`, `LINE`, `COLOR`, … commands).

| Port | Function |
|------|----------|
| PC0–PC3 | X (pen carriage) stepper, two-phase full steps |
| PC4–PC7 | Y (paper) stepper |
| PB0 / PB1 | Pen up / pen down solenoids |
| PB2 (in) | Colour detection switch |
| PB6 (in) | Low battery (0 = OK) |
| PB7 (in) | Paper feed key (rising edge → IF bit 1 → INT → PC-1500 IRQ) |

The model tracks the carriage position (0 = left mechanical stop, print origin 45 steps right of it), the paper position, and the pen drum: every time the carriage is driven into the left stop the drum advances one of 12 detents (three per pen), and the colour detection switch is closed only at detent 0 (pen 0). The ROM homes the carriage, finds pen 0 and changes pens with exactly these motions. While the pen is down, every step marks the paper raster (one pixel per step, 240 columns) in the current pen colour.

### Known behaviour

- `FOR` loops run at least once, and counters, limits and `STEP` must be integers in −32768…32767 (a fractional `STEP` gives ERROR 19, as in the owner's manual). When `STEP` does not land exactly on the limit, the loop body runs once more with the overshooting value; the CPU core matches the MAME LH5801 reference instruction for instruction here, so this is ROM behaviour.
- Lines may be at most 79 characters including the line number.
- The PD1990AC calendar clock (`TIME` reads 0) and CE-158 interface hardware are unimplemented.
- Opcodes 70H–7FH are undefined on the LH5801 and execute as one-byte no-ops (the ROM uses 72H inside `STR$`).

### SwiftUI app (`src/ui/Sources/`)

- **EmulatorModel** owns the emulator. A 60 Hz timer calls `tick()`, decodes the framebuffer into a 156×7 `CGImage` and publishes it with the indicator bits; a 2 Hz timer updates speed and register status. It scans the selected ROM library recursively for `*.rom`, `*.bin` and `*.dump` files and maps the Mac keyboard to the matrix with a local `NSEvent` monitor (letters, digits and symbols by character; Return, Delete, arrows and F1–F6 by key code). Key releases are matched by key code, and all keys are released when the app loses focus.
- **ContentView** places Execution Status above the system LCD, puts the keyboard directly below it, and groups the cassette and plotter in the right-hand Devices panel.
- **PaperView**: the printed paper (indexed-colour image, 1.5× scale) in a scroll view that follows the newest output, with Feed and Clear paper.
- **LCDView** scales the LCD image without interpolation and aligns the bezel to the keyboard width.
- **KeyboardView**: an on-screen keyboard laid out like the PC-1500, including the ON key.
- **PC1500App** provides the Emulation menu and quits when the last window closes.
- Mac keys that are SHIFT combinations on the PC-1500 (`, ; : ? @ < > ^ ! " # $ % &`) are sent as a SHIFT tap followed by the key.
