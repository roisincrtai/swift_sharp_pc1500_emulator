// emulator.cpp - PC-1500 emulator facade implementation
#include "emulator.h"
#include <chrono>
#include <algorithm>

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
      m_keyReadyAt(0),
      m_turbo(false),
      m_nextTimePulse(TIME_PULSE_HALF_PERIOD),
      m_timePulse(false),
      m_instructionCount(0),
      m_rtcBaseNs(nowNs())
{
    m_mem.setIOPort(&m_io);
    m_mem.setPVSource(&m_cpu.PV_ff);
    m_cpu.ioPort = &m_io;
    m_io.setCycleSource(&m_cpu.totalCycles);
}

void PC1500Emulator::rebase() {
    m_cycleBase = m_cpu.totalCycles;
    m_rtcBaseNs = nowNs();
}

int PC1500Emulator::loadROMFile(const std::string &path) {
    // Detect/load first; a failed image must not wipe the running machine.
    int type = m_mem.loadAuto(path.c_str());
    if (type == 0) {
        return 0;
    }
    if (type == 4) {
        // CE-150 printer ROM (now at A000-BFFF): connect the printer. The
        // system ROM stays as it is; if one is loaded, cold-boot with the
        // printer attached.
        m_mem.setCE150(&m_ce150);
        if (m_mem.isRomLoaded()) coldReset();
        return 4;
    }
    if (type == 3) {
        // A different peripheral ROM replaced the CE-150 ROM
        m_mem.setCE150(nullptr);
    }
    m_lastLoadType = type;
    m_lastROMPath = path;
    coldReset();
    return m_lastLoadType;
}

void PC1500Emulator::coldReset() {
    // Full reset: clear display buffer, all RAM and the I/O controllers
    m_paused = true;
    m_mem.clearAll();
    m_io.reset();
    m_ce150.reset();
    m_io.clearCassetteRecording();
    m_keyQueue.clear();
    m_turbo = false;
    m_cpu.reset();
    m_keyReadyAt = 0;
    m_instructionCount = 0;
    m_nextTimePulse = m_cpu.totalCycles + TIME_PULSE_HALF_PERIOD;
    m_timePulse = false;
    rebase();
    if (m_mem.isRomLoaded()) {
        m_paused = false;
    }
}

bool PC1500Emulator::romLoaded() const { return m_mem.isRomLoaded(); }
int  PC1500Emulator::lastLoadType() const { return m_lastLoadType; }

void PC1500Emulator::reset() {
    // Re-load the current ROM image so a reset always starts from the
    // pristine image (coldReset wipes only volatile state)
    if (!m_lastROMPath.empty()) {
        m_mem.loadAuto(m_lastROMPath.c_str());
    }
    coldReset();
}

// ---- CE-150 printer ----
bool PC1500Emulator::isCE150Attached() const { return m_mem.ce150() != nullptr; }

void PC1500Emulator::detachCE150() {
    if (!isCE150Attached()) return;
    m_mem.setCE150(nullptr);
    m_mem.clearPeripheralROM();
    if (m_mem.isRomLoaded()) coldReset();
}

void PC1500Emulator::setPaperFeedKey(bool pressed) {
    if (!isCE150Attached()) return;
    m_ce150.setPaperFeedKey(pressed);
    // CE-150 INT -> PC-1500 LH5811 IRQ input (IF bit 0)
    if (m_ce150.interruptRequest()) m_io.setIFBit(0x01);
}
int  PC1500Emulator::paperWidth() const  { return m_ce150.paperWidth(); }
int  PC1500Emulator::paperHeight() const { return m_ce150.paperHeight(); }
void PC1500Emulator::copyPaper(uint8_t *dest) const { m_ce150.copyPaper(dest); }
int  PC1500Emulator::paperPenRow() const { return m_ce150.penRow(); }
uint32_t PC1500Emulator::paperVersion() const { return m_ce150.paperVersion(); }
void PC1500Emulator::clearPaper() { m_ce150.clearPaper(); }

void PC1500Emulator::takeCassetteRecording(uint64_t *destination) {
    const auto &recording = m_io.cassetteRecording();
    std::copy(recording.begin(), recording.end(), destination);
    m_io.clearCassetteRecording();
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

    runCycles(cyclesToRun);

    // While loadProgram() is typing, run LOAD_TURBO times faster than real
    // time; shift the RTC base so normal pacing resumes afterwards.
    if (m_turbo) {
        if (m_keyQueue.empty()) {
            m_turbo = false;
        } else {
            uint64_t extra = cyclesToRun * (LOAD_TURBO - 1);
            runCycles(extra);
            m_cycleBase += extra;
        }
    }
}

