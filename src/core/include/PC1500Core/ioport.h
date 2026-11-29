// ioport.h - LH5811 I/O Port Controller emulation (PC-1500)
// Register layout and keyboard behavior verified against PockEmul's
// LH5810 implementation (the LH5811 is the 60-pin variant):
//
//   F004 RESET (divider reset, write-only)
//   F005 U     (serial shift)
//   F006 L     (serial latch)
//   F007 F     (control)
//   F008 OPC   (port C output: timer control, buzzer)
//   F009 G     (clock divider select, bits 0-2; bit 4 enables clock out)
//   F00A MSK   (interrupt mask: bit0 = external IRQ, bit1 = PB7/ON)
//   F00B IF    (interrupt flags: bit0 = ext IRQ/timer, bit1 = PB7/ON,
//               bit3 = serial TD; plain read — the ROM clears bits with
//               ANI #(F00B),i — NOT read-and-clear)
//   F00C DDA   (port A data direction — the ROM writes the KEYBOARD
//               STROBE pattern here; KS = DDA per PockEmul)
//   F00D DDB   (port B data direction)
//   F00E OPA   (port A output latch)
//   F00F OPB   (port B: bit7 = ON key input (1 = pressed), bit3 = export
//               model (wired 1), bit4 = GND (0), bit5/6 = PD1990AC clock)
//
// Keyboard matrix: 8 columns x 8 rows, ACTIVE HIGH strobe via DDA,
// result INVERTED on read (pressed key -> 0 bit), read by CPU ITA.
#ifndef IOPORT_H
#define IOPORT_H

#include <cstdint>
#include <vector>

class IOPort {
public:
    IOPort();

    // Power-on / RESET state: all LH5811 registers cleared, keys released
    void reset();
    ~IOPort() = default;

    // Register read/write (addresses 0x00-0x0F relative to F000)
    uint8_t read(uint16_t addr);
    void    write(uint16_t addr, uint8_t data);

    // Keyboard matrix state: 8 columns (KS0-KS7 strobe) x 8 rows (IN0-IN7)
    void setKeyState(int col, int row, bool pressed);
    void clearAllKeys();

    // Key input for the CPU ITA instruction:
    // for every DDA strobe bit set, OR in that column's pressed rows,
    // then invert (pull-ups: idle = 1, pressed = 0).
    uint8_t readKeyInput() const;

    // ON key (wired to PB7; readable in OPB bit 7, raises IF bit 1)
    void setOnKey(bool pressed) { m_onKeyPressed = pressed; }
    bool onKeyPressed() const { return m_onKeyPressed; }

    // PD1990AC real-time clock time pulse (wired to PB5). The ROM derives
    // cursor-blink timing from this square wave; the emulator core toggles
    // it from the cycle counter.
    void setTimePulse(bool high) { m_timePulse = high; }

    // Cassette playback feeds PB2; the CE-150 controls the input gate.
    // Recorded SDO frames store the cycle offset in the upper bits and
    // serial latch data in the low byte.
    void setCycleSource(const uint64_t *cycles) { m_cycles = cycles; }
    void setCassetteEnabled(bool enabled);
    void setCassetteInputOpen(bool open);
    void mountCassette(const float *samples, int count, double sampleRate);
    double cassetteReadPosition() const;  // fraction of the mounted tape
    bool cassetteIsReading() const;
    const std::vector<uint64_t> &cassetteRecording() const { return m_recording; }
    void clearCassetteRecording() { m_recording.clear(); }

    // IF register access (for interrupt signaling from the emulator core)
    void setIFBit(uint8_t bit) { m_IF |= bit; }
    void clearIFBit(uint8_t bit) { m_IF &= ~bit; }
    uint8_t getIF() const { return m_IF; }

    // Interrupt mask register (bit0 = ext IRQ, bit1 = PB7/ON)
    uint8_t getMSK() const { return m_MSK; }

    // LH5811 INT output -> LH5801 MI input (vector FFF8H): asserted while
    // an enabled interrupt flag is set. The ROM's handler (E171) clears
    // the flag with ANI #(F00B),FE before returning.
    bool interruptRequest() const { return (m_IF & m_MSK & 0x03) != 0; }

private:
    static constexpr uint64_t cassetteBitCycles = 4096;
    static constexpr uint64_t maxCassetteCycles = 4'680'000'000;
    static constexpr uint8_t cassetteHighBit = 0x80;
    static constexpr uint8_t cassettePhaseMask = 0x7F;
    uint64_t cycles() const { return m_cycles ? *m_cycles : 0; }
    double cassetteSampleOffset() const { return (cycles() - m_playStart) * m_samplesPerCycle; }
    bool cassetteInput();
    void stopCassetteRead();
    void writeModulation(uint8_t data);
    void writeSerial(uint8_t data);

    const uint64_t *m_cycles = nullptr;
    uint64_t m_dividerReset = 0;
    uint64_t m_txReadyAt = 0;
    bool m_cassetteEnabled = false;
    bool m_cassetteInputOpen = false;
    bool m_cassetteStarted = false;
    uint64_t m_playStart = 0;
    double m_samplesPerCycle = 0;
    double m_stoppedReadPosition = 0;
    // Each sample interval stores its ending level and the fractional timing of any edge.
    std::vector<uint8_t> m_tape;

    uint64_t m_recordStart = 0;
    bool m_recordingActive = false;
    std::vector<uint64_t> m_transmitted;
    std::vector<uint64_t> m_recording;

    uint8_t m_U;     // F005
    uint8_t m_L;     // F006
    uint8_t m_F;     // F007
    uint8_t m_OPC;   // F008
    uint8_t m_G;     // F009
    uint8_t m_MSK;   // F00A
    uint8_t m_IF;    // F00B
    uint8_t m_DDA;   // F00C (keyboard strobe)
    uint8_t m_DDB;   // F00D
    uint8_t m_OPA;   // F00E
    uint8_t m_OPB;   // F00F

    // Keyboard matrix: 8 columns x 8 rows
    uint8_t m_keyMatrix[8];

    bool m_onKeyPressed;
    bool m_timePulse;
};

#endif // IOPORT_H
