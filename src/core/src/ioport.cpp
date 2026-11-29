// ioport.cpp - LH5811 I/O Port Controller emulation
// Behavior verified against PockEmul's LH5810/PC-1500 implementation.
#include "ioport.h"
#include <algorithm>
#include <cmath>
#include <cstring>

IOPort::IOPort()
    : m_U(0), m_L(0), m_F(0), m_OPC(0), m_G(0), m_MSK(0), m_IF(0),
      m_DDA(0), m_DDB(0), m_OPA(0), m_OPB(0),
      m_onKeyPressed(false), m_timePulse(false)
{
    memset(m_keyMatrix, 0, sizeof(m_keyMatrix));
}

void IOPort::reset() {
    m_U = m_L = m_F = m_OPC = m_G = m_MSK = m_IF = 0;
    m_DDA = m_DDB = m_OPA = m_OPB = 0;
    m_timePulse = false;
    m_dividerReset = m_txReadyAt = 0;
    setCassetteInputOpen(false);
    m_stoppedReadPosition = 0;
    m_recordingActive = false;
    m_transmitted.clear();
    clearAllKeys();
}

void IOPort::setKeyState(int col, int row, bool pressed) {
    if (col < 0 || col > 7 || row < 0 || row > 7) return;
    if (pressed) {
        m_keyMatrix[col] |= (1 << row);
    } else {
        m_keyMatrix[col] &= ~(1 << row);
    }
}

void IOPort::clearAllKeys() {
    memset(m_keyMatrix, 0, sizeof(m_keyMatrix));
    m_onKeyPressed = false;
}

uint8_t IOPort::readKeyInput() const {
    // Strobe is ACTIVE HIGH on DDA bits; result is INVERTED (idle = 1).
    uint8_t data = 0;
    for (int col = 0; col < 8; col++) {
        if (m_DDA & (1 << col)) {
            data |= m_keyMatrix[col];
        }
    }
    return data ^ 0xFF;
}

uint8_t IOPort::read(uint16_t addr) {
    switch (addr & 0x0F) {
    case 0x05: return m_U;
    case 0x06: return m_L;
    case 0x07: return m_F;
    case 0x08: return m_OPC;
    case 0x09: return m_G;
    case 0x0A: {
        // CL1 is the cassette demodulation clock, fed by the divider.
        const bool clock = m_cassetteInputOpen &&
            (cycles() - m_dividerReset) % cassetteBitCycles >= cassetteBitCycles / 2;
        return m_MSK | (clock ? 0x80 : 0);
    }
    case 0x0B: {
        const bool transmitDone = (m_F & 0x40) && cycles() >= m_txReadyAt;
        return m_IF | (transmitDone ? 0x08 : 0);
    }
    case 0x0C: return m_DDA;
    case 0x0D: return m_DDB;
    case 0x0E: return m_OPA;
    case 0x0F: {
        // OPB with live input bits:
        //   bit7 = ON key (1 = pressed), bit5 = PD1990AC time pulse,
        //   bit3 = export model (1), bit4 = GND (0)
        uint8_t v = m_OPB;
        v |= 0x08;
        v &= ~0x10;
        if (m_cassetteInputOpen) {
            if (cassetteInput()) v |= 0x04; else v &= ~0x04;
        }
        if (m_timePulse) v |= 0x20; else v &= ~0x20;
        if (m_onKeyPressed) v |= 0x80; else v &= ~0x80;
        return v;
    }
    default: return 0x00;       // F000-F004: unused / write-only
    }
}

void IOPort::write(uint16_t addr, uint8_t data) {
    switch (addr & 0x0F) {
    case 0x04: m_dividerReset = cycles(); break;
    case 0x05: m_U = data; break;
    case 0x06: writeSerial(data); break;
    case 0x07: writeModulation(data); break;
    case 0x08: m_OPC = data; break;
    case 0x09: m_G = data; break;
    case 0x0A: m_MSK = data & 0x0F; break;
    case 0x0B: m_IF = data & 0x03; break;
    case 0x0C: m_DDA = data; break;  // keyboard strobe pattern
    case 0x0D: m_DDB = data; break;
    case 0x0E: m_OPA = data; break;
    case 0x0F: m_OPB = data; break;
    default: break;
    }
}

