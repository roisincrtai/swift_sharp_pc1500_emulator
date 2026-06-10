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

    // ON key is wired to PB7: while pressed it raises IF bit 1
    // (break flag) in addition to being readable in OPB bit 7.
    if (m_io.onKeyPressed()) {
        m_io.setIFBit(0x02);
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
            // PD1990AC time pulse on PB5: ~64 Hz square wave derived
            // from the cycle counter (1.3 MHz / 64 Hz / 2 ≈ 10156).
            m_io.setTimePulse(((m_cpu.totalCycles / 10156) & 1) != 0);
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
    // Decode per PockEmul's Lcdc_pc1500 (verified): each PAIR of
    // consecutive buffer bytes holds one 7-pixel COLUMN per nybble plane:
    //   column data = nyb(buf[ind]) | nyb(buf[ind+1]) << 4, bit b = row b.
    // The screen is split into four 39-column quarters:
    //   7600 area low nybbles  -> columns 0-38
    //   7700 area low nybbles  -> columns 39-77
    //   7600 area high nybbles -> columns 78-116
    //   7700 area high nybbles -> columns 117-155
    const uint8_t *buf = m_mem.displayBuffer();

    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) dest[i] = 0;

    for (int ind = 0; ind < 0x4E; ind += 2) {
        int x = ind >> 1;
        // 7600 area (buffer offsets 0x000-0x04D)
        uint8_t lo = (uint8_t)((buf[ind] & 0x0F) | ((buf[ind + 1] & 0x0F) << 4));
        uint8_t hi = (uint8_t)((buf[ind] >> 4) | ((buf[ind + 1] >> 4) << 4));
        // 7700 area (buffer offsets 0x100-0x14D)
        uint8_t lo2 = (uint8_t)((buf[0x100 + ind] & 0x0F) | ((buf[0x100 + ind + 1] & 0x0F) << 4));
        uint8_t hi2 = (uint8_t)((buf[0x100 + ind] >> 4) | ((buf[0x100 + ind + 1] >> 4) << 4));
        for (int b = 0; b < 7; b++) {
            if (lo & (1 << b))  dest[b * LCD_WIDTH + x] = 1;
            if (lo2 & (1 << b)) dest[b * LCD_WIDTH + x + 39] = 1;
            if (hi & (1 << b))  dest[b * LCD_WIDTH + x + 78] = 1;
            if (hi2 & (1 << b)) dest[b * LCD_WIDTH + x + 117] = 1;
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
