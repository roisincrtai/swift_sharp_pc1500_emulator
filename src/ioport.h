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

private:
    // LH5811 internal registers (data ports 0x00-0x03)
    uint8_t m_portA;    // PA0-PA7 output (key strobe)
    uint8_t m_portB;    // PB0-PB7
    uint8_t m_portC;    // PC0-PC7 (timer control etc.)
    uint8_t m_portF;    // Control register

    // LH5811 data direction registers (0x08-0x0B)
    uint8_t m_ddrA;     // Port A data direction
    uint8_t m_ddrB;     // Port B data direction
    uint8_t m_ddrC;     // Port C data direction
    uint8_t m_ddrF;     // Port F data direction (control)

    // Keyboard matrix: 16 columns x 8 rows
    // Cols 0-7 driven by PA0-PA7, cols 8-15 driven by PB0-PB7
    uint8_t m_keyMatrix[16];

    bool m_onKeyPressed;
};

#endif // IOPORT_H
