// lh5801.h - Sharp LH5801 CPU emulation header
// 8-bit CMOS microprocessor used in the PC-1500
#ifndef LH5801_H
#define LH5801_H

#include <cstdint>
#include <functional>

// Forward declarations
class Memory;
class IOPort;

// Status register T bit positions
enum StatusFlag : uint8_t {
    FLAG_C  = 0x01,  // Carry / Borrow
    FLAG_IE = 0x02,  // Interrupt Enable
    FLAG_Z  = 0x04,  // Zero
    FLAG_V  = 0x08,  // Overflow
    FLAG_H  = 0x10   // Half carry (BCD)
};

class LH5801 {
public:
    LH5801(Memory *mem);
    ~LH5801() = default;

    void reset();
    int  step();           // Execute one instruction, return cycles consumed
    void triggerNMI();

    // Idle fast path: while halted with no interrupt pending, advance the
    // timer by up to maxCycles in one call (stops early when the timer
    // raises its interrupt). Returns the cycles consumed.
    int idleSkip(int maxCycles);

    // ON key while powered down by OFF: restart the clock and resume
    // execution after the OFF instruction (the ROM's power-off routine at
    // E33F expects exactly this and jumps back to the idle loop).
    void powerOn() { offMode = false; }

    // ---- Registers ----
    uint16_t P;   // Program counter
    uint16_t S;   // Stack pointer
    uint8_t  A;   // Accumulator
    uint16_t X;   // X register (data pointer)
    uint16_t Y;   // Y register (data pointer)
    uint16_t U;   // U register (general purpose / data pointer)
    uint8_t  T;   // Status register (flags)

    // Timer: 9-bit polynomial counter (TRM 2-3-1). Steps once per PhiF
    // cycle = every 64 CPU cycles (PC-1500: 1.3 MHz / 64 = 20.3 kHz);
    // reaching 1FFH latches a timer interrupt request (vector FFFAH).
    // 000H is a lock-up state = timer stopped (the ROM's FFFA handler
    // writes 0 with AM0).
    uint16_t TM;
    int      tmPrescale;      // CPU cycles accumulated toward next step
    bool     timerIRQPending; // latched IR request from the timer
    static constexpr int TIMER_DIVIDER = 64;

    // Flip-flops
    bool PU_ff;
    bool PV_ff;
    bool DISP_ff;
    bool BF_ff;

    // Input port (IN0-IN7) - legacy, kept for direct writes
    uint8_t inputPort;

    // I/O port controller for dynamic keyboard reads (ITA instruction)
    IOPort *ioPort;

    // HLT: CPU stopped until any interrupt REQUEST (timer or MI) arrives;
    // it then vectors if IE is set, otherwise resumes after HLT.
    bool halted;

    // OFF: clock stopped (power-down). Only the ON key (powerOn()) restarts.
    bool offMode;

    // IRQ inhibit: 1-instruction delay after SIE/ATT/RTI, so that e.g.
    // "SIE; HLT" always reaches the HLT before an interrupt is taken.
    int irqInhibit;

    // Total cycles executed (for timing)
    uint64_t totalCycles;

private:
    Memory *m_mem;

    // Helper: register pair access
    uint8_t  regLo(uint16_t r) const { return r & 0xFF; }
    uint8_t  regHi(uint16_t r) const { return (r >> 8) & 0xFF; }
    void setRegLo(uint16_t &r, uint8_t v) { r = (r & 0xFF00) | v; }
    void setRegHi(uint16_t &r, uint8_t v) { r = (r & 0x00FF) | (uint16_t(v) << 8); }

    // Register index helpers (B5,B4 encoding from manual)
    // 00=X, 01=Y, 10=U
    uint16_t& regR(uint8_t idx);
    uint8_t   regRL(uint8_t idx);
    uint8_t   regRH(uint8_t idx);
    void setRegRL(uint8_t idx, uint8_t v);
    void setRegRH(uint8_t idx, uint8_t v);

    // Memory access
    uint8_t  readME0(uint16_t addr);
    void     writeME0(uint16_t addr, uint8_t data);
    uint8_t  readME1(uint16_t addr);
    void     writeME1(uint16_t addr, uint8_t data);
    uint8_t  fetch();       // Fetch byte at P, increment P
    uint16_t fetch16();     // Fetch 16-bit (high byte first, then low)

    // Stack operations
    void push8(uint8_t v);
    uint8_t pop8();
    void push16(uint16_t v);   // Push high first, then low
    uint16_t pop16();

    // ALU operations
    uint8_t alu_add(uint8_t a, uint8_t b, bool carry);
    uint8_t alu_sub(uint8_t a, uint8_t b, bool carry);
    void    alu_cmp(uint8_t a, uint8_t b);
    uint8_t alu_and(uint8_t a, uint8_t b);
    uint8_t alu_ora(uint8_t a, uint8_t b);
    uint8_t alu_eor(uint8_t a, uint8_t b);
    uint8_t alu_inc(uint8_t v);
    uint8_t alu_dec(uint8_t v);
    void    setZFlag(uint8_t v);

    // BCD adjust
    uint8_t alu_dca(uint8_t a, uint8_t b, bool carry);
    uint8_t alu_dcs(uint8_t a, uint8_t b, bool carry);

    // Shift/rotate
    uint8_t op_rol(uint8_t v);
    uint8_t op_ror(uint8_t v);
    uint8_t op_shl(uint8_t v);
    uint8_t op_shr(uint8_t v);

    // Flag helpers
    bool flagC()  const { return T & FLAG_C; }
    bool flagIE() const { return T & FLAG_IE; }
    bool flagZ()  const { return T & FLAG_Z; }
    bool flagV()  const { return T & FLAG_V; }
    bool flagH()  const { return T & FLAG_H; }
    void setFlag(uint8_t f, bool v) { if(v) T |= f; else T &= ~f; }

    // Execute opcodes
    int executeMain(uint8_t op);     // Main opcode page
    int executeFD(uint8_t op);       // FD-prefixed opcodes (ME1 access)

    // Vector subroutine jump helper
    int vectorSubroutineJump(uint8_t vecOffset);

    // Interrupt entry: push T, P; clear IE; load P from (vec, vec+1)
    void enterInterrupt(uint16_t vec);

    // Advance the polynomial timer by the given number of CPU cycles
    void clockTimer(int cycles);
};

#endif // LH5801_H
