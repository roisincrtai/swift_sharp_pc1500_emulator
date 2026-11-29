// memory.cpp - PC-1500 memory bus implementation
#include "memory.h"
#include "ioport.h"
#include "ce150.h"
#include <fstream>
#include <vector>

// Read an entire binary file. Returns empty vector on failure.
static std::vector<uint8_t> readFile(const char *filename) {
    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return {};
    std::streamsize size = file.tellg();
    if (size <= 0) return {};
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> data((size_t)size);
    if (!file.read(reinterpret_cast<char *>(data.data()), size)) return {};
    return data;
}

Memory::Memory() : m_romLoaded(false), m_peripheralROMLoaded(false), m_ioPort(nullptr), m_ce150(nullptr), m_pv(nullptr) {
    clearAll();
    memset(m_rom, 0xFF, sizeof(m_rom));
    memset(m_peripheralROM, 0xFF, sizeof(m_peripheralROM));
}

void Memory::clearAll() {
    memset(m_userRAM, 0, sizeof(m_userRAM));
    memset(m_displayBuf, 0, sizeof(m_displayBuf));
    memset(m_systemRAM, 0, sizeof(m_systemRAM));
    memset(m_optionRAM, 0, sizeof(m_optionRAM));
}

uint8_t Memory::readME0(uint16_t addr) {
    if (addr < 0x4000) {
        return m_optionRAM[addr];
    }
    else if (addr < 0x7000) {
        return m_userRAM[addr - 0x4000];
    }
    else if (addr < 0x7600) {
        // 7000-75FF mirrors the LCD display buffer (the SC882G driver
        // chips respond to this whole range): addr -> 7600 + (addr & 1FF).
        // The ROM's character renderer writes pixels through 74xx!
        return m_displayBuf[addr & 0x01FF];
    }
    else if (addr < 0x7800) {
        return m_displayBuf[addr - 0x7600];
    }
    else if (addr < 0x8000) {
        // System RAM: 7800-7BFF (1KB), mirrored at 7C00-7FFF
        return m_systemRAM[addr & 0x03FF];
    }
    else if (addr >= 0xC000) {
        return m_rom[addr - 0xC000];
    }
    else {
        // Peripheral ROM: 8000-BFFF. The CE-150 ROM is decoded only in
        // bank 0 (CPU PV flip-flop clear); the system ROM's module scan
        // looks at both banks and must find the CE-150 header only once.
        if (m_ce150 && m_pv && *m_pv) return 0xFF;
        return m_peripheralROM[addr - 0x8000];
    }
}

void Memory::writeME0(uint16_t addr, uint8_t data) {
    if (addr < 0x4000) {
        m_optionRAM[addr] = data;
    }
    else if (addr < 0x7000) {
        m_userRAM[addr - 0x4000] = data;
    }
    else if (addr < 0x7600) {
        // 7000-75FF mirrors the LCD display buffer (see readME0)
        m_displayBuf[addr & 0x01FF] = data;
    }
    else if (addr < 0x7800) {
        m_displayBuf[addr - 0x7600] = data;
    }
    else if (addr < 0x8000) {
        m_systemRAM[addr & 0x03FF] = data;
    }
    // ROM (C000-FFFF) not writable
}

uint8_t Memory::readME1(uint16_t addr) {
    // ME1 is a SEPARATE address space used only for I/O chips; RAM and ROM
    // are selected by ME0 alone. Only the LH5811 at F000-F00F responds on
    // the bare PC-1500; every other ME1 address floats high and reads FFH.
    //
    // The ROM's MI handler (E171) reads #DE00 and, unless it gets FFH,
    // assumes an expansion module raised the interrupt and scans every slot
    // (#B000/#A000/#9000/#8000) for a 55H signature.
    if (addr >= 0xF000 && addr <= 0xF00F && m_ioPort) {
        return m_ioPort->read(addr & 0x0F);
    }
    if (addr >= 0xB000 && addr <= 0xB00F && m_ce150) {
        return m_ce150->read((uint8_t)(addr & 0x0F));
    }
    return 0xFF;
}

void Memory::writeME1(uint16_t addr, uint8_t data) {
    // Only the LH5811 at F000-F00F (and the CE-150's LH5810 at B000-B00F,
    // when attached) are present in ME1; writes anywhere else go nowhere.
    if (addr >= 0xF000 && addr <= 0xF00F && m_ioPort) {
        m_ioPort->write(addr & 0x0F, data);
    }
    if (addr >= 0xB000 && addr <= 0xB00F && m_ce150) {
        m_ce150->write((uint8_t)(addr & 0x0F), data);
        if (addr == 0xB00C && m_ioPort)
            m_ioPort->setCassetteInputOpen(m_ce150->cassetteInputOpen());
    }
}