void PC1500Emulator::runCycles(uint64_t cyclesToRun) {
    // Interrupts are generated inside the CPU: the LH5801's own polynomial
    // timer (vector FFFA, used by the ROM to wake HLT in the idle loop) and
    // the LH5811 INT line (vector FFF8, IF & MSK). There is NO periodic
    // interrupt from outside the CPU on a bare PC-1500.
    uint64_t ran = 0;
    while (ran < cyclesToRun) {
        if (!m_keyQueue.empty() && m_cpu.totalCycles >= m_keyReadyAt) {
            applyKeyEvents();
        }
        int cycles = 0;
        if (m_cpu.halted) {
            // Waiting in HLT for the timer: skip ahead in one go, but no
            // further than the next key event or time-pulse edge.
            uint64_t now = m_cpu.totalCycles;
            uint64_t limit = cyclesToRun - ran;
            if (!m_keyQueue.empty() && m_keyReadyAt > now)
                limit = std::min<uint64_t>(limit, m_keyReadyAt - now);
            if (m_nextTimePulse > now)
                limit = std::min<uint64_t>(limit, m_nextTimePulse - now);
            cycles = m_cpu.idleSkip((int)std::min<uint64_t>(limit, 1u << 24));
        }
        if (cycles == 0) {
            cycles = m_cpu.step();
            m_instructionCount++;
        }
        ran += (uint64_t)cycles;

        // PD1990AC time pulse on PB5: ~64 Hz square wave derived from the
        // cycle counter (1.3 MHz / 64 Hz / 2 = 10156). The ROM times the
        // cursor blink from it.
        if (m_cpu.totalCycles >= m_nextTimePulse) {
            m_timePulse = !m_timePulse;
            m_io.setTimePulse(m_timePulse);
            m_nextTimePulse += TIME_PULSE_HALF_PERIOD;
        }
    }
}

void PC1500Emulator::setKey(int col, int row, bool pressed) {
    m_keyQueue.push_back({KeyEvent::Matrix, col, row, pressed});
    if (m_keyQueue.size() == 1 && m_cpu.totalCycles >= m_keyReadyAt) {
        applyKeyEvents();
    }
}

void PC1500Emulator::applyKeyEvents() {
    // Apply the next queued event and hold that state for the minimum time
    // before the following event may be applied.
    const uint64_t ms = (uint64_t)(CPU_CLOCK_MHZ * 1000.0);  // cycles per ms
    KeyEvent ev = m_keyQueue.front();
    switch (ev.kind) {
    case KeyEvent::Matrix:
        m_keyQueue.pop_front();
        m_io.setKeyState(ev.col, ev.row, ev.pressed);
        m_keyReadyAt = m_cpu.totalCycles + (ev.pressed ? KEY_MIN_HOLD : KEY_MIN_GAP);
        break;
    case KeyEvent::OnKey:
        m_keyQueue.pop_front();
        setOnKey(ev.pressed);
        m_keyReadyAt = m_cpu.totalCycles + (ev.pressed ? 100 : 300) * ms;
        break;
    case KeyEvent::WaitIdle:
        // Wait until the ROM has finished processing (BUSY symbol off and
        // the CPU back in its HLT idle loop)
        if ((indicatorBits() & 0x01) || !m_cpu.halted) {
            m_keyReadyAt = m_cpu.totalCycles + 5 * ms;
        } else {
            m_keyQueue.pop_front();
            m_keyReadyAt = m_cpu.totalCycles + 30 * ms;
        }
        break;
    case KeyEvent::EnsureMode: {
        // col = wanted 764F bit (0x20 PRO, 0x40 RUN), row = attempts left
        uint8_t modeBits = (uint8_t)(indicatorBits() >> 8);
        m_keyQueue.pop_front();
        if (!(modeBits & ev.col) && ev.row > 0) {
            // Tap MODE (col 6, row 1), let it settle, check again
            m_keyQueue.push_front({KeyEvent::EnsureMode, ev.col, ev.row - 1, false});
            m_keyQueue.push_front({KeyEvent::WaitIdle, 0, 0, false});
            m_keyQueue.push_front({KeyEvent::Matrix, 6, 1, false});
            m_keyQueue.push_front({KeyEvent::Matrix, 6, 1, true});
        }
        m_keyReadyAt = m_cpu.totalCycles + 10 * ms;
        break;
    }
    }
}

// Character -> key (col, row) and whether the SHIFT latch is needed.
static bool keyForChar(char ch, int &col, int &row, bool &shift) {
    static const struct { char c; int col, row; bool shift; } table[] = {
        {'Q',6,5,0},{'W',1,5,0},{'E',4,5,0},{'R',5,5,0},{'T',7,5,0},{'Y',0,5,0},
        {'U',2,5,0},{'I',3,5,0},{'O',3,2,0},{'P',5,2,0},{'A',6,3,0},{'S',1,3,0},
        {'D',4,3,0},{'F',5,3,0},{'G',7,3,0},{'H',0,3,0},{'J',2,3,0},{'K',3,3,0},
        {'L',3,1,0},{'Z',6,6,0},{'X',1,6,0},{'C',4,6,0},{'V',5,6,0},{'B',7,6,0},
        {'N',0,6,0},{'M',2,6,0},
        {'0',2,7,0},{'1',2,0,0},{'2',0,0,0},{'3',7,0,0},{'4',2,1,0},{'5',0,1,0},
        {'6',7,1,0},{'7',2,2,0},{'8',0,2,0},{'9',7,2,0},
        {' ',5,7,0},{'.',1,0,0},{'-',1,1,0},{'+',4,0,0},{'*',4,1,0},{'/',4,2,0},
        {'=',5,0,0},{'(',3,6,0},{')',3,0,0},
        {',',1,1,1},{';',4,0,1},{':',4,1,1},{'?',4,2,1},{'@',5,0,1},{'<',3,6,1},
        {'>',3,0,1},{'^',5,7,1},{'!',1,4,1},{'"',4,4,1},{'#',5,4,1},{'$',7,4,1},
        {'%',2,4,1},{'&',3,4,1},
    };
    bool lower = (ch >= 'a' && ch <= 'z');
    char up = lower ? (char)(ch - 'a' + 'A') : ch;
    for (const auto &k : table) {
        if (k.c == up) {
            col = k.col; row = k.row;
            shift = k.shift || lower;   // SHIFT + letter types lower case
            return true;
        }
    }
    return false;
}

