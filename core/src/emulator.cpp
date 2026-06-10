// emulator.cpp - PC-1500 emulator facade implementation
#include "emulator.h"
#include <chrono>

static int64_t nowNs() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(
        steady_clock::now().time_since_epoch()).count();
}

PC1500Emulator *PC1500Emulator::create() {
    return new PC1500Emulator();
}

PC1500Emulator::PC1500Emulator()
    : m_cpu(&m_mem),
      m_paused(true),
      m_lastLoadType(0),
      m_cycleBase(0),
      m_nextTimerIRQ(TIMER_IRQ_INTERVAL),
      m_instructionCount(0),
      m_rtcBaseNs(nowNs())
{
    m_mem.setIOPort(&m_io);
    m_cpu.ioPort = &m_io;
}

void PC1500Emulator::rebase() {
    m_cycleBase = m_cpu.totalCycles;
    m_rtcBaseNs = nowNs();
}

int PC1500Emulator::loadROMFile(const std::string &path) {
    // Stop and fully reset: clear display buffer and all RAM
    m_paused = true;
    m_mem.clearAll();

    m_lastLoadType = m_mem.loadAuto(path.c_str());
    if (m_lastLoadType == 0) {
        return 0;
    }
    m_lastROMPath = path;

    m_cpu.reset();
    m_instructionCount = 0;
    m_nextTimerIRQ = m_cpu.totalCycles + TIMER_IRQ_INTERVAL;
    rebase();
    m_paused = false;
    return m_lastLoadType;
}

bool PC1500Emulator::romLoaded() const { return m_mem.isRomLoaded(); }
int  PC1500Emulator::lastLoadType() const { return m_lastLoadType; }

void PC1500Emulator::reset() {
    m_mem.clearAll();
    // Re-load the current ROM image (clearAll wipes only volatile state,
    // but reloading matches the reference simulator's full-reset behavior)
    if (!m_lastROMPath.empty()) {
        m_mem.loadAuto(m_lastROMPath.c_str());
    }
    m_io.clearAllKeys();
    m_cpu.reset();
    m_instructionCount = 0;
    m_nextTimerIRQ = m_cpu.totalCycles + TIMER_IRQ_INTERVAL;
    rebase();
    if (m_mem.isRomLoaded()) {
        m_paused = false;
    }
}

void PC1500Emulator::setPaused(bool paused) {
    if (m_paused == paused) return;
    m_paused = paused;
    if (!paused) {
        // Rebase the RTC to prevent a burst of catch-up cycles
        rebase();
    }
}

bool PC1500Emulator::isPaused() const { return m_paused; }

void PC1500Emulator::tick() {
    if (m_paused || !m_mem.isRomLoaded()) return;

    // RTC-synchronized execution: how many cycles should have run by now?
    int64_t elapsedNs = nowNs() - m_rtcBaseNs;
    double  elapsedUs = (double)elapsedNs / 1000.0;
    uint64_t targetTotalCycles = m_cycleBase + (uint64_t)(elapsedUs * CPU_CLOCK_MHZ);

    uint64_t currentCycles = m_cpu.totalCycles;
    if (targetTotalCycles <= currentCycles) {
        // Ahead of real time — nothing to run this tick
        return;
    }

    uint64_t cyclesToRun = targetTotalCycles - currentCycles;
    if (cyclesToRun > MAX_CYCLES_PER_TICK) {
        cyclesToRun = MAX_CYCLES_PER_TICK;
        // Rebase to prevent perpetual catch-up
        m_cycleBase = m_cpu.totalCycles + cyclesToRun;
        m_rtcBaseNs = nowNs();
    }

    uint64_t ran = 0;
    while (ran < cyclesToRun) {
        int cycles = m_cpu.step();
        ran += (uint64_t)cycles;
        m_instructionCount++;

        // Fire timer interrupt at 512 Hz (every ~2539 cycles).
        // Set IF register bit 0 (timer flag) BEFORE triggering the IRQ —
        // the ROM ISR reads F00B to determine the interrupt source.
        // Bit 0 = timer, bit 1 = serial/break. Timer must ONLY set bit 0.
        if (m_cpu.totalCycles >= m_nextTimerIRQ) {
            m_io.setIFBit(0x01);
            m_cpu.triggerTimerIRQ();
            m_nextTimerIRQ += TIMER_IRQ_INTERVAL;
        }
    }
}

