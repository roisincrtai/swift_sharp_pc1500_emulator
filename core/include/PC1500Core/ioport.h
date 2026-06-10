// ioport.h - LH5811 I/O Port Controller emulation
// Handles keyboard scanning and peripheral I/O
#ifndef IOPORT_H
#define IOPORT_H

#include <cstdint>

class IOPort {
public:
    IOPort();
    ~IOPort() = default;

    // Register read/write (addresses 0x00-0x0F relative to F000)
    uint8_t read(uint16_t addr);
    void    write(uint16_t addr, uint8_t data);

    // Keyboard matrix state: 16 columns x 8 rows (IN0-IN7)
    // Columns 0-7 scanned via PA0-PA7, columns 8-15 scanned via PB0-PB7
    // keyMatrix[col] bit N = row N key pressed
    void setKeyState(int col, int row, bool pressed);
    void clearAllKeys();

    // Port A output (key strobe)
    uint8_t portA() const { return m_portA; }

    // Read key input based on current strobe
    uint8_t readKeyInput() const;

    // ON key state (directly wired to PB7)
    void setOnKey(bool pressed) { m_onKeyPressed = pressed; }
    bool onKeyPressed() const { return m_onKeyPressed; }

    // IF register access (for timer interrupt signaling)
    void setIFBit(uint8_t bit) { m_IF |= bit; }
    void clearIFBit(uint8_t bit) { m_IF &= ~bit; }
    uint8_t getIF() const { return m_IF; }

private:
    // LH5811 internal registers
    // F000-F003: Data ports
    uint8_t m_portA;    // F000: PA0-PA7 output (key strobe)
    uint8_t m_portB;    // F001: PB0-PB7
    uint8_t m_portC;    // F002: PC0-PC7 (timer control etc.)
    uint8_t m_portF;    // F003: Control register
    // F004: Divider Reset (write-only, no storage needed)
    // F005: U register output (write-only)
    // F006: Serial transfer
    // F007: Load divider to register F
    // F008-F00F: Additional control/status registers
    uint8_t m_portC2;   // F008: Port C secondary (timer control, buzzer)
    uint8_t m_G;        // F009: G Register (bits 0-2 = interrupt timing interval)
    uint8_t m_MSK;      // F00A: MSK Register (interrupt mask, default 0x0A)
    uint8_t m_IF;       // F00B: IF Register (interrupt flags: bit0=timer, bit1=serial)
    // F00C-F00D: Data direction registers
    uint8_t m_ddrA;     // F00C: Port A data direction
    uint8_t m_ddrB;     // F00D: Port B data direction

    // Keyboard matrix: 16 columns x 8 rows
    // Cols 0-7 driven by PA0-PA7, cols 8-15 driven by PB0-PB7
    uint8_t m_keyMatrix[16];

    bool m_onKeyPressed;
};

#endif // IOPORT_H
