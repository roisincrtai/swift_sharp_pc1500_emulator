// basrun.cpp - run a BASIC program headlessly on the emulator core.
//
// Loads a system ROM (and optionally the CE-150 printer ROM), types the
// program in with PC1500Emulator::loadProgram(), types RUN, feeds input
// lines, and prints every distinct LCD screen as text. The LCD is decoded
// by matching against glyphs captured from the ROM itself at start-up.
//
// Usage:
//   pc1500basrun --rom <system.rom> [--ce150 <ce150.rom>] [--time <s>]
//                [--input <text>]... [--input-delay <s>] [--enter-every <s>]
//                [--paper <out.ppm>] [--paper-ascii] <program.bas>
//
// Exit status: 0 = ran without a BASIC error, 3 = "ERROR" appeared on the
// LCD, 1/2 = usage or load failure.
#include "emulator.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static const int W = PC1500Emulator::LCD_WIDTH;
static const int H = PC1500Emulator::LCD_HEIGHT;

static void runSeconds(PC1500Emulator *e, double s) {
    e->runCycles((uint64_t)(s * PC1500Emulator::CPU_CLOCK_MHZ * 1e6));
}

// Glyph key: 5 columns x 7 rows -> 35-bit pattern
static uint64_t cellKey(const uint8_t *fb, int cell) {
    uint64_t k = 0;
    for (int x = 0; x < 5; x++)
        for (int y = 0; y < 7; y++) {
            int px = cell * 6 + x;
            k = (k << 1) | (px < W && fb[y * W + px] ? 1u : 0u);
        }
    return k;
}

static std::map<uint64_t, char> buildGlyphs(const char *romPath) {
    std::map<uint64_t, char> glyphs;
    glyphs[0] = ' ';
    PC1500Emulator *e = PC1500Emulator::create();
    if (!e->loadROMFile(romPath)) return glyphs;
    runSeconds(e, 3);
    e->setOnKey(true); runSeconds(e, 0.1); e->setOnKey(false); runSeconds(e, 0.5);
    const std::string sets[] = {
        "ABCDEFGHIJKLMNOPQRSTUVWX", "YZ0123456789.-+*/=(),;:?",
        "@<>^!\"#$%&abcdefghijklmn", "opqrstuvwxyz",
    };
    for (const std::string &s : sets) {
        e->typeText(s);
        while (e->isTyping()) runSeconds(e, 0.05);
        runSeconds(e, 0.3);
        static uint8_t fb[W * H];
        e->copyFramebuffer(fb);
        for (size_t i = 0; i < s.size(); i++) glyphs[cellKey(fb, (int)i)] = s[i];
        e->setKey(6, 2, true); e->setKey(6, 2, false);       // CL
        while (e->isTyping()) runSeconds(e, 0.05);
        runSeconds(e, 0.3);
    }
    return glyphs;
}

