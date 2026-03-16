// memory.h - PC-1500 memory bus emulation
// Handles the full memory map: ROM, RAM, display buffer, I/O ports
#ifndef MEMORY_H
#define MEMORY_H

#include <cstdint>
#include <cstring>
#include <functional>

class IOPort;

// PC-1500 Memory Map (ME0 area):
//   0000-3FFF  Option module (CE-159 ROM/RAM, CE-160)
//   4000-47FF  Standard user RAM (2KB)
//   4800-4FFF  CE-151 option RAM (4KB with 4800-57FF)
//   5000-5FFF  CE-155 option RAM
//   6000-6FFF  Option RAM
//   7000-75FF  (reserved / not used)
//   7600-76FF  LCD display buffer (chips 1,3)
//   7700-77FF  LCD display buffer (chips 2,4)
//   7800-7BFF  System RAM (1.5KB + stack)
//   C000-FFFF  System ROM (16KB)
//
// ME1 area:
//   B000-B0FF  CE-150 I/O port
//   D000-D00F  CE-158 I/O port
//   F000-F00F  PC-1500 I/O port (LH5811)

class Memory {
public:
    Memory();
    ~Memory() = default;

    // ME0 access (main memory)
    uint8_t readME0(uint16_t addr);
    void    writeME0(uint16_t addr, uint8_t data);

    // ME1 access (I/O port area)
    uint8_t readME1(uint16_t addr);
    void    writeME1(uint16_t addr, uint8_t data);

    // Load ROM image
    bool loadROM(const char *filename);

    // Direct access to display buffer for LCD rendering
    const uint8_t* displayBuffer() const { return m_displayBuf; }

    // Clear display buffer (used when loading a new ROM)
    void clearDisplayBuffer() { memset(m_displayBuf, 0, sizeof(m_displayBuf)); }

    // Set I/O port handler
    void setIOPort(IOPort *port) { m_ioPort = port; }

    // ROM loaded status
    bool isRomLoaded() const { return m_romLoaded; }

    // Direct RAM access for debugging
    uint8_t* userRAM() { return m_userRAM; }
    uint8_t* systemRAM() { return m_systemRAM; }

private:
    // User RAM: 4000-47FF (2KB standard) + expansion up to 67FF
    uint8_t m_userRAM[0x8000];     // 0000-7FFF mapped (32KB covers all user area)

    // Display buffer: 7600-77FF (512 bytes, 4-bit per nybble SC882G)
    uint8_t m_displayBuf[0x200];

    // System RAM: 7800-7BFF (1KB)
    uint8_t m_systemRAM[0x800];

    // System ROM: C000-FFFF (16KB)
    uint8_t m_rom[0x4000];
    bool    m_romLoaded;

    // Option module RAM: 0000-3FFF
    uint8_t m_optionRAM[0x4000];

    // I/O port handler
    IOPort *m_ioPort;
};

#endif // MEMORY_H
