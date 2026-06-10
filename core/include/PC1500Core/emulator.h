// emulator.h - PC-1500 emulator facade (Swift-facing API)
//
// Single entry point that wires together the LH5801 CPU, memory bus and
// LH5811 I/O port controller, and owns:
//   - RTC-synchronized execution at the original 1.3 MHz clock
//   - 512 Hz timer interrupt generation (IF bit 0 + triggerTimerIRQ)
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

    // Timer interrupt: 512 Hz => every ~2539 CPU cycles
    static constexpr uint64_t TIMER_IRQ_INTERVAL = 2539;

    // Safety cap per tick to prevent UI freeze
    static constexpr uint64_t MAX_CYCLES_PER_TICK = 65000;

    // Factory for Swift (imported as a reference type; never deallocated —
    // the app uses exactly one instance for its lifetime).
    static PC1500Emulator *create();

    // ---- ROM loading ----
    // Auto-detects ROM type. Returns 0=error, 1=system ROM,
    // 2=option module, 3=peripheral ROM. On success performs a full
    // reset and starts emulation (unpauses).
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

    // ---- Keyboard ----
    // col 0-7 = PA0-PA7 strobe columns, col 8-15 = PB0-PB7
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
    uint64_t m_nextTimerIRQ;     // next totalCycles value to fire timer IRQ
    uint64_t m_instructionCount;
    int64_t  m_rtcBaseNs;        // steady-clock timestamp of RTC base (ns)
};

#endif // PC1500_EMULATOR_H