void PC1500Emulator::setKey(int col, int row, bool pressed) {
    m_io.setKeyState(col, row, pressed);
}

void PC1500Emulator::setOnKey(bool pressed) {
    m_io.setOnKey(pressed);
}

void PC1500Emulator::clearAllKeys() {
    m_io.clearAllKeys();
}

void PC1500Emulator::copyFramebuffer(uint8_t *dest) const {
    // Decode per Technical Reference Manual page 98 (see lcd rendering in
    // the reference Qt implementation):
    //   7600-764D (offsets 0x00-0x4D): top 4 rows.
    //     low nybble  -> column = offset       (left half, rows 0-3)
    //     high nybble -> column = 78 + offset  (right half, rows 0-3)
    //   7700-774D (offsets 0x100-0x14D): bottom 3 rows, same split.
    const uint8_t *buf = m_mem.displayBuffer();

    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) dest[i] = 0;

    // Top 4 rows
    for (int offset = 0; offset < 0x4E; offset++) {
        uint8_t byteVal = buf[offset];
        uint8_t lo = byteVal & 0x0F;
        uint8_t hi = (byteVal >> 4) & 0x0F;
        int colLeft  = offset;
        int colRight = 78 + offset;
        for (int row = 0; row < 4; row++) {
            if ((lo & (1 << row)) && colLeft < LCD_WIDTH)
                dest[row * LCD_WIDTH + colLeft] = 1;
            if ((hi & (1 << row)) && colRight < LCD_WIDTH)
                dest[row * LCD_WIDTH + colRight] = 1;
        }
    }

    // Bottom 3 rows
    for (int offset = 0; offset < 0x4E; offset++) {
        uint8_t byteVal = buf[0x100 + offset];
        uint8_t lo = byteVal & 0x0F;
        uint8_t hi = (byteVal >> 4) & 0x0F;
        int colLeft  = offset;
        int colRight = 78 + offset;
        for (int row = 0; row < 3; row++) {
            if ((lo & (1 << row)) && colLeft < LCD_WIDTH)
                dest[(row + 4) * LCD_WIDTH + colLeft] = 1;
            if ((hi & (1 << row)) && colRight < LCD_WIDTH)
                dest[(row + 4) * LCD_WIDTH + colRight] = 1;
        }
    }
}

uint8_t PC1500Emulator::displayBufferByte(int offset) const {
    if (offset < 0 || offset >= 0x200) return 0;
    return m_mem.displayBuffer()[offset];
}

uint16_t PC1500Emulator::indicatorBits() const {
    const uint8_t *buf = m_mem.displayBuffer();
    return (uint16_t)buf[0x4E] | ((uint16_t)buf[0x4F] << 8);
}

uint64_t PC1500Emulator::totalCycles() const      { return m_cpu.totalCycles; }
uint64_t PC1500Emulator::instructionCount() const { return m_instructionCount; }
uint16_t PC1500Emulator::regP() const { return m_cpu.P; }
uint16_t PC1500Emulator::regS() const { return m_cpu.S; }
uint8_t  PC1500Emulator::regA() const { return m_cpu.A; }
uint16_t PC1500Emulator::regX() const { return m_cpu.X; }
uint16_t PC1500Emulator::regY() const { return m_cpu.Y; }
uint16_t PC1500Emulator::regU() const { return m_cpu.U; }
uint8_t  PC1500Emulator::regT() const { return m_cpu.T; }
