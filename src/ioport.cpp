// ioport.cpp - LH5811 I/O Port Controller emulation
// Handles keyboard scanning via PA0-PA7 strobe and IN0-IN7 read
#include "ioport.h"
#include <cstring>

IOPort::IOPort()
    : m_portA(0xFF), m_portB(0xFF), m_portC(0x00), m_portF(0x00),
      m_ddrA(0x00), m_ddrB(0x00), m_ddrC(0x00), m_ddrF(0x00),
      m_onKeyPressed(false)
{
    memset(m_keyMatrix, 0, sizeof(m_keyMatrix));
}

void IOPort::setKeyState(int col, int row, bool pressed) {
    if (col < 0 || col > 15 || row < 0 || row > 7) return;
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
    // The CPU drives column strobes low (active low) and reads IN0-IN7.
    // PA0-PA7 drive columns 0-7, PB0-PB7 drive columns 8-15.
    // The ROM scans by writing different values to PA and PB, then
    // executing ITA to read which rows have keys pressed.
    uint8_t result = 0xFF;  // Pull-up, high when no key pressed

    // Check PA0-PA7 for columns 0-7
    for (int col = 0; col < 8; col++) {
        if (!(m_portA & (1 << col))) {
            result &= ~m_keyMatrix[col];
        }
    }

    // Check PB0-PB7 for columns 8-15
    for (int col = 0; col < 8; col++) {
        if (!(m_portB & (1 << col))) {
            result &= ~m_keyMatrix[8 + col];
        }
    }

    return result;
}

uint8_t IOPort::read(uint16_t addr) {
    // LH5811 register map (relative to F000):
    // 0x00: Port A data        0x08: Port A DDR
    // 0x01: Port B data        0x09: Port B DDR
    // 0x02: Port C data        0x0A: Port C DDR
    // 0x03: Port F (control)   0x0B: Port F DDR
    switch (addr & 0x0F) {
    case 0x00: return m_portA;
    case 0x01:
        // Port B read: ON key is wired to PB7 as an input.
        // PB0-PB6 are used as column strobes for keyboard cols 8-14.
        // PB7 is not used as a column strobe; it reflects the ON key state.
        return m_onKeyPressed ? (m_portB & ~0x80) : m_portB;
    case 0x02: return m_portC;
    case 0x03: return m_portF;
    case 0x08: return m_ddrA;
    case 0x09: return m_ddrB;
    case 0x0A: return m_ddrC;
    case 0x0B: return m_ddrF;
    default: return 0xFF;
    }
}

void IOPort::write(uint16_t addr, uint8_t data) {
    switch (addr & 0x0F) {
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
    case 0x08: m_ddrA = data; break;
    case 0x09: m_ddrB = data; break;
    case 0x0A: m_ddrC = data; break;
    case 0x0B: m_ddrF = data; break;
    }
}
