// emulator.h - PC-1500 emulator facade (Swift-facing API)
//
// Single entry point that wires together the LH5801 CPU, memory bus and
// LH5811 I/O port controller, and owns:
//   - RTC-synchronized execution at the original 1.3 MHz clock
//   - the PD1990AC 64 Hz time pulse (interrupts come from the CPU's own
//     polynomial timer and the LH5811 INT line, both modelled in the core)
//   - LCD framebuffer decoding (156x7, nybble-split per TRM page 98)
//   - Keyboard matrix input (16 cols x 8 rows + ON key)
//
// Swift/C++ interop: the class is annotated SWIFT_IMMORTAL_REFERENCE so
// Swift imports it as a reference type (no copying — the CPU holds raw
// pointers into Memory/IOPort, so value semantics would be fatal).
// Create the singleton instance with PC1500Emulator::create().
#ifndef PC1500_EMULATOR_H
#define PC1500_EMULATOR_H

#include <cstdint>
#include <string>
#include <deque>
#include "lh5801.h"
#include "memory.h"
#include "ioport.h"

#if __has_include(<swift/bridging>)
#include <swift/bridging>
#else
// Building with a non-Swift toolchain (e.g. headless test on Linux):
// the annotations only affect how Swift imports the type, not ABI/layout.
#ifndef SWIFT_IMMORTAL_REFERENCE
#define SWIFT_IMMORTAL_REFERENCE
#endif
#endif

class SWIFT_IMMORTAL_REFERENCE PC1500Emulator {
public:
    // LCD geometry
    static constexpr int LCD_WIDTH  = 156;
    static constexpr int LCD_HEIGHT = 7;

    // CPU clock: 1.3 MHz (2.6 MHz crystal / 2) => 1.3 cycles per microsecond
    static constexpr double CPU_CLOCK_MHZ = 1.3;

    // PD1990AC time pulse (PB5): 64 Hz square wave => toggles every
    // 1.3e6 / 64 / 2 = 10156 CPU cycles
    static constexpr uint64_t TIME_PULSE_HALF_PERIOD = 10156;

    // Key event pacing (emulated cycles): 50 ms hold, 40 ms gap
    static constexpr uint64_t KEY_MIN_HOLD = 65000;
    static constexpr uint64_t KEY_MIN_GAP  = 52000;

    // Safety cap per tick to prevent UI freeze
    static constexpr uint64_t MAX_CYCLES_PER_TICK = 65000;

    // Factory for Swift (imported as a reference type; never deallocated —
    // the app uses exactly one instance for its lifetime).
    static PC1500Emulator *create();

    // ---- ROM loading ----
    // Auto-detects ROM type. Returns 0=error, 1=system ROM,
    // 2=option module, 3=peripheral ROM, 4=unsupported (CE-150 interface
    // ROM). On success (1-3) performs a full reset and starts emulation;
    // on 0/4 the running machine is left untouched.
    int loadROMFile(const std::string &path);
    bool romLoaded() const;
    int  lastLoadType() const;

    // ---- Execution control ----
    void reset();                 // Full reset, re-loads last ROM image state
    void setPaused(bool paused);  // Pause/resume (resume rebases the RTC)
    bool isPaused() const;

    // Advance emulation to "now" (call at ~60 Hz from the UI).
    // RTC-synchronized: runs exactly the cycles that wall-clock time
    // dictates at 1.3 MHz, capped at MAX_CYCLES_PER_TICK.
    void tick();

    // Run a fixed number of emulated cycles regardless of wall-clock time
    // (deterministic; used by the headless test harness).
    void runCycles(uint64_t cycles);

    // ---- Keyboard ----
    // col 0-7 = KS0-KS7 strobe columns, row 0-7 = IN0-IN7.
    // Events are queued and applied on EMULATED time with a minimum hold
    // (KEY_MIN_HOLD) and release gap (KEY_MIN_GAP): the ROM scans the
    // matrix every ~3 ms of emulated time and needs a key down for a few
    // scans and up for 8 scans, while host key-down/up pairs can arrive
    // within one UI tick (fast typing, synthetic events) and would be lost.
    void setKey(int col, int row, bool pressed);
    void setOnKey(bool pressed);
    void clearAllKeys();

    // ---- LCD ----
    // Decode the display buffer into dest (LCD_WIDTH*LCD_HEIGHT bytes,
    // row-major, 0=off 1=on). Layout per TRM page 98 (nybble split).
    void copyFramebuffer(uint8_t *dest) const;

    // Raw display buffer byte (offset 0x000-0x1FF from 7600H);
    // offsets 0x4E/0x4F are the indicator symbol bytes.
    uint8_t displayBufferByte(int offset) const;

    // Indicator bits: low byte = 764EH, high byte = 764FH
    uint16_t indicatorBits() const;

    // True after the ROM executed OFF (OFF key / auto power-off); the LCD
    // is dark until the ON key is pressed.
    bool isPoweredOff() const;

    // ---- Status / registers (for the execution status panel) ----
    uint64_t totalCycles() const;
    uint64_t instructionCount() const;
    uint16_t regP() const;
    uint16_t regS() const;
    uint8_t  regA() const;
    uint16_t regX() const;
    uint16_t regY() const;
    uint16_t regU() const;
    uint8_t  regT() const;

private:
    PC1500Emulator();

    // Re-arm counters and the RTC base after load/reset/resume
    void rebase();

    Memory  m_mem;
    IOPort  m_io;
    LH5801  m_cpu;

    bool     m_paused;
    int      m_lastLoadType;
    std::string m_lastROMPath;

    uint64_t m_cycleBase;        // totalCycles value at RTC base
    struct KeyEvent { int col, row; bool pressed; };
    std::deque<KeyEvent> m_keyQueue;  // pending matrix events (see setKey)
    uint64_t m_keyReadyAt;            // totalCycles when the next may apply
    void applyKeyEvents();

    uint64_t m_nextTimePulse;    // next totalCycles value to toggle PB5
    bool     m_timePulse;        // current PD1990AC time-pulse level
    uint64_t m_instructionCount;
    int64_t  m_rtcBaseNs;        // steady-clock timestamp of RTC base (ns)
};

#endif // PC1500_EMULATOR_H
