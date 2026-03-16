// memory.cpp - PC-1500 memory bus implementation
#include "memory.h"
#include "ioport.h"
#include <QFile>

Memory::Memory() : m_romLoaded(false), m_ioPort(nullptr) {
    memset(m_userRAM, 0, sizeof(m_userRAM));
    memset(m_displayBuf, 0, sizeof(m_displayBuf));
    memset(m_systemRAM, 0, sizeof(m_systemRAM));
    memset(m_rom, 0xFF, sizeof(m_rom));  // Uninitialized ROM reads as 0xFF
    memset(m_optionRAM, 0, sizeof(m_optionRAM));
}

uint8_t Memory::readME0(uint16_t addr) {
    // Memory Map I (ME0 area):
    if (addr < 0x4000) {
        // Option module area (CE-159 ROM/RAM, CE-160)
        return m_optionRAM[addr];
    }
    else if (addr < 0x7600) {
        // User RAM area: 4000-47FF standard, 4800-75FF expansion
        return m_userRAM[addr - 0x4000];
    }
    else if (addr < 0x7800) {
        // Display buffer: 7600-77FF
        return m_displayBuf[addr - 0x7600];
    }
    else if (addr < 0x8000) {
        // System RAM: 7800-7BFF (and mirrors 7C00-7FFF)
        return m_systemRAM[addr & 0x07FF];
    }
    else if (addr >= 0xC000) {
        // System ROM: C000-FFFF (16KB)
        return m_rom[addr - 0xC000];
    }
    else {
        // 8000-BFFF: CE-150/CE-158 ROM area (not mapped without option)
        return 0xFF;
    }
}

void Memory::writeME0(uint16_t addr, uint8_t data) {
    if (addr < 0x4000) {
        // Option module RAM
        m_optionRAM[addr] = data;
    }
    else if (addr < 0x7600) {
        // User RAM
        m_userRAM[addr - 0x4000] = data;
    }
    else if (addr < 0x7800) {
        // Display buffer (writable)
        m_displayBuf[addr - 0x7600] = data;
    }
    else if (addr < 0x8000) {
        // System RAM
        m_systemRAM[addr & 0x07FF] = data;
    }
    // ROM area (C000-FFFF) is not writable - writes are silently ignored
}

uint8_t Memory::readME1(uint16_t addr) {
    // ME1 area: I/O ports
    if (addr >= 0xF000 && addr <= 0xF00F && m_ioPort) {
        return m_ioPort->read(addr & 0x0F);
    }
    // B000-B0FF: CE-150 I/O (not implemented)
    // D000-D00F: CE-158 I/O (not implemented)
    return 0xFF;
}

void Memory::writeME1(uint16_t addr, uint8_t data) {
    if (addr >= 0xF000 && addr <= 0xF00F && m_ioPort) {
        m_ioPort->write(addr & 0x0F, data);
    }
}

bool Memory::loadROM(const char *filename) {
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QByteArray data = file.readAll();
    file.close();

    if (data.size() > (int)sizeof(m_rom)) {
        return false;
    }

    // ROM is loaded at C000-FFFF
    // If the ROM image is 16KB, load at the start
    // If smaller, load at the end (so reset vector at FFFE/FFFF is correct)
    int offset = sizeof(m_rom) - data.size();
    memcpy(m_rom + offset, data.constData(), data.size());
    m_romLoaded = true;
    return true;
}