bool Memory::isCE158Dump(const uint8_t *data, size_t size) {
    // CE-158 raw dumps start with 0x01 0x42 0x43 0x4F 0x4D ("BCOM")
    // followed by the filename, then the data
    if (size < 0x1C + 8) return false;
    return data[0] == 0x01 &&
           data[1] == 0x42 &&
           data[2] == 0x43 &&
           data[3] == 0x4F &&
           data[4] == 0x4D;
}

bool Memory::isOptionModuleROM(const uint8_t *data, int size) {
    // Option module ROMs start with 0x55 marker byte
    // and have a ROM header structure:
    //   0x0: 0x55 marker
    //   0x1: HB of ROM top address
    //   0x4: ROM size code (04=1K, 08=2K, 10=4K, 20=8K, 40=16K)
    // NOTE: CE-158 machine code ROMs also start with 0x55 (coincidence),
    // so we must also verify byte 4 is a valid ROM size code.
    if (size < 8) return false;
    if (data[0] != 0x55) return false;
    uint8_t sizeCode = data[4];
    return (sizeCode == 0x04 || sizeCode == 0x08 || sizeCode == 0x10 ||
            sizeCode == 0x20 || sizeCode == 0x40);
}

bool Memory::loadROM(const char *filename) {
    std::vector<uint8_t> data = readFile(filename);
    if (data.empty()) return false;

    if (data.size() > sizeof(m_rom)) {
        return false;
    }

    // Clear ROM before loading (prevents stale data from previous ROM)
    memset(m_rom, 0xFF, sizeof(m_rom));

    // Load at end of ROM space so reset vector at FFFE/FFFF is correct
    size_t offset = sizeof(m_rom) - data.size();
    memcpy(m_rom + offset, data.data(), data.size());
    m_romLoaded = true;
    return true;
}

bool Memory::loadOptionModule(const char *filename) {
    std::vector<uint8_t> data = readFile(filename);
    if (data.empty()) return false;

    const uint8_t *romData = data.data();
    int romSize = (int)data.size();

    // Strip CE-158 header if present (0x1C bytes)
    if (isCE158Dump(data.data(), data.size())) {
        romData += 0x1C;
        romSize -= 0x1C;
    }

    // The option module area is 0000-3FFF (16KB max)
    if (romSize > (int)sizeof(m_optionRAM)) {
        romSize = sizeof(m_optionRAM);
    }

    // Check if the 8K module has empty first half (like Pygmy CE-158 dump)
    // If so, the actual data is in the upper 8KB
    bool hasEmptyFirstHalf = true;
    int halfSize = romSize / 2;
    if (romSize >= 16384) {
        for (int i = 0; i < halfSize; i++) {
            if (romData[i] != 0xFF && romData[i] != 0x00) {
                hasEmptyFirstHalf = false;
                break;
            }
        }
        // If the first half is empty but second half has 0x55 marker,
        // this is an 8K module dumped as 16K — load upper half at 0x2000
        if (hasEmptyFirstHalf && halfSize >= 8 && romData[halfSize] == 0x55) {
            memset(m_optionRAM, 0xFF, sizeof(m_optionRAM));
            memcpy(m_optionRAM + halfSize, romData + halfSize, romSize - halfSize);
            return true;
        }
    }

    // Standard load: data maps starting at 0x0000
    memset(m_optionRAM, 0xFF, sizeof(m_optionRAM));
    memcpy(m_optionRAM, romData, romSize);
    return true;
}

void Memory::clearPeripheralROM() {
    memset(m_peripheralROM, 0xFF, sizeof(m_peripheralROM));
    m_peripheralROMLoaded = false;
}

