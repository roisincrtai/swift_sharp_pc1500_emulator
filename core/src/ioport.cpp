// ioport.cpp - LH5811 I/O Port Controller emulation
// Behavior verified against PockEmul's LH5810/PC-1500 implementation.
#include "ioport.h"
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
    case 0x0A: return m_MSK;
    case 0x0B: return m_IF;     // plain read; ROM clears bits via ANI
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
        if (m_timePulse) v |= 0x20; else v &= ~0x20;
        if (m_onKeyPressed) v |= 0x80; else v &= ~0x80;
        return v;
    }
    default: return 0x00;       // F000-F004: unused / write-only
    }
}

void IOPort::write(uint16_t addr, uint8_t data) {
    switch (addr & 0x0F) {
    case 0x04: break;           // Divider reset
    case 0x05: m_U = data; break;
    case 0x06: m_L = data; break;
    case 0x07: m_F = data; break;
    case 0x08: m_OPC = data; break;
    case 0x09: m_G = data; break;
    case 0x0A: m_MSK = data; break;
    case 0x0B: m_IF = data; break;
    case 0x0C: m_DDA = data; break;  // keyboard strobe pattern
    case 0x0D: m_DDB = data; break;
    case 0x0E: m_OPA = data; break;
    case 0x0F: m_OPB = data; break;
    default: break;
    }
}
