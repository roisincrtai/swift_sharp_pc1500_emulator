// memory.h - PC-1500 memory bus emulation
// Handles the full memory map: ROM, RAM, display buffer, I/O ports
#ifndef MEMORY_H
#define MEMORY_H

#include <cstdint>
#include <cstring>
#include <cstddef>

class IOPort;
class CE150;

// PC-1500 Memory Map (ME0 area):
//   0000-3FFF  Option module (CE-159 ROM/RAM, CE-160)
//   4000-47FF  Standard user RAM (2KB)
//   4800-4FFF  CE-151 option RAM (4KB with 4800-57FF)
//   5000-5FFF  CE-155 option RAM
//   6000-6FFF  Option RAM
//   7000-75FF  (reserved / not used)
//   7600-76FF  LCD display buffer (chips 1,3)
//   7700-77FF  LCD display buffer (chips 2,4)
//   7800-7BFF  System RAM (1KB, mirrored at 7C00-7FFF)
//   8000-BFFF  CE-150/CE-158 peripheral ROM (16KB)
//   C000-FFFF  System ROM (16KB)
//
// ME1 area (separate I/O space, NOT a mirror of ME0):
//   B000-B00F  CE-150 printer I/O (LH5810), when a CE-150 is attached
//   F000-F00F  PC-1500 I/O port (LH5811)
//   All other ME1 addresses read FFH (open bus); writes are ignored.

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

    // Load system ROM image (maps to C000-FFFF)
    bool loadROM(const char *filename);

    // Load option module ROM (maps to 0000-3FFF)
    // Handles CE-158 raw dumps (strips 0x1C-byte header) and clean ROMs
    bool loadOptionModule(const char *filename);

    // Check if a buffer is a CE-158 raw dump (has BCOM header)
    static bool isCE158Dump(const uint8_t *data, size_t size);

    // Check if data is an option module ROM (starts with 0x55 marker)
    static bool isOptionModuleROM(const uint8_t *data, int size);
    static bool isPC1500SystemROM(const uint8_t *data, int size);

    // Load CE-158/CE-150 peripheral ROM (maps to 8000-BFFF)
    bool loadPeripheralROM(const char *filename);

    // Auto-detect and load: system ROM, peripheral ROM, or option module
    // Returns: 1=system ROM, 2=option module, 3=peripheral ROM, 0=error,
    //          4=CE-150 printer ROM (loaded at A000-BFFF; the caller attaches
    //          the CE-150 device with setCE150())
    int loadAuto(const char *filename);

    // CE-150 printer: when set, ME1 B000-B00F is routed to its LH5810
    void setCE150(CE150 *ce) { m_ce150 = ce; }
    // CPU PV flip-flop (expansion bank select), read to decode the CE-150
    void setPVSource(const bool *pv) { m_pv = pv; }
    CE150 *ce150() const { return m_ce150; }

    // Remove any peripheral ROM from 8000-BFFF
    void clearPeripheralROM();

    // Direct access to display buffer for LCD rendering
    const uint8_t* displayBuffer() const { return m_displayBuf; }

    // Clear display buffer only
    void clearDisplayBuffer() { memset(m_displayBuf, 0, sizeof(m_displayBuf)); }

    // Clear ALL volatile state (RAM, display buffer) for full reset
    void clearAll();

    // Set I/O port handler
    void setIOPort(IOPort *port) { m_ioPort = port; }

    // ROM loaded status
    bool isRomLoaded() const { return m_romLoaded; }

    // Direct RAM access for debugging
    uint8_t* userRAM() { return m_userRAM; }
    uint8_t* systemRAM() { return m_systemRAM; }

private:
    // User RAM: 4000-75FF (expansion area, 13.5KB max)
    uint8_t m_userRAM[0x3600];     // 0x7600 - 0x4000 = 0x3600

    // Display buffer: 7600-77FF (512 bytes, 4-bit per nybble SC882G)
    uint8_t m_displayBuf[0x200];

    // System RAM: 7800-7BFF (1KB, mirrored at 7C00-7FFF)
    uint8_t m_systemRAM[0x400];

    // System ROM: C000-FFFF (16KB)
    uint8_t m_rom[0x4000];
    bool    m_romLoaded;

    // CE-150/CE-158 peripheral ROM: 8000-BFFF (16KB)
    uint8_t m_peripheralROM[0x4000];
    bool    m_peripheralROMLoaded;

    // Option module RAM/ROM: 0000-3FFF
    uint8_t m_optionRAM[0x4000];

    // I/O port handler
    IOPort *m_ioPort;

    // Attached CE-150 printer (nullptr when not connected)
    CE150 *m_ce150;
    const bool *m_pv;
};

#endif // MEMORY_H
