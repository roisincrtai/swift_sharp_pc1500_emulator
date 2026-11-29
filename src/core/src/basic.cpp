// Read the Sharp interpreter's BASIC records and ROM keyword tables.
#include "emulator.h"
#include <algorithm>
#include <cstdio>
#include <map>

namespace {
constexpr uint16_t programStart = 0x7865;
constexpr uint16_t programEnd = 0x7867;
constexpr uint16_t ramEnd = 0x7864;

uint16_t readWord(Memory &mem, uint16_t address) {
    return (mem.readME0(address) << 8) | mem.readME0(address + 1);
}

void writeWord(Memory &mem, uint16_t address, uint16_t value) {
    mem.writeME0(address, value >> 8);
    mem.writeME0(address + 1, value & 0xFF);
}

bool validImage(const std::string &image) {
    if (image.empty() || static_cast<uint8_t>(image.back()) != 0xFF) return false;
    size_t offset = 0;
    int previous = 0;
    while (offset < image.size() - 1) {
        if (image.size() - offset < 5) return false;
        int number = (static_cast<uint8_t>(image[offset]) << 8) |
                     static_cast<uint8_t>(image[offset + 1]);
        size_t length = static_cast<uint8_t>(image[offset + 2]);
        if (number <= previous || number > 65279 || !length ||
            length > image.size() - offset - 4 || image[offset + 2 + length] != '\r') {
            return false;
        }
        previous = number;
        offset += length + 3;
    }
    return offset == image.size() - 1;
}

using Keywords = std::map<uint16_t, std::string>;

void readKeywords(Memory &mem, unsigned address, Keywords &keywords) {
    const auto limit = (address & 0xF800) + 0x800;
    while (address < limit) {
        auto descriptor = mem.readME0(address++);
        unsigned length = descriptor & 0x0F;
        if (!(descriptor & 0x80) || length == 0 || address + length + 4 > limit) break;
        std::string word;
        while (length--) {
            auto ch = mem.readME0(address++);
            if (ch < 0x20 || ch > 0x7E) return;
            word += static_cast<char>(ch);
        }
        auto token = readWord(mem, address);
        if (token < 0xE000) break;
        word.erase(word.find_last_not_of(' ') + 1);
        if (!word.empty()) keywords.emplace(token, word);
        address += 4;
    }
}

Keywords basicKeywords(Memory &mem, bool &peripheralBank) {
    Keywords keywords;
    readKeywords(mem, 0xC054, keywords);
    if (mem.ce150()) {
        // Inspect the peripheral ROM independently of the CPU's active bank.
        const auto bank = peripheralBank;
        peripheralBank = false;
        readKeywords(mem, 0xB054, keywords);
        readKeywords(mem, 0xB854, keywords);
        peripheralBank = bank;
    }
    return keywords;
}

std::string decodeLine(const std::string &image, size_t offset, size_t length,
                       const Keywords &keywords, std::vector<int> *byteOffsets = nullptr) {
    std::string source;
    const auto markCharacters = [&](size_t from, size_t inputByte) {
        if (byteOffsets) byteOffsets->insert(byteOffsets->end(), source.size() - from, inputByte);
    };
    bool quoted = false;
    bool comment = false;
    for (size_t i = offset; i < offset + length; ++i) {
        const auto from = source.size();
        const auto ch = static_cast<uint8_t>(image[i]);
        if (ch == '"') quoted = !quoted;
        if (!quoted && !comment && i + 1 < offset + length) {
            if (ch == 0x1F && i + 2 < offset + length) {
                // Compiled line references used by some PC-1500 tape tools.
                source += std::to_string((static_cast<uint8_t>(image[i + 1]) << 8) |
                                         static_cast<uint8_t>(image[i + 2]));
                i += 2;
                markCharacters(from, i);
                continue;
            }
            const auto token = (ch << 8) | static_cast<uint8_t>(image[i + 1]);
            auto entry = keywords.find(token);
            if (entry != keywords.end()) {
                if (!source.empty() && source.back() != ' ' && source.back() != ':') source += ' ';
                source += entry->second;
                comment = token == 0xF1AB;
                const auto next = i + 2 < offset + length ? image[i + 2] : '\0';
                if (next && next != ' ' && next != ':' && next != '(' && next != ',' && next != ';')
                    source += ' ';
                ++i;
                markCharacters(from, i);
                continue;
            }
        }
        if (ch >= 0x20 && ch <= 0x7E) {
            source += static_cast<char>(ch);
        } else {
            char hex[5];
            std::snprintf(hex, sizeof(hex), "[%02X]", ch);
            source += hex;
        }
        markCharacters(from, i);
    }
    return source;
}
} // namespace