static std::string lcdText(PC1500Emulator *e, const std::map<uint64_t, char> &glyphs) {
    static uint8_t fb[W * H];
    e->copyFramebuffer(fb);
    std::string s;
    for (int c = 0; c < W / 6; c++) {
        auto it = glyphs.find(cellKey(fb, c));
        s += (it != glyphs.end()) ? it->second : '~';   // ~ = unknown glyph
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

static void writePaper(PC1500Emulator *e, const char *path, bool ascii) {
    int w = e->paperWidth(), h = e->paperHeight();
    std::vector<uint8_t> p((size_t)w * h);
    if (h) e->copyPaper(p.data());
    if (ascii) {
        printf("paper %dx%d (2x2 cells; K black B blue G green R red)\n", w, h);
        for (int y = 0; y < h; y += 2) {
            std::string line;
            for (int x = 0; x < w; x += 2) {
                int v = 0;
                for (int dy = 0; dy < 2 && y + dy < h; dy++)
                    for (int dx = 0; dx < 2; dx++)
                        if (p[(size_t)(y + dy) * w + x + dx]) v = p[(size_t)(y + dy) * w + x + dx];
                line += " KBGR"[v];
            }
            while (!line.empty() && line.back() == ' ') line.pop_back();
            printf("|%s\n", line.c_str());
        }
    }
    if (path) {
        static const uint8_t pal[5][3] = {{251,248,238},{34,34,38},{31,79,209},{29,138,58},{210,58,42}};
        std::ofstream f(path, std::ios::binary);
        f << "P6\n" << w << " " << (h ? h : 1) << "\n255\n";
        if (!h) { for (int x = 0; x < w; x++) f.write((const char *)pal[0], 3); }
        for (uint8_t v : p) f.write((const char *)pal[v < 5 ? v : 0], 3);
    }
}

int main(int argc, char **argv) {
    const char *rom = nullptr, *ce = nullptr, *prog = nullptr, *paper = nullptr;
    double runTime = 20, inputDelay = 2, enterEvery = 0;
    bool paperAscii = false;
    std::vector<std::string> inputs;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> const char * { return (i + 1 < argc) ? argv[++i] : ""; };
        if (a == "--rom") rom = next();
        else if (a == "--ce150") ce = next();
        else if (a == "--time") runTime = atof(next());
        else if (a == "--input") inputs.push_back(next());
        else if (a == "--input-delay") inputDelay = atof(next());
        else if (a == "--enter-every") enterEvery = atof(next());
        else if (a == "--paper") paper = next();
        else if (a == "--paper-ascii") paperAscii = true;
        else prog = argv[i];
    }
    if (!rom || !prog) {
        fprintf(stderr, "usage: %s --rom <system.rom> [--ce150 <rom>] [--time s] "
                        "[--input text]... [--input-delay s] [--enter-every s] "
                        "[--paper out.ppm] [--paper-ascii] program.bas\n", argv[0]);
        return 1;
    }
    std::ifstream in(prog);
    if (!in) { fprintf(stderr, "cannot read %s\n", prog); return 2; }
    std::stringstream ss; ss << in.rdbuf();

    std::map<uint64_t, char> glyphs = buildGlyphs(rom);

    PC1500Emulator *e = PC1500Emulator::create();
    if (e->loadROMFile(rom) != 1) { fprintf(stderr, "not a system ROM: %s\n", rom); return 2; }
    if (ce && e->loadROMFile(ce) != 4) { fprintf(stderr, "not a CE-150 ROM: %s\n", ce); return 2; }
    runSeconds(e, ce ? 8 : 3);

    int lines = e->loadProgram(ss.str());
    double t = 0;
    while (e->isTyping() && t < 600) { runSeconds(e, 0.05); t += 0.05; }
    printf("loaded %d lines in %.1f s (emulated)\n", lines, t);
    std::string last = lcdText(e, glyphs);
    if (last.find("ERROR") != std::string::npos) {
        printf("LCD: %s\nERROR while entering the program\n", last.c_str());
        return 3;
    }

    e->typeText("RUN\n");
    bool error = false;
    size_t nextInput = 0;
    double sinceInput = 0, sinceEnter = 0;
    last.clear();
    for (t = 0; t < runTime; t += 0.05) {
        runSeconds(e, 0.05);
        sinceInput += 0.05; sinceEnter += 0.05;
        std::string s = lcdText(e, glyphs);
        if (s != last) {
            printf("[%6.2f] %s\n", t, s.c_str());
            last = s;
            if (s.find("ERROR") != std::string::npos) error = true;
        }
        if (!e->isTyping() && nextInput < inputs.size() && sinceInput >= inputDelay) {
            e->typeText(inputs[nextInput++] + "\n");
            sinceInput = 0;
        }
        if (enterEvery > 0 && !e->isTyping() && sinceEnter >= enterEvery) {
            e->typeText("\n");
            sinceEnter = 0;
        }
    }
    if (ce && (paper || paperAscii)) writePaper(e, paper, paperAscii);
    printf("%s\n", error ? "RESULT: BASIC ERROR" : "RESULT: OK");
    return error ? 3 : 0;
}
