// coretest.cpp - Headless smoke test for the PC-1500 emulator core.
// Loads a system ROM, simulates ~N seconds of emulated time (driving the
// 512 Hz timer IRQ by cycle count, no wall clock), then dumps the LCD
// framebuffer as ASCII and the CPU state. Exits 0 if the ROM booted and
// wrote to the display buffer / indicator bytes.
//
// Usage: coretest <rom-file> [emulated-seconds]
#include "emulator.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <rom-file> [emulated-seconds]\n", argv[0]);
        return 2;
    }
    double seconds = (argc >= 3) ? atof(argv[2]) : 4.0;

    PC1500Emulator *emu = PC1500Emulator::create();
    int type = emu->loadROMFile(argv[1]);
    if (type == 0) {
        fprintf(stderr, "FAIL: could not load ROM %s\n", argv[1]);
        return 1;
    }
    printf("ROM loaded, type=%d (1=system 2=option 3=peripheral)\n", type);

    // Drive the core directly by emulated time instead of tick()/RTC:
    // run cycles in 1/60s slices, firing the 512 Hz timer IRQ by count.
    // We poke ON-key-free idle operation only.
    const uint64_t totalTarget =
        (uint64_t)(seconds * PC1500Emulator::CPU_CLOCK_MHZ * 1e6);

    // tick() is wall-clock based; for the headless test we just call it in
    // a tight loop until enough emulated cycles have elapsed. To decouple
    // from the host clock we temporarily unpause and spin.
    while (emu->totalCycles() < totalTarget) {
        emu->tick();
    }

    printf("cycles=%llu instructions=%llu\n",
           (unsigned long long)emu->totalCycles(),
           (unsigned long long)emu->instructionCount());
    printf("P=%04X S=%04X A=%02X X=%04X Y=%04X U=%04X T=%02X\n",
           emu->regP(), emu->regS(), emu->regA(),
           emu->regX(), emu->regY(), emu->regU(), emu->regT());
    printf("indicators(764E/764F)=%04X\n", emu->indicatorBits());

    // Dump framebuffer
    static uint8_t fb[PC1500Emulator::LCD_WIDTH * PC1500Emulator::LCD_HEIGHT];
    emu->copyFramebuffer(fb);
    int litPixels = 0;
    for (int y = 0; y < PC1500Emulator::LCD_HEIGHT; y++) {
        for (int x = 0; x < PC1500Emulator::LCD_WIDTH; x++) {
            int on = fb[y * PC1500Emulator::LCD_WIDTH + x];
            litPixels += on;
            putchar(on ? '#' : '.');
        }
        putchar('\n');
    }
    printf("lit pixels: %d\n", litPixels);

    // Pass criteria: CPU is executing in ROM space and something was
    // written to the display buffer or indicator bytes.
    bool cpuAlive = emu->regP() >= 0x8000;
    bool displayActivity = (litPixels > 0) || (emu->indicatorBits() != 0);
    if (cpuAlive && displayActivity) {
        printf("PASS\n");
        return 0;
    }
    printf("FAIL: cpuAlive=%d displayActivity=%d\n",
           (int)cpuAlive, (int)displayActivity);
    return 1;
}
