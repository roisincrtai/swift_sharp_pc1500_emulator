// ioport.cpp - LH5811 I/O Port Controller emulation
// Handles keyboard scanning via PA0-PA7 strobe and IN0-IN7 read
#include "ioport.h"
#include <cstring>

IOPort::IOPort()
    : m_portA(0xFF), m_portB(0xFF), m_portC(0x00), m_portF(0x00),
      m_onKeyPressed(false)
{
    memset(m_keyMatrix, 0, sizeof(m_keyMatrix));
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
    // The CPU drives PA0-PA7 low one at a time (strobe)
    // and reads back which keys are pressed on IN0-IN7
    uint8_t result = 0xFF;  // Pull-up, high when no key pressed

    // Check which PA lines are driven low (active low strobe)
    for (int col = 0; col < 8; col++) {
        if (!(m_portA & (1 << col))) {
            // This column is being scanned (driven low)
            // Return which rows have keys pressed (active low)
            result &= ~m_keyMatrix[col];
        }
    }

    // PB7 is the ON key input
    if (m_onKeyPressed) {
        result &= ~0x80;  // ON key active low on bit 7
    }

    return result;
}

uint8_t IOPort::read(uint16_t addr) {
    // LH5811 register map (relative to F000):
    // 0x00: Port A data
    // 0x01: Port B data
    // 0x02: Port C data
    // 0x03: Port F (control)
    switch (addr & 0x03) {
    case 0x00: return m_portA;
    case 0x01:
        // Port B read includes key input on PB7 (ON key)
        return m_onKeyPressed ? (m_portB & ~0x80) : m_portB;
    case 0x02: return m_portC;
    case 0x03: return m_portF;
    default: return 0xFF;
    }
}

void IOPort::write(uint16_t addr, uint8_t data) {
    switch (addr & 0x03) {
    case 0x00:
        m_portA = data;  // Key strobe output
        break;
    case 0x01:
        m_portB = data;
        break;
    case 0x02:
        m_portC = data;  // Timer control, buzzer, etc.
        break;
    case 0x03:
        m_portF = data;  // Control register
        break;
    }
}