bool Memory::loadPeripheralROM(const char *filename) {
    std::vector<uint8_t> data = readFile(filename);
    if (data.empty()) return false;

    const uint8_t *romData = data.data();
    int romSize = (int)data.size();

    // Strip CE-158 header if present (0x1C bytes)
    if (isCE158Dump(data.data(), data.size())) {
        romData += 0x1C;
        romSize -= 0x1C;
    }

    // Peripheral ROM area is 8000-BFFF (16KB max)
    if (romSize > (int)sizeof(m_peripheralROM)) {
        romSize = sizeof(m_peripheralROM);
    }

    // CE-158 ROMs are typically 8KB, mapped to 8000-9FFF
    // Load at the start of the peripheral ROM area
    memset(m_peripheralROM, 0xFF, sizeof(m_peripheralROM));
    memcpy(m_peripheralROM, romData, romSize);
    m_peripheralROMLoaded = true;
    return true;
}

bool Memory::isPC1500SystemROM(const uint8_t *data, int size) {
    // Automatic boot accepts a complete PC-1500 family image with a
    // reset vector into its code. The manual loader is more permissive.
    if (!data || size != 0x4000 || data[0] != 0x55 || isOptionModuleROM(data, size)) return false;
    const int reset = (data[size - 2] << 8) | data[size - 1];
    return reset >= 0xC000 && reset < 0xFFFE;
}

int Memory::loadAuto(const char *filename) {
    std::vector<uint8_t> data = readFile(filename);
    if (data.empty()) return 0;

    const uint8_t *romData = data.data();
    int romSize = (int)data.size();

    // Strip CE-158 header if present
    if (isCE158Dump(data.data(), data.size())) {
        romData += 0x1C;
        romSize -= 0x1C;
    }

    // Detect what kind of ROM this is:
    // 1. Option module: starts with 0x55 marker AND byte 4 is valid size code
    // 2. System ROM (16KB): has valid reset vectors at end (FFFE/FFFF)
    // 3. Peripheral ROM (CE-158): starts with 0x55 but byte 4 is NOT a valid
    //    ROM size code (e.g. 0x4D for "COM" in CE-158 machine code)

    // Check if it's an option module (0x55 marker + valid size code at byte 4)
    if (isOptionModuleROM(romData, romSize)) {
        // It's an option module (BASIC ROM cartridge)
        return loadOptionModule(filename) ? 2 : 0;
    }

    // Check if the data starts with empty bytes (CE-158 dump of 8K in 16K space)
    if (romSize >= 16384) {
        bool firstHalfEmpty = true;
        for (int i = 0; i < 8192; i++) {
            if (romData[i] != 0xFF && romData[i] != 0x00) {
                firstHalfEmpty = false;
                break;
            }
        }
        if (firstHalfEmpty && romSize >= 8200) {
            // Check if the second half is an option module or peripheral ROM
            const uint8_t *upperData = romData + 8192;
            int upperSize = romSize - 8192;
            if (isOptionModuleROM(upperData, upperSize)) {
                return loadOptionModule(filename) ? 2 : 0;
            }
            // 0x55 but not option module → peripheral ROM
            if (upperData[0] == 0x55) {
                return loadPeripheralROM(filename) ? 3 : 0;
            }
        }
    }

    // Check for valid reset vector at the end (system ROM).
    // Must check this BEFORE the peripheral ROM fallback, because
    // the system ROM also starts with 0x55 (coincidence — it's LH5801 code).
    if (romSize >= 2) {
        uint8_t resetH = romData[romSize - 2];
        uint8_t resetL = romData[romSize - 1];
        uint16_t resetVec = (resetH << 8) | resetL;
        if (resetVec >= 0xC000) {
            // Valid reset vector → system ROM (C000-FFFF)
            return loadROM(filename) ? 1 : 0;
        }
    }

    // Check if it's a peripheral ROM (CE-150 or CE-158):
    // - CE-158 machine code starts with 0x55 but isn't an option module
    // - CE-150 ROM starts with 0xC0 and is exactly 8KB
    // - Any 8KB ROM that's not an option module and has no valid reset vector
    //   is likely a peripheral ROM for the 8000-BFFF area
    if (romData[0] == 0x55 && romSize >= 8192 && !isOptionModuleROM(romData, romSize)) {
        return loadPeripheralROM(filename) ? 3 : 0;
    }
    if (romSize == 8192 && !isOptionModuleROM(romData, romSize)) {
        // 8KB, no 55H header, no reset vector: the CE-150 printer/cassette
        // interface ROM, which lives at A000-BFFF.
        memset(m_peripheralROM, 0xFF, sizeof(m_peripheralROM));
        memcpy(m_peripheralROM + 0x2000, romData, 8192);
        m_peripheralROMLoaded = true;
        return 4;
    }

    // Default: try as system ROM
    return loadROM(filename) ? 1 : 0;
}