std::string PC1500Emulator::basicImage() {
    if (!romLoaded()) return {};
    const auto start = readWord(m_mem, programStart);
    const auto end = readWord(m_mem, programEnd);
    // CLOAD can place a valid program at 0000 before NEW0 sets up the usual start address.
    if (end < start || end >= (m_mem.readME0(ramEnd) << 8) || end >= 0x7000) return {};

    std::string image;
    for (unsigned addr = start; addr <= end; ++addr)
        image += static_cast<char>(m_mem.readME0(addr));
    return validImage(image) ? image : std::string{};
}

std::string PC1500Emulator::basicListing() {
    const auto image = basicImage();
    if (image.empty()) return {};
    const auto keywords = basicKeywords(m_mem, m_cpu.PV_ff);
    const unsigned start = readWord(m_mem, programStart);
    std::string listing;
    for (size_t offset = 0; offset < image.size() - 1;) {
        const unsigned number = (static_cast<uint8_t>(image[offset]) << 8) |
                                 static_cast<uint8_t>(image[offset + 1]);
        const size_t length = static_cast<uint8_t>(image[offset + 2]);
        char addr[5];
        std::snprintf(addr, sizeof(addr), "%04X", static_cast<unsigned>(start + offset));
        listing += std::to_string(number) + '\t' + addr + '\t';
        for (size_t b = offset; b < offset + length + 3; ++b) {
            if (b != offset) listing += ' ';
            char hex[3];
            std::snprintf(hex, sizeof(hex), "%02X", static_cast<uint8_t>(image[b]));
            listing += hex;
        }
        listing += '\t' + decodeLine(image, offset + 3, length - 1, keywords) + '\n';
        offset += length + 3;
    }
    return listing;
}

BasicSource PC1500Emulator::decodeBasicSource(const uint8_t *bytes, int count) {
    if (!bytes || count <= 0 || count > 0x7000 || !romLoaded()) return {};
    const std::string image(reinterpret_cast<const char *>(bytes), count);
    if (!validImage(image)) return {};
    const auto keywords = basicKeywords(m_mem, m_cpu.PV_ff);
    BasicSource source;
    for (size_t offset = 0; offset < image.size() - 1;) {
        const unsigned number = (static_cast<uint8_t>(image[offset]) << 8) |
                                 static_cast<uint8_t>(image[offset + 1]);
        const size_t length = static_cast<uint8_t>(image[offset + 2]);
        const auto prefix = std::to_string(number) + ' ';
        source.text += prefix;
        source.byteOffsets.insert(source.byteOffsets.end(), prefix.size(), offset + 2);
        source.text += decodeLine(image, offset + 3, length - 1, keywords, &source.byteOffsets);
        source.text += '\n';
        source.byteOffsets.push_back(offset + 2 + length);
        offset += length + 3;
    }
    return source;
}

int PC1500Emulator::copyBasicImage(uint8_t *destination, int capacity) {
    const auto image = basicImage();
    if (!destination || capacity < static_cast<int>(image.size())) return 0;
    std::copy(image.begin(), image.end(), destination);
    return static_cast<int>(image.size());
}

bool PC1500Emulator::basicMemoryInitialized() {
    return romLoaded() && readWord(m_mem, programStart) != 0;
}

bool PC1500Emulator::basicIdle() const {
    return m_cpu.halted && !isTyping() && !(indicatorBits() & 1);
}

bool PC1500Emulator::replaceBasicImage(const uint8_t *bytes, int length) {
    if (!bytes || length <= 0 || length > 0x7000 || !basicIdle() || basicImage().empty()) return false;
    const std::string image(reinterpret_cast<const char *>(bytes), length);
    if (!validImage(image)) return false;
    const auto start = readWord(m_mem, programStart);
    const auto end = start + image.size() - 1;
    const auto limit = readWord(m_mem, 0x7899); // Lowest allocated variable.
    if (end >= limit || end >= (m_mem.readME0(ramEnd) << 8)) return false;
    for (size_t i = 0; i < image.size(); ++i)
        m_mem.writeME0(start + i, static_cast<uint8_t>(image[i]));
    writeWord(m_mem, programEnd, end);
    // Discard saved line locations so subsequent RUN and DATA begin anew.
    writeWord(m_mem, 0x7869, start);
    writeWord(m_mem, 0x78AC, 0);
    writeWord(m_mem, 0x78BE, 0);
    return true;
}