void PC1500Emulator::enqueueText(const std::string &text) {
    for (char ch : text) {
        if (ch == '\r') continue;
        if (ch == '\n') {
            m_keyQueue.push_back({KeyEvent::Matrix, 3, 7, true});    // ENTER
            m_keyQueue.push_back({KeyEvent::Matrix, 3, 7, false});
            m_keyQueue.push_back({KeyEvent::WaitIdle, 0, 0, false});
            continue;
        }
        int col, row; bool shift;
        if (!keyForChar(ch, col, row, shift)) continue;              // not typeable
        if (shift) {
            m_keyQueue.push_back({KeyEvent::Matrix, 0, 4, true});    // SHIFT latch
            m_keyQueue.push_back({KeyEvent::Matrix, 0, 4, false});
        }
        m_keyQueue.push_back({KeyEvent::Matrix, col, row, true});
        m_keyQueue.push_back({KeyEvent::Matrix, col, row, false});
    }
}

void PC1500Emulator::typeText(const std::string &text) {
    enqueueText(text);
}

void PC1500Emulator::runProgram() {
    if (!romLoaded()) return;
    m_keyQueue.push_back({KeyEvent::WaitIdle, 0, 0, false});
    m_keyQueue.push_back({KeyEvent::Matrix, 6, 2, true});    // CL clears the prompt or error.
    m_keyQueue.push_back({KeyEvent::Matrix, 6, 2, false});
    m_keyQueue.push_back({KeyEvent::WaitIdle, 0, 0, false});
    m_keyQueue.push_back({KeyEvent::EnsureMode, 0x40, 3, false});
    enqueueText("RUN\n");
}

int PC1500Emulator::loadProgram(const std::string &source) {
    if (!m_mem.isRomLoaded()) return 0;
    // ON clears an error or the NEW0? prompt; PRO mode; NEW0 wipes and
    // initialises program memory; then each line; finally RUN mode.
    m_keyQueue.push_back({KeyEvent::WaitIdle, 0, 0, false});   // e.g. CE-150 init
    m_keyQueue.push_back({KeyEvent::OnKey, 0, 0, true});
    m_keyQueue.push_back({KeyEvent::OnKey, 0, 0, false});
    m_keyQueue.push_back({KeyEvent::WaitIdle, 0, 0, false});
    m_keyQueue.push_back({KeyEvent::EnsureMode, 0x20, 3, false});
    enqueueText("NEW0\n");
    int lines = 0;
    size_t pos = 0;
    while (pos <= source.size()) {
        size_t nl = source.find('\n', pos);
        std::string line = source.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = (nl == std::string::npos) ? source.size() + 1 : nl + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos) continue;
        line = line.substr(start);
        if (line[0] < '0' || line[0] > '9') continue;   // only numbered lines
        // Upper-case everything outside string literals
        bool inString = false;
        for (char &c : line) {
            if (c == '"') inString = !inString;
            else if (!inString && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        }
        enqueueText(line + "\n");
        lines++;
    }
    m_keyQueue.push_back({KeyEvent::EnsureMode, 0x40, 3, false});
    m_turbo = true;
    return lines;
}

bool PC1500Emulator::isTyping() const { return !m_keyQueue.empty(); }

void PC1500Emulator::setOnKey(bool pressed) {
    // ON is wired to LH5811 PB7: its level is readable in OPB bit 7, and the
    // rising edge latches IF bit 1 (the ROM acknowledges with ANI #(F00B)).
    // It is also what restarts the CPU after OFF (power-down).
    if (pressed && !m_io.onKeyPressed()) {
        m_io.setIFBit(0x02);
        m_cpu.powerOn();
    }
    m_io.setOnKey(pressed);
}

void PC1500Emulator::clearAllKeys() {
    m_keyQueue.clear();
    m_turbo = false;
    m_io.clearAllKeys();
}

void PC1500Emulator::releaseHeldKeys() {
    // Release the matrix and the ON key, but keep queued typing
    // (queued presses carry their own releases).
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
    if (m_cpu.offMode) return;   // powered down by OFF: LCD is dark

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

bool PC1500Emulator::isPoweredOff() const { return m_cpu.offMode; }

uint16_t PC1500Emulator::indicatorBits() const {
    if (m_cpu.offMode) return 0;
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