void IOPort::setCassetteEnabled(bool enabled) {
    m_cassetteEnabled = enabled;
    if (!enabled) {
        stopCassetteRead();
        m_recordingActive = false;
        m_transmitted.clear();
    }
}

void IOPort::setCassetteInputOpen(bool open) {
    if (m_cassetteInputOpen && !open) stopCassetteRead();
    m_cassetteInputOpen = open;
}

void IOPort::stopCassetteRead() {
    m_stoppedReadPosition = cassetteReadPosition();
    m_cassetteStarted = false;
}

void IOPort::mountCassette(const float *samples, int count, double sampleRate) {
    m_tape.clear();
    m_cassetteStarted = false;
    m_stoppedReadPosition = 0;
    if (!samples || count <= 0 || !std::isfinite(sampleRate) || sampleRate <= 0) return;
    m_tape.resize(count);
    m_samplesPerCycle = sampleRate / 1'300'000;

    float peak = 0;
    for (int i = 0; i < count; ++i) peak = std::max(peak, std::abs(samples[i]));
    const float hysteresis = std::clamp(peak * 0.06f, 0.00001f, 0.005f);

    float base = samples[0] * 0.005f;
    float previous = samples[0] - base;
    bool high = previous > hysteresis;
    for (int i = 1; i < count; ++i) {
        base += (samples[i] - base) * 0.005f;
        const float signal = samples[i] - base;
        const float threshold = high ? -hysteresis : hysteresis;
        uint8_t phase = 0;
        if (high ? signal < threshold : signal > threshold) {
            // Interpolate the crossing between WAV samples before the ROM measures the pulse.
            const float crossing = (threshold - previous) / (signal - previous);
            phase = static_cast<uint8_t>(std::clamp(crossing, 0.0f, 1.0f) * cassettePhaseMask);
            high = !high;
        }
        m_tape[i - 1] = (high ? cassetteHighBit : 0) | phase;
        previous = signal;
    }
    m_tape.back() = high ? cassetteHighBit : 0;
}

double IOPort::cassetteReadPosition() const {
    if (!m_cassetteStarted) return m_stoppedReadPosition;
    return std::min(1.0, cassetteSampleOffset() / m_tape.size());
}

bool IOPort::cassetteIsReading() const {
    return m_cassetteStarted && cassetteSampleOffset() < m_tape.size();
}

bool IOPort::cassetteInput() {
    if (!m_cassetteEnabled || m_tape.empty()) return false;
    if (!m_cassetteStarted) {
        m_cassetteStarted = true;
        m_playStart = cycles();
    }
    const auto offset = cassetteSampleOffset();
    if (offset >= m_tape.size()) return false;
    const auto index = static_cast<size_t>(offset);
    const uint8_t sample = m_tape[index];
    const bool endingLevel = (sample & cassetteHighBit) != 0;
    const bool beforeEdge = (offset - index) * cassettePhaseMask < (sample & cassettePhaseMask);
    return endingLevel != beforeEdge;
}

void IOPort::writeModulation(uint8_t data) {
    const auto now = cycles();
    if ((data & 0x40) && !(m_F & 0x40)) {
        m_txReadyAt = now;
        m_recordingActive = m_cassetteEnabled;
        m_recordStart = now;
        m_transmitted.clear();
    } else if (!(data & 0x40) && (m_F & 0x40)) {
        if (m_recordingActive && !m_transmitted.empty())
            m_recording.swap(m_transmitted);
        m_recordingActive = false;
        m_transmitted.clear();
    }
    m_F = data;
}

void IOPort::writeSerial(uint8_t data) {
    m_L = data;
    if (!(m_F & 0x40)) return;
    const auto now = cycles();
    m_txReadyAt = now + 11 * cassetteBitCycles;
    if (!m_recordingActive) return;
    if (now - m_recordStart > maxCassetteCycles || m_transmitted.size() >= 65536) {
        m_recordingActive = false;
        m_transmitted.clear();
        return;
    }
    m_transmitted.push_back(((now - m_recordStart) << 8) | data);
}
