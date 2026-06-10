// ioport.cpp - LH5811 I/O Port Controller emulation
// Handles keyboard scanning via PA0-PA7 strobe and IN0-IN7 read
#include "ioport.h"
#include <cstring>

IOPort::IOPort()
    : m_portA(0xFF), m_portB(0xFF), m_portC(0x00), m_portF(0x00),
      m_portC2(0x00), m_G(0x00), m_MSK(0x00), m_IF(0x00),
      m_ddrA(0x00), m_ddrB(0x00),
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
    // LH5811 register map (per ASMIO.txt):
    // F000: Port A data         F008: Port C secondary (timer/buzzer)
    // F001: Port B data         F009: G Register (interrupt timing)
    // F002: Port C data         F00A: MSK Register (interrupt mask)
    // F003: Port F (control)    F00B: IF Register (interrupt flags)
    // F004: Divider Reset       F00C: Port A DDR
    // F005: U register output   F00D: Port B DDR
    // F006: Serial transfer     F00E: Port A data readback
    // F007: Load divider        F00F: Port B data readback
    switch (addr & 0x0F) {
    case 0x00: return m_portA;
    case 0x01:
        // Port B read: ON key is wired to PB7 as an input.
        return m_onKeyPressed ? (m_portB & ~0x80) : m_portB;
    case 0x02: return m_portC;
    case 0x03: return m_portF;
    case 0x04: return 0x00;       // Divider Reset (write-only)
    case 0x05: return 0x00;       // U register output (write-only)
    case 0x06: return 0x00;       // Serial transfer
    case 0x07: return 0x00;       // Load divider (write-only)
    case 0x08: return m_portC2;   // Port C secondary
    case 0x09: return m_G;        // G Register
    case 0x0A: return m_MSK;      // MSK Register
    case 0x0B: {
        // IF Register: reading clears it (read-and-clear behavior)
        uint8_t val = m_IF;
        m_IF = 0;
        return val;
    }
    case 0x0C: return m_ddrA;     // Port A DDR
    case 0x0D: return m_ddrB;     // Port B DDR
    case 0x0E: return m_portA;    // Port A data readback
    case 0x0F: return m_portB;    // Port B data readback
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
    case 0x04:
        // Divider Reset — write clears the prescaler
        break;
    case 0x05:
        // U register output (shift register for serial)
        break;
    case 0x06:
        // Serial transfer
        break;
    case 0x07:
        // Load divider to register F
        break;
    case 0x08:
        m_portC2 = data; // Port C secondary (timer control, buzzer)
        break;
    case 0x09:
        m_G = data;      // G Register (interrupt timing interval)
        break;
    case 0x0A:
        m_MSK = data;    // MSK Register (interrupt mask)
        break;
    case 0x0B:
        m_IF = data;     // IF Register (interrupt flags)
        break;
    case 0x0C:
        m_ddrA = data;   // Port A DDR
        break;
    case 0x0D:
        m_ddrB = data;   // Port B DDR
        break;
    }
}
