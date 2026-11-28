// lh5801.cpp - Sharp LH5801 CPU emulation
// Full instruction set implementation based on the PC-1500 Technical Reference Manual
#include "lh5801.h"
#include "memory.h"
#include "ioport.h"

LH5801::LH5801(Memory *mem) : m_mem(mem) {
    reset();
}

void LH5801::reset() {
    // On RESET, PH is loaded from FFFEH and PL from FFFFH
    uint8_t ph = m_mem->readME0(0xFFFE);
    uint8_t pl = m_mem->readME0(0xFFFF);
    P = (uint16_t(ph) << 8) | pl;

    S = 0x7BFF;  // Stack at top of system RAM
    A = 0;
    X = 0;
    Y = 0;
    U = 0;
    T = 0;
    TM = 0;
    tmPrescale = 0;
    timerIRQPending = false;
    PU_ff = false;
    PV_ff = false;
    DISP_ff = false;
    BF_ff = false;
    inputPort = 0xFF;
    // NOTE: Do NOT null ioPort here — it is set by MainWindow and must persist across resets
    halted = false;
    offMode = false;
    irqInhibit = 0;
    totalCycles = 0;
}

uint16_t& LH5801::regR(uint8_t idx) {
    switch (idx & 0x03) {
        case 0: return X;
        case 1: return Y;
        case 2: return U;
        default: return X; // shouldn't happen for valid R
    }
}

uint8_t LH5801::regRL(uint8_t idx) { return regR(idx) & 0xFF; }
uint8_t LH5801::regRH(uint8_t idx) { return (regR(idx) >> 8) & 0xFF; }
void LH5801::setRegRL(uint8_t idx, uint8_t v) { setRegLo(regR(idx), v); }
void LH5801::setRegRH(uint8_t idx, uint8_t v) { setRegHi(regR(idx), v); }

// Memory access
uint8_t LH5801::readME0(uint16_t addr) { return m_mem->readME0(addr); }
void LH5801::writeME0(uint16_t addr, uint8_t data) { m_mem->writeME0(addr, data); }
uint8_t LH5801::readME1(uint16_t addr) { return m_mem->readME1(addr); }
void LH5801::writeME1(uint16_t addr, uint8_t data) { m_mem->writeME1(addr, data); }

uint8_t LH5801::fetch() {
    uint8_t v = readME0(P);
    P++;
    return v;
}

uint16_t LH5801::fetch16() {
    uint8_t h = fetch();
    uint8_t l = fetch();
    return (uint16_t(h) << 8) | l;
}

// Stack: grows downward, S points to next free location
void LH5801::push8(uint8_t v) {
    writeME0(S, v);
    S--;
}

uint8_t LH5801::pop8() {
    S++;
    return readME0(S);
}

void LH5801::push16(uint16_t v) {
    push8(v & 0xFF);        // Push low byte first
    push8((v >> 8) & 0xFF); // Then high byte
}

uint16_t LH5801::pop16() {
    uint8_t h = pop8();     // Pop high first
    uint8_t l = pop8();     // Then low
    return (uint16_t(h) << 8) | l;
}

// ALU operations
uint8_t LH5801::alu_add(uint8_t a, uint8_t b, bool carry) {
    uint16_t result = a + b + (carry ? 1 : 0);
    uint8_t  halfResult = (a & 0x0F) + (b & 0x0F) + (carry ? 1 : 0);

    setFlag(FLAG_C, result > 0xFF);
    setFlag(FLAG_H, halfResult > 0x0F);
    setFlag(FLAG_Z, (result & 0xFF) == 0);

    // Overflow: set if sign of result differs from sign of both operands
    bool ov = ((~(a ^ b)) & (a ^ result) & 0x80) != 0;
    setFlag(FLAG_V, ov);

    return result & 0xFF;
}

uint8_t LH5801::alu_sub(uint8_t a, uint8_t b, bool carry) {
    // SBC: A - R - ~C -> A (carry is inverted for borrow)
    uint16_t result = a - b - (carry ? 0 : 1);

    // C is set when there is NO borrow
    setFlag(FLAG_C, a >= (b + (carry ? 0 : 1)));
    setFlag(FLAG_H, (a & 0x0F) >= ((b & 0x0F) + (carry ? 0 : 1)));
    setFlag(FLAG_Z, (result & 0xFF) == 0);

    bool ov = (((a ^ b)) & (a ^ result) & 0x80) != 0;
    setFlag(FLAG_V, ov);

    return result & 0xFF;
}

void LH5801::alu_cmp(uint8_t a, uint8_t b) {
    uint16_t result = a - b;
    setFlag(FLAG_C, a >= b);
    setFlag(FLAG_H, (a & 0x0F) >= (b & 0x0F));
    setFlag(FLAG_Z, (result & 0xFF) == 0);
    bool ov = (((a ^ b)) & (a ^ result) & 0x80) != 0;
    setFlag(FLAG_V, ov);
}

uint8_t LH5801::alu_and(uint8_t a, uint8_t b) {
    uint8_t result = a & b;
    setFlag(FLAG_Z, result == 0);
    return result;
}

uint8_t LH5801::alu_ora(uint8_t a, uint8_t b) {
    uint8_t result = a | b;
    setFlag(FLAG_Z, result == 0);
    return result;
}

uint8_t LH5801::alu_eor(uint8_t a, uint8_t b) {
    uint8_t result = a ^ b;
    setFlag(FLAG_Z, result == 0);
    return result;
}

uint8_t LH5801::alu_inc(uint8_t v) {
    uint8_t result = v + 1;
    setFlag(FLAG_C, result == 0);
    setFlag(FLAG_H, (result & 0x0F) == 0);
    setFlag(FLAG_Z, result == 0);
    setFlag(FLAG_V, v == 0x7F);
    return result;
}

uint8_t LH5801::alu_dec(uint8_t v) {
    uint8_t result = v - 1;
    setFlag(FLAG_C, v != 0);
    setFlag(FLAG_H, (v & 0x0F) != 0);
    setFlag(FLAG_Z, result == 0);
    setFlag(FLAG_V, v == 0x80);
    return result;
}

void LH5801::setZFlag(uint8_t v) {
    setFlag(FLAG_Z, v == 0);
}

// BCD operations (algorithm per official documentation, as implemented by
// MAME and PockEmul: binary add, then DA adjustment from C/H flags; the
// flags keep the values from the binary add, NOT the adjusted result)
uint8_t LH5801::alu_dca(uint8_t a, uint8_t b, bool carry) {
    // DCA: A' = decimal_add(A + 0x66, data, C)
    int left = a + 0x66;
    int cin = carry ? 1 : 0;
    int res = left + b + cin;
    bool c = (res & 0x100) != 0;
    bool h = (((left & 0x0F) + (b & 0x0F) + cin) & 0x10) != 0;
    bool v7 = (((left & 0x7F) + (b & 0x7F) + cin) & 0x80) != 0;
    setFlag(FLAG_Z, (res & 0xFF) == 0);
    setFlag(FLAG_C, c);
    setFlag(FLAG_H, h);
    setFlag(FLAG_V, c != v7);
    uint8_t r = res & 0xFF;
    if (!c && !h)      r += 0x9A;
    else if (!c && h)  r += 0xA0;
    else if (c && !h)  r += 0xFA;
    return r;
}

uint8_t LH5801::alu_dcs(uint8_t a, uint8_t b, bool carry) {
    // DCS: binary subtract, then same DA adjustment from C/H
    uint8_t result = alu_sub(a, b, carry);
    bool c = flagC(), h = flagH();
    if (!c && !h)      result += 0x9A;
    else if (!c && h)  result += 0xA0;
    else if (c && !h)  result += 0xFA;
    return result;
}

// Shift/rotate (flags per MAME/PockEmul, both verified against hardware)
uint8_t LH5801::op_rol(uint8_t v) {
    uint8_t old = v;
    bool oldC = flagC();
    v = (v << 1) | (oldC ? 1 : 0);
    setFlag(FLAG_C, (old & 0x80) != 0);
    setFlag(FLAG_Z, v == 0);
    setFlag(FLAG_H, (v & 0x10) != 0);
    setFlag(FLAG_V, old >= 0x40 && old < 0xC0);
    return v;
}

uint8_t LH5801::op_ror(uint8_t v) {
    uint8_t old = v;
    bool oldC = flagC();
    v = (v >> 1) | (oldC ? 0x80 : 0);
    setFlag(FLAG_C, (old & 0x01) != 0);
    setFlag(FLAG_Z, v == 0);
    setFlag(FLAG_H, (v & 0x08) != 0);
    setFlag(FLAG_V, ((old & 0x01) && (v & 0x02)) || ((old & 0x02) && (v & 0x01)));
    return v;
}

uint8_t LH5801::op_shl(uint8_t v) {
    uint8_t old = v;
    v = v << 1;
    setFlag(FLAG_C, (old & 0x80) != 0);
    setFlag(FLAG_Z, v == 0);
    setFlag(FLAG_H, (old & 0x08) != 0);
    setFlag(FLAG_V, old >= 0x40 && old < 0xC0);
    return v;
}

uint8_t LH5801::op_shr(uint8_t v) {
    uint8_t old = v;
    v = v >> 1;
    setFlag(FLAG_C, (old & 0x01) != 0);
    setFlag(FLAG_Z, v == 0);
    setFlag(FLAG_H, (v & 0x08) != 0);
    setFlag(FLAG_V, ((old & 0x01) && (v & 0x02)) || ((old & 0x02) && (v & 0x01)));
    return v;
}

// Vector subroutine jump helper
int LH5801::vectorSubroutineJump(uint8_t vecOffset) {
    // Push P onto stack (PL first, then PH)
    push8(P & 0xFF);
    push8((P >> 8) & 0xFF);
    // Load P from vector table at FF00+offset
    uint8_t ph = readME0(0xFF00 + vecOffset);
    uint8_t pl = readME0(0xFF00 + vecOffset + 1);
    P = (uint16_t(ph) << 8) | pl;
    setFlag(FLAG_Z, false);
    return 17;
}

// Interrupt handling
void LH5801::triggerNMI() {
    push8(P & 0xFF);
    push8((P >> 8) & 0xFF);
    // NMI vector at FFFC/FFFD
    uint8_t ph = readME0(0xFFFC);
    uint8_t pl = readME0(0xFFFD);
    P = (uint16_t(ph) << 8) | pl;
    halted = false;
}

void LH5801::enterInterrupt(uint16_t vec) {
    push8(T);
    push8(P & 0xFF);
    push8((P >> 8) & 0xFF);
    setFlag(FLAG_IE, false);
    uint8_t ph = readME0(vec);
    uint8_t pl = readME0(vec + 1);
    P = (uint16_t(ph) << 8) | pl;
}

void LH5801::clockTimer(int cycles) {
    tmPrescale += cycles;
    while (tmPrescale >= TIMER_DIVIDER) {
        tmPrescale -= TIMER_DIVIDER;
        // Polynomial step per the TRM "POLINOMINAL COUNTER" table, whose
        // "count number" is the number of PhiF pulses until the interrupt
        // when that value is loaded (1FF -> 511 = full cycle, 0FF -> 510,
        // 07F -> 509 ... 057 -> 63). Successive values: 1FF, 0FF, 07F, 03F,
        // 01F, 00F, 107, 183, ... i.e. shift right, feedback TM0 xor TM4.
        // The ROM idles with AM0 57H: 63 * 64 cycles = 3.1 ms per wake-up.
        uint16_t fb = (TM ^ (TM >> 4)) & 1;
        TM = (uint16_t)((TM >> 1) | (fb << 8));
        if (TM == 0x1FF) timerIRQPending = true;
    }
}

// Execute one instruction (or service an interrupt / idle while halted)
int LH5801::step() {
    if (offMode) {
        // Clock stopped: nothing runs (the timer included) until ON.
        // Still report elapsed time so the host's real-time pacing works.
        totalCycles += TIMER_DIVIDER;
        return TIMER_DIVIDER;
    }

    // Interrupts may be taken only if the previous instruction was not
    // SIE/ATT/RTI (1-instruction inhibit).
    bool canIRQ = (irqInhibit == 0);
    if (irqInhibit > 0) irqInhibit--;

    bool miRequest = ioPort && ioPort->interruptRequest();

    if (halted) {
        if (timerIRQPending || miRequest) {
            halted = false;          // any request releases HLT
        } else {
            clockTimer(TIMER_DIVIDER);
            totalCycles += TIMER_DIVIDER;
            return TIMER_DIVIDER;
        }
    }

    // Priority (MAME/TRM): NMI > timer > MI. NMI is unused on the PC-1500.
    if (canIRQ && flagIE()) {
        if (timerIRQPending) {
            timerIRQPending = false;
            enterInterrupt(0xFFFA);  // timer -> E22C on the PC-1500
            clockTimer(8);
            totalCycles += 8;
            return 8;
        }
        if (miRequest) {
            enterInterrupt(0xFFF8);  // LH5811 INT -> E171 on the PC-1500
            clockTimer(8);
            totalCycles += 8;
            return 8;
        }
    }

    uint8_t op = fetch();
    int cycles;

    if (op == 0xFD) {
        // FD prefix: ME1 area access variants
        op = fetch();
        cycles = executeFD(op);
    } else {
        cycles = executeMain(op);
    }

    clockTimer(cycles);
    totalCycles += cycles;
    return cycles;
}

// Main opcode execution (based on the Sharp PC-1500 Technical Reference Manual)
// Complete rewrite with correct opcode mappings
int LH5801::executeMain(uint8_t op) {
    uint8_t imm;
    uint16_t addr;
    uint8_t offset;  // Use unsigned for branch offset

    switch (op) {
    // ===== SBC RL (0x00, 0x10, 0x20) =====
    case 0x00: A = alu_sub(A, X & 0xFF, flagC()); return 6;
    case 0x10: A = alu_sub(A, Y & 0xFF, flagC()); return 6;
    case 0x20: A = alu_sub(A, U & 0xFF, flagC()); return 6;

    // ===== SBC RH (0x80, 0x90, 0xA0) =====
    case 0x80: A = alu_sub(A, (X >> 8) & 0xFF, flagC()); return 6;
    case 0x90: A = alu_sub(A, (Y >> 8) & 0xFF, flagC()); return 6;
    case 0xA0: A = alu_sub(A, (U >> 8) & 0xFF, flagC()); return 6;

    // ===== SBC (R) (0x01, 0x11, 0x21) =====
    case 0x01: A = alu_sub(A, readME0(X), flagC()); return 7;
    case 0x11: A = alu_sub(A, readME0(Y), flagC()); return 7;
    case 0x21: A = alu_sub(A, readME0(U), flagC()); return 7;

    // ===== SBC (a,b) (0xA1) =====
    case 0xA1: addr = fetch16(); A = alu_sub(A, readME0(addr), flagC()); return 13;

    // ===== ADC RL (0x02, 0x12, 0x22) =====
    case 0x02: A = alu_add(A, X & 0xFF, flagC()); return 6;
    case 0x12: A = alu_add(A, Y & 0xFF, flagC()); return 6;
    case 0x22: A = alu_add(A, U & 0xFF, flagC()); return 6;

    // ===== ADC RH (0x82, 0x92, 0xA2) =====
    case 0x82: A = alu_add(A, (X >> 8) & 0xFF, flagC()); return 6;
    case 0x92: A = alu_add(A, (Y >> 8) & 0xFF, flagC()); return 6;
    case 0xA2: A = alu_add(A, (U >> 8) & 0xFF, flagC()); return 6;

    // ===== ADC (R) (0x03, 0x13, 0x23) =====
    case 0x03: A = alu_add(A, readME0(X), flagC()); return 7;
    case 0x13: A = alu_add(A, readME0(Y), flagC()); return 7;
    case 0x23: A = alu_add(A, readME0(U), flagC()); return 7;

    // ===== ADC (a,b) (0xA3) =====
    case 0xA3: addr = fetch16(); A = alu_add(A, readME0(addr), flagC()); return 13;

    // ===== LDA RL (0x04, 0x14, 0x24) =====
    case 0x04: A = X & 0xFF; setZFlag(A); return 5;
    case 0x14: A = Y & 0xFF; setZFlag(A); return 5;
    case 0x24: A = U & 0xFF; setZFlag(A); return 5;

    // ===== LDA RH (0x84, 0x94, 0xA4) =====
    case 0x84: A = (X >> 8) & 0xFF; setZFlag(A); return 5;
    case 0x94: A = (Y >> 8) & 0xFF; setZFlag(A); return 5;
    case 0xA4: A = (U >> 8) & 0xFF; setZFlag(A); return 5;

    // ===== LDA (R) (0x05, 0x15, 0x25) =====
    case 0x05: A = readME0(X); setZFlag(A); return 6;
    case 0x15: A = readME0(Y); setZFlag(A); return 6;
    case 0x25: A = readME0(U); setZFlag(A); return 6;

    // ===== LDA (a,b) (0xA5) =====
    case 0xA5: addr = fetch16(); A = readME0(addr); setZFlag(A); return 12;

    // ===== CPA RL (0x06, 0x16, 0x26) =====
    case 0x06: alu_cmp(A, X & 0xFF); return 6;
    case 0x16: alu_cmp(A, Y & 0xFF); return 6;
    case 0x26: alu_cmp(A, U & 0xFF); return 6;

    // ===== CPA RH (0x86, 0x96, 0xA6) =====
    case 0x86: alu_cmp(A, (X >> 8) & 0xFF); return 6;
    case 0x96: alu_cmp(A, (Y >> 8) & 0xFF); return 6;
    case 0xA6: alu_cmp(A, (U >> 8) & 0xFF); return 6;

    // ===== CPA (R) (0x07, 0x17, 0x27) =====
    case 0x07: alu_cmp(A, readME0(X)); return 7;
    case 0x17: alu_cmp(A, readME0(Y)); return 7;
    case 0x27: alu_cmp(A, readME0(U)); return 7;

    // ===== CPA (a,b) (0xA7) =====
    case 0xA7: addr = fetch16(); alu_cmp(A, readME0(addr)); return 13;

    // ===== STA RH (0x08, 0x18, 0x28) =====
    case 0x08: setRegHi(X, A); return 5;
    case 0x18: setRegHi(Y, A); return 5;
    case 0x28: setRegHi(U, A); return 5;

    // ===== AND (R) (0x09, 0x19, 0x29) =====
    case 0x09: A = alu_and(A, readME0(X)); return 7;
    case 0x19: A = alu_and(A, readME0(Y)); return 7;
    case 0x29: A = alu_and(A, readME0(U)); return 7;

    // ===== ORA (R) (0x0B, 0x1B, 0x2B) =====
    case 0x0B: A = alu_ora(A, readME0(X)); return 7;
    case 0x1B: A = alu_ora(A, readME0(Y)); return 7;
    case 0x2B: A = alu_ora(A, readME0(U)); return 7;

    // ===== DCS (R) (0x0C, 0x1C, 0x2C) =====
    case 0x0C: A = alu_dcs(A, readME0(X), flagC()); return 13;
    case 0x1C: A = alu_dcs(A, readME0(Y), flagC()); return 13;
    case 0x2C: A = alu_dcs(A, readME0(U), flagC()); return 13;

    // ===== EOR (R) (0x0D, 0x1D, 0x2D) =====
    case 0x0D: A = alu_eor(A, readME0(X)); return 7;
    case 0x1D: A = alu_eor(A, readME0(Y)); return 7;
    case 0x2D: A = alu_eor(A, readME0(U)); return 7;

    // ===== STA (R) (0x0E, 0x1E, 0x2E) =====
    case 0x0E: writeME0(X, A); return 6;
    case 0x1E: writeME0(Y, A); return 6;
    case 0x2E: writeME0(U, A); return 6;

    // ===== BIT (R) (0x0F, 0x1F, 0x2F) =====
    case 0x0F: setZFlag(A & readME0(X)); return 7;
    case 0x1F: setZFlag(A & readME0(Y)); return 7;
    case 0x2F: setZFlag(A & readME0(U)); return 7;

    // ===== Implicit zero-operand ops (0x30-0x36, "VL" reads as 0) =====
    case 0x30: A = alu_sub(A, 0, flagC()); return 6;  // SBC 0
    case 0x32: A = alu_add(A, 0, flagC()); return 6;  // ADC 0
    case 0x34: A = 0; setZFlag(A); return 5;           // LDA 0
    case 0x36: alu_cmp(A, 0); return 6;                // CPA 0

    // ===== NOP (0x38) =====
    case 0x38: return 5;

    // ===== INC RL (0x40, 0x50, 0x60) =====
    case 0x40: setRegLo(X, alu_inc(X & 0xFF)); return 5;
    case 0x50: setRegLo(Y, alu_inc(Y & 0xFF)); return 5;
    case 0x60: setRegLo(U, alu_inc(U & 0xFF)); return 5;

    // ===== SIN R (0x41, 0x51, 0x61) — store, post-increment =====
    case 0x41: writeME0(X, A); X++; return 6;
    case 0x51: writeME0(Y, A); Y++; return 6;
    case 0x61: writeME0(U, A); U++; return 6;

    // ===== DEC RL (0x42, 0x52, 0x62) =====
    case 0x42: setRegLo(X, alu_dec(X & 0xFF)); return 5;
    case 0x52: setRegLo(Y, alu_dec(Y & 0xFF)); return 5;
    case 0x62: setRegLo(U, alu_dec(U & 0xFF)); return 5;

    // ===== SDE R (0x43, 0x53, 0x63) — store, post-decrement =====
    case 0x43: writeME0(X, A); X--; return 6;
    case 0x53: writeME0(Y, A); Y--; return 6;
    case 0x63: writeME0(U, A); U--; return 6;

    // ===== INC R 16-bit (0x44, 0x54, 0x64) =====
    case 0x44: X++; return 5;
    case 0x54: Y++; return 5;
    case 0x64: U++; return 5;

    // ===== LIN R (0x45, 0x55, 0x65) — load, post-increment, sets Z =====
    case 0x45: A = readME0(X); setZFlag(A); X++; return 6;
    case 0x55: A = readME0(Y); setZFlag(A); Y++; return 6;
    case 0x65: A = readME0(U); setZFlag(A); U++; return 6;

    // ===== DEC R 16-bit (0x46, 0x56, 0x66) =====
    case 0x46: X--; return 5;
    case 0x56: Y--; return 5;
    case 0x66: U--; return 5;

    // ===== LDE R (0x47, 0x57, 0x67) — load, post-decrement, sets Z =====
    case 0x47: A = readME0(X); setZFlag(A); X--; return 6;
    case 0x57: A = readME0(Y); setZFlag(A); Y--; return 6;
    case 0x67: A = readME0(U); setZFlag(A); U--; return 6;

    // ===== LDI XH,i (0x48) =====
    case 0x48: imm = fetch(); setRegHi(X, imm); return 6;

    // ===== ANI (X),i (0x49) =====
    case 0x49: {
        imm = fetch();
        uint8_t val = readME0(X);
        writeME0(X, alu_and(val, imm));
        return 13;
    }

    // ===== LDI XL,i (0x4A) =====
    case 0x4A: imm = fetch(); setRegLo(X, imm); return 6;

    // ===== ORI (X),i (0x4B) =====
    case 0x4B: {
        imm = fetch();
        uint8_t val = readME0(X);
        writeME0(X, alu_ora(val, imm));
        return 13;
    }

    // ===== CPI XH,i (0x4C) =====
    case 0x4C: imm = fetch(); alu_cmp((X >> 8) & 0xFF, imm); return 7;

    // ===== BII (X),i (0x4D) =====
    case 0x4D: {
        imm = fetch();
        setZFlag(readME0(X) & imm);
        return 10;
    }

    // ===== CPI XL,i (0x4E) =====
    case 0x4E: imm = fetch(); alu_cmp(X & 0xFF, imm); return 7;

    // ===== ADI (X),i (0x4F) =====
    case 0x4F: {
        imm = fetch();
        uint8_t val = readME0(X);
        writeME0(X, alu_add(val, imm, false));
        return 13;
    }

    // ===== LDI YH,i (0x58) =====
    case 0x58: imm = fetch(); setRegHi(Y, imm); return 6;

    // ===== ANI (Y),i (0x59) =====
    case 0x59: {
        imm = fetch();
        uint8_t val = readME0(Y);
        writeME0(Y, alu_and(val, imm));
        return 13;
    }

    // ===== LDI YL,i (0x5A) =====
    case 0x5A: imm = fetch(); setRegLo(Y, imm); return 6;

    // ===== ORI (Y),i (0x5B) =====
    case 0x5B: {
        imm = fetch();
        uint8_t val = readME0(Y);
        writeME0(Y, alu_ora(val, imm));
        return 13;
    }

    // ===== CPI YH,i (0x5C) =====
    case 0x5C: imm = fetch(); alu_cmp((Y >> 8) & 0xFF, imm); return 7;

    // ===== BII (Y),i (0x5D) =====
    case 0x5D: {
        imm = fetch();
        setZFlag(readME0(Y) & imm);
        return 10;
    }

    // ===== CPI YL,i (0x5E) =====
    case 0x5E: imm = fetch(); alu_cmp(Y & 0xFF, imm); return 7;

    // ===== ADI (Y),i (0x5F) =====
    case 0x5F: {
        imm = fetch();
        uint8_t val = readME0(Y);
        writeME0(Y, alu_add(val, imm, false));
        return 13;
    }

    // ===== LDI UH,i (0x68) =====
    case 0x68: imm = fetch(); setRegHi(U, imm); return 6;

    // ===== ANI (U),i (0x69) =====
    case 0x69: {
        imm = fetch();
        uint8_t val = readME0(U);
        writeME0(U, alu_and(val, imm));
        return 13;
    }

    // ===== LDI UL,i (0x6A) =====
    case 0x6A: imm = fetch(); setRegLo(U, imm); return 6;

    // ===== ORI (U),i (0x6B) =====
    case 0x6B: {
        imm = fetch();
        uint8_t val = readME0(U);
        writeME0(U, alu_ora(val, imm));
        return 13;
    }

    // ===== CPI UH,i (0x6C) =====
    case 0x6C: imm = fetch(); alu_cmp((U >> 8) & 0xFF, imm); return 7;

    // ===== BII (U),i (0x6D) =====
    case 0x6D: {
        imm = fetch();
        setZFlag(readME0(U) & imm);
        return 10;
    }

    // ===== CPI UL,i (0x6E) =====
    case 0x6E: imm = fetch(); alu_cmp(U & 0xFF, imm); return 7;

    // ===== ADI (U),i (0x6F) =====
    case 0x6F: {
        imm = fetch();
        uint8_t val = readME0(U);
        writeME0(U, alu_add(val, imm, false));
        return 13;
    }

    // ===== S-register indexed operations (0x70-0x7F) =====
    // Same pattern as X(0x40-0x4F), Y(0x50-0x5F), U(0x60-0x6F)
    case 0x70: setRegLo(S, alu_inc(S & 0xFF)); return 5;      // INC SL
    case 0x71: writeME0(S, A); S--; return 6;                   // STA (S-), A
    case 0x72: setRegHi(S, alu_inc((S >> 8) & 0xFF)); return 5; // INC SH
    case 0x73: writeME0(S, A); S++; return 6;                   // STA (S+), A
    case 0x74: setRegLo(S, alu_dec(S & 0xFF)); return 5;       // DEC SL
    case 0x75: A = readME0(S); S++; return 6;                   // LDA A,(S+)
    case 0x76: setRegHi(S, alu_dec((S >> 8) & 0xFF)); return 5; // DEC SH
    case 0x77: A = readME0(S); S--; return 6;                   // LDA A,(S-)
    case 0x78: setRegHi(S, fetch()); return 6;                  // LDA SH,i
    case 0x79: {                                                 // ANI (S),i
        imm = fetch();
        uint8_t val = readME0(S);
        writeME0(S, alu_and(val, imm));
        return 13;
    }
    case 0x7A: setRegLo(S, fetch()); return 6;                  // LDA SL,i
    case 0x7B: {                                                 // ORI (S),i
        imm = fetch();
        uint8_t val = readME0(S);
        writeME0(S, alu_ora(val, imm));
        return 13;
    }
    case 0x7C: alu_cmp((S >> 8) & 0xFF, fetch()); return 7;     // CPI SH,i
    case 0x7D: {                                                 // BII (S),i
        imm = fetch();
        setZFlag(readME0(S) & imm);
        return 10;
    }
    case 0x7E: alu_cmp(S & 0xFF, fetch()); return 7;            // CPI SL,i
    case 0x7F: {                                                 // ADI (S),i
        imm = fetch();
        uint8_t val = readME0(S);
        writeME0(S, alu_add(val, imm, false));
        return 13;
    }

    // ===== BCR (C=0) forward (0x81) =====
    case 0x81: {
        offset = fetch();
        if (!flagC()) { P += offset; return 10; }
        return 8;
    }

    // ===== BCS (C=1) forward (0x83) =====
    case 0x83: {
        offset = fetch();
        if (flagC()) { P += offset; return 10; }
        return 8;
    }

    // ===== BHR (H=0) forward (0x85) =====
    case 0x85: {
        offset = fetch();
        if (!flagH()) { P += offset; return 10; }
        return 8;
    }

    // ===== BHS (H=1) forward (0x87) =====
    case 0x87: {
        offset = fetch();
        if (flagH()) { P += offset; return 10; }
        return 8;
    }

    // ===== LOP (0x88): UL--; if no borrow, P -= offset =====
    case 0x88: {
        uint8_t ul = U & 0xFF;
        uint8_t newUL = ul - 1;
        setRegLo(U, newUL);
        bool borrowed = (ul == 0);  // if ul was 0, it wrapped (borrowed)
        offset = fetch();
        if (!borrowed) {  // no borrow means original ul was not 0
            P -= offset;  // backward branch
            return 11;
        }
        return 8;
    }

    // ===== BZR (Z=0) forward (0x89) =====
    case 0x89: {
        offset = fetch();
        if (!flagZ()) { P += offset; return 10; }
        return 8;
    }

    // ===== RTI (0x8A) =====
    case 0x8A: {
        P = pop16();
        T = pop8();
        if (flagIE()) irqInhibit = 1; // Inhibit IRQ for 1 instruction after RTI
        return 14;
    }

    // ===== BZS (Z=1) forward (0x8B) =====
    case 0x8B: {
        offset = fetch();
        if (flagZ()) { P += offset; return 10; }
        return 8;
    }

    // ===== DCA (X) (0x8C) =====
    case 0x8C: A = alu_dca(A, readME0(X), flagC()); return 15;

    // ===== BVR (V=0) forward (0x8D) =====
    case 0x8D: {
        offset = fetch();
        if (!flagV()) { P += offset; return 10; }
        return 8;
    }

    // ===== BCH forward (0x8E) =====
    case 0x8E: {
        offset = fetch();
        P += offset;
        return 8;
    }

    // ===== BVS (V=1) forward (0x8F) =====
    case 0x8F: {
        offset = fetch();
        if (flagV()) { P += offset; return 10; }
        return 8;
    }

    // ===== BCR (C=0) backward (0x91) =====
    case 0x91: {
        offset = fetch();
        if (!flagC()) { P -= offset; return 10; }
        return 8;
    }

    // ===== BCS (C=1) backward (0x93) =====
    case 0x93: {
        offset = fetch();
        if (flagC()) { P -= offset; return 10; }
        return 8;
    }

    // ===== BHR (H=0) backward (0x95) =====
    case 0x95: {
        offset = fetch();
        if (!flagH()) { P -= offset; return 10; }
        return 8;
    }

    // ===== BHS (H=1) backward (0x97) =====
    case 0x97: {
        offset = fetch();
        if (flagH()) { P -= offset; return 10; }
        return 8;
    }

    // ===== BZR (Z=0) backward (0x99) =====
    case 0x99: {
        offset = fetch();
        if (!flagZ()) { P -= offset; return 10; }
        return 8;
    }

    // ===== RTN (0x9A) =====
    case 0x9A: {
        P = pop16();
        return 11;
    }

    // ===== BZS (Z=1) backward (0x9B) =====
    case 0x9B: {
        offset = fetch();
        if (flagZ()) { P -= offset; return 10; }
        return 8;
    }

    // ===== DCA (Y) (0x9C) =====
    case 0x9C: A = alu_dca(A, readME0(Y), flagC()); return 15;

    // ===== BVR (V=0) backward (0x9D) =====
    case 0x9D: {
        offset = fetch();
        if (!flagV()) { P -= offset; return 10; }
        return 8;
    }

    // ===== BCH backward (0x9E) =====
    case 0x9E: {
        offset = fetch();
        P -= offset;
        return 9;
    }

    // ===== BVS (V=1) backward (0x9F) =====
    case 0x9F: {
        offset = fetch();
        if (flagV()) { P -= offset; return 10; }
        return 8;
    }

    // ===== STA RL (0x0A, 0x1A, 0x2A) =====
    case 0x0A: setRegLo(X, A); return 5;
    case 0x1A: setRegLo(Y, A); return 5;
    case 0x2A: setRegLo(U, A); return 5;

    // ===== STA (a,b) (0xAE) =====
    case 0xAE: addr = fetch16(); writeME0(addr, A); return 12;

    // ===== LDI S,ij (0xAA) =====
    case 0xAA: S = fetch16(); return 6;

    // ===== AND (a,b) (0xA9) =====
    case 0xA9: addr = fetch16(); A = alu_and(A, readME0(addr)); return 13;

    // ===== ORA (a,b) (0xAB) =====
    case 0xAB: addr = fetch16(); A = alu_ora(A, readME0(addr)); return 13;

    // ===== EOR (a,b) (0xAD) =====
    case 0xAD: addr = fetch16(); A = alu_eor(A, readME0(addr)); return 13;

    // ===== BIT (a,b) (0xAF) =====
    case 0xAF: addr = fetch16(); setZFlag(A & readME0(addr)); return 13;

    // ===== DCA (U) (0xAC) =====
    case 0xAC: A = alu_dca(A, readME0(U), flagC()); return 15;

    // ===== SBI A,i (0xB1) — subtract immediate WITH borrow (like SBC) =====
    case 0xB1: imm = fetch(); A = alu_sub(A, imm, flagC()); return 7;

    // ===== ADI A,i (0xB3) — add immediate WITH carry (like ADC) =====
    case 0xB3: imm = fetch(); A = alu_add(A, imm, flagC()); return 7;

    // ===== LDI A,i (0xB5) =====
    case 0xB5: imm = fetch(); A = imm; setZFlag(A); return 5;

    // ===== CPI A,i (0xB7) =====
    case 0xB7: imm = fetch(); alu_cmp(A, imm); return 7;

    // ===== RPV (0xB8) =====
    case 0xB8: PV_ff = false; return 4;

    // ===== ANI A,i (0xB9) =====
    case 0xB9: imm = fetch(); A = alu_and(A, imm); return 7;

    // ===== ORI A,i (0xBB) =====
    case 0xBB: imm = fetch(); A = alu_ora(A, imm); return 7;

    // ===== EAI A,i (0xBD) =====
    case 0xBD: imm = fetch(); A = alu_eor(A, imm); return 7;

    // ===== BII A,i (0xBF) =====
    case 0xBF: imm = fetch(); setZFlag(A & imm); return 7;

    // ===== Vector conditional calls (C1, C3, C5, C7, C9, CB, CD, CF) =====
    // 2-byte instructions: opcode + vector number. Vector address is read
    // from FF00+nr. Conditions follow the branch pattern (odd ops: 1=reset,
    // 3=set), verified against MAME and PockEmul. Z is cleared afterwards
    // whether or not the call is taken.
    // VCR (C=0) (0xC1)
    case 0xC1: {
        imm = fetch();
        bool taken = !flagC();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VCS (C=1) (0xC3)
    case 0xC3: {
        imm = fetch();
        bool taken = flagC();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VHR (H=0) (0xC5)
    case 0xC5: {
        imm = fetch();
        bool taken = !flagH();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VHS (H=1) (0xC7)
    case 0xC7: {
        imm = fetch();
        bool taken = flagH();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VZR (Z=0) (0xC9)
    case 0xC9: {
        imm = fetch();
        bool taken = !flagZ();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VZS (Z=1) (0xCB)
    case 0xCB: {
        imm = fetch();
        bool taken = flagZ();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // VMJ (unconditional vector call) (0xCD)
    case 0xCD: {
        imm = fetch();
        push16(P);
        uint8_t ph = readME0(0xFF00 + imm);
        uint8_t pl = readME0(0xFF00 + imm + 1);
        P = (uint16_t(ph) << 8) | pl;
        setFlag(FLAG_Z, false);
        return 20;
    }

    // VVS (V=1) (0xCF)
    case 0xCF: {
        imm = fetch();
        bool taken = flagV();
        if (taken) {
            push16(P);
            uint8_t ph = readME0(0xFF00 + imm);
            uint8_t pl = readME0(0xFF00 + imm + 1);
            P = (uint16_t(ph) << 8) | pl;
        }
        setFlag(FLAG_Z, false);
        return taken ? 21 : 8;
    }

    // ===== VEJ (unconditional vector subroutine jumps) - even C0-F6 =====
    case 0xC0: return vectorSubroutineJump(0xC0);
    case 0xC2: return vectorSubroutineJump(0xC2);
    case 0xC4: return vectorSubroutineJump(0xC4);
    case 0xC6: return vectorSubroutineJump(0xC6);
    case 0xC8: return vectorSubroutineJump(0xC8);
    case 0xCA: return vectorSubroutineJump(0xCA);
    case 0xCC: return vectorSubroutineJump(0xCC);
    case 0xCE: return vectorSubroutineJump(0xCE);
    case 0xD0: return vectorSubroutineJump(0xD0);
    case 0xD2: return vectorSubroutineJump(0xD2);
    case 0xD4: return vectorSubroutineJump(0xD4);
    case 0xD6: return vectorSubroutineJump(0xD6);
    case 0xE0: return vectorSubroutineJump(0xE0);
    case 0xE2: return vectorSubroutineJump(0xE2);
    case 0xE4: return vectorSubroutineJump(0xE4);
    case 0xE6: return vectorSubroutineJump(0xE6);
    case 0xE8: return vectorSubroutineJump(0xE8);
    case 0xEA: return vectorSubroutineJump(0xEA);
    case 0xEC: return vectorSubroutineJump(0xEC);
    case 0xEE: return vectorSubroutineJump(0xEE);
    case 0xF0: return vectorSubroutineJump(0xF0);
    case 0xF2: return vectorSubroutineJump(0xF2);
    case 0xF4: return vectorSubroutineJump(0xF4);
    case 0xF6: return vectorSubroutineJump(0xF6);

    // ===== Rotate/Shift =====
    case 0xD1: A = op_ror(A); return 9;  // ROR
    case 0xD3: {                           // DRR (X) — digit rotate right
        // Per MAME/PockEmul: A' = M; M' = (A << 4) | (M >> 4)
        uint8_t m = readME0(X);
        uint8_t newM = (uint8_t)((A << 4) | (m >> 4));
        A = m;
        writeME0(X, newM);
        return 12;
    }
    case 0xD5: A = op_shr(A); return 9;  // SHR
    case 0xD7: {                           // DRL (X) — digit rotate left
        // Per MAME/PockEmul: A' = M; M' = (M << 4) | (A >> 4)
        uint8_t m = readME0(X);
        uint8_t newM = (uint8_t)((m << 4) | (A >> 4));
        A = m;
        writeME0(X, newM);
        return 12;
    }
    case 0xDB: A = op_rol(A); return 8;  // ROL
    case 0xD9: A = op_shl(A); return 6;  // SHL

    // ===== VEJ D8, DA, DC, DE =====
    case 0xD8: return vectorSubroutineJump(0xD8);
    case 0xDA: return vectorSubroutineJump(0xDA);
    case 0xDC: return vectorSubroutineJump(0xDC);
    case 0xDE: return vectorSubroutineJump(0xDE);

    // ===== Absolute with immediate =====
    // ANI (a,b),i (0xE9)
    case 0xE9: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME0(addr);
        writeME0(addr, alu_and(val, imm));
        return 19;
    }

    // ORI (a,b),i (0xEB)
    case 0xEB: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME0(addr);
        writeME0(addr, alu_ora(val, imm));
        return 19;
    }

    // BII (a,b),i (0xED)
    case 0xED: {
        addr = fetch16();
        imm = fetch();
        setZFlag(readME0(addr) & imm);
        return 16;
    }

    // ADI (a,b),i (0xEF)
    case 0xEF: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME0(addr);
        writeME0(addr, alu_add(val, imm, false));
        return 19;
    }

    // ===== SPU (0xE1) =====
    case 0xE1: PU_ff = true; return 4;

    // ===== RPU (0xE3) =====
    case 0xE3: PU_ff = false; return 4;

    // ===== Block transfer/search =====
    case 0xF5: {  // TIN
        writeME0(Y, readME0(X));
        X++;
        Y++;
        return 7;
    }
    case 0xF7: {  // CIN
        alu_cmp(A, readME0(X));
        X++;
        return 7;
    }

    // ===== AEX (nibble swap) (0xF1) =====
    case 0xF1: A = ((A & 0x0F) << 4) | ((A & 0xF0) >> 4); return 6;

    // ===== Flag operations =====
    case 0xFB: setFlag(FLAG_C, true); return 4;   // SEC
    case 0xF9: setFlag(FLAG_C, false); return 4;  // REC

    // ===== Jump =====
    case 0xBA: {  // JMP ij
        addr = fetch16();
        P = addr;
        return 12;
    }

    // ===== SJP (subroutine jump) (0xBE) =====
    case 0xBE: {
        addr = fetch16();
        push16(P);
        P = addr;
        return 19;
    }

    // ===== SPV (0xA8) =====
    case 0xA8: PV_ff = true; return 4;

    // ===== INC/DEC A =====
    case 0xDD: A = alu_inc(A); return 5;
    case 0xDF: A = alu_dec(A); return 5;

    default: return 5;  // Unhandled opcode: treat as NOP
    }
}

// FD-prefixed opcodes (ME1 area access and special operations)
int LH5801::executeFD(uint8_t op) {
    uint16_t addr;
    uint8_t imm;

    switch (op) {
    // ===== SBC #(R) (ME1 indirect) =====
    case 0x01: A = alu_sub(A, readME1(X), flagC()); return 11;
    case 0x11: A = alu_sub(A, readME1(Y), flagC()); return 11;
    case 0x21: A = alu_sub(A, readME1(U), flagC()); return 11;

    // ===== ADC #(R) (ME1 indirect) =====
    case 0x03: A = alu_add(A, readME1(X), flagC()); return 11;
    case 0x13: A = alu_add(A, readME1(Y), flagC()); return 11;
    case 0x23: A = alu_add(A, readME1(U), flagC()); return 11;

    // ===== LDA #(R) (ME1 indirect) =====
    case 0x05: A = readME1(X); setZFlag(A); return 10;
    case 0x15: A = readME1(Y); setZFlag(A); return 10;
    case 0x25: A = readME1(U); setZFlag(A); return 10;

    // ===== CPA #(R) (ME1 indirect) =====
    case 0x07: alu_cmp(A, readME1(X)); return 11;
    case 0x17: alu_cmp(A, readME1(Y)); return 11;
    case 0x27: alu_cmp(A, readME1(U)); return 11;

    // ===== STA #(R) (ME1 indirect) =====
    case 0x0E: writeME1(X, A); return 10;
    case 0x1E: writeME1(Y, A); return 10;
    case 0x2E: writeME1(U, A); return 10;

    // ===== AND #(R) (ME1 indirect) =====
    case 0x09: A = alu_and(A, readME1(X)); return 11;
    case 0x19: A = alu_and(A, readME1(Y)); return 11;
    case 0x29: A = alu_and(A, readME1(U)); return 11;

    // ===== ORA #(R) (ME1 indirect) =====
    case 0x0B: A = alu_ora(A, readME1(X)); return 11;
    case 0x1B: A = alu_ora(A, readME1(Y)); return 11;
    case 0x2B: A = alu_ora(A, readME1(U)); return 11;

    // ===== DCS #(R) (ME1 indirect) =====
    case 0x0C: A = alu_dcs(A, readME1(X), flagC()); return 17;
    case 0x1C: A = alu_dcs(A, readME1(Y), flagC()); return 17;
    case 0x2C: A = alu_dcs(A, readME1(U), flagC()); return 17;

    // ===== EOR #(R) (ME1 indirect) =====
    case 0x0D: A = alu_eor(A, readME1(X)); return 11;
    case 0x1D: A = alu_eor(A, readME1(Y)); return 11;
    case 0x2D: A = alu_eor(A, readME1(U)); return 11;

    // ===== BIT #(R) (ME1 indirect) =====
    case 0x0F: setZFlag(A & readME1(X)); return 11;
    case 0x1F: setZFlag(A & readME1(Y)); return 11;
    case 0x2F: setZFlag(A & readME1(U)); return 11;

    // ===== LDX R→X =====
    case 0x08: /* X = X */ return 11;      // LDX X (nop)
    case 0x18: X = Y; return 11;          // LDX Y
    case 0x28: X = U; return 11;          // LDX U
    case 0x48: X = S; return 11;          // LDX S
    case 0x58: X = P; return 11;          // LDX P

    // ===== POP R (from stack) =====
    case 0x0A: X = pop16(); return 15;    // POP X
    case 0x1A: Y = pop16(); return 15;    // POP Y
    case 0x2A: U = pop16(); return 15;    // POP U

    // ===== STX X→R =====
    case 0x4A: /* X = X */ return 11;      // STX X (nop)
    case 0x5A: Y = X; return 11;          // STX Y
    case 0x6A: U = X; return 11;          // STX U
    case 0x4E: S = X; return 11;          // STX S
    case 0x5E: P = X; return 11;          // STX P

    // ===== INC RH =====
    case 0x40: setRegHi(X, alu_inc((X >> 8) & 0xFF)); return 9;
    case 0x50: setRegHi(Y, alu_inc((Y >> 8) & 0xFF)); return 9;
    case 0x60: setRegHi(U, alu_inc((U >> 8) & 0xFF)); return 9;

    // ===== DEC RH =====
    case 0x42: setRegHi(X, alu_dec((X >> 8) & 0xFF)); return 9;
    case 0x52: setRegHi(Y, alu_dec((Y >> 8) & 0xFF)); return 9;
    case 0x62: setRegHi(U, alu_dec((U >> 8) & 0xFF)); return 9;

    // ===== ANI #(R),i (ME1 indirect with immediate) =====
    case 0x49: {
        imm = fetch();
        uint8_t val = readME1(X);
        writeME1(X, alu_and(val, imm));
        return 17;
    }
    case 0x59: {
        imm = fetch();
        uint8_t val = readME1(Y);
        writeME1(Y, alu_and(val, imm));
        return 17;
    }
    case 0x69: {
        imm = fetch();
        uint8_t val = readME1(U);
        writeME1(U, alu_and(val, imm));
        return 17;
    }

    // ===== ORI #(R),i (ME1 indirect with immediate) =====
    case 0x4B: {
        imm = fetch();
        uint8_t val = readME1(X);
        writeME1(X, alu_ora(val, imm));
        return 17;
    }
    case 0x5B: {
        imm = fetch();
        uint8_t val = readME1(Y);
        writeME1(Y, alu_ora(val, imm));
        return 17;
    }
    case 0x6B: {
        imm = fetch();
        uint8_t val = readME1(U);
        writeME1(U, alu_ora(val, imm));
        return 17;
    }

    // ===== BII #(R),i (ME1 indirect with immediate) =====
    case 0x4D: {
        imm = fetch();
        setZFlag(readME1(X) & imm);
        return 14;
    }
    case 0x5D: {
        imm = fetch();
        setZFlag(readME1(Y) & imm);
        return 14;
    }
    case 0x6D: {
        imm = fetch();
        setZFlag(readME1(U) & imm);
        return 14;
    }

    // ===== ADI #(R),i (ME1 indirect with immediate) =====
    case 0x4F: {
        imm = fetch();
        uint8_t val = readME1(X);
        writeME1(X, alu_add(val, imm, false));
        return 17;
    }
    case 0x5F: {
        imm = fetch();
        uint8_t val = readME1(Y);
        writeME1(Y, alu_add(val, imm, false));
        return 17;
    }
    case 0x6F: {
        imm = fetch();
        uint8_t val = readME1(U);
        writeME1(U, alu_add(val, imm, false));
        return 17;
    }

    // ===== SBC #(a,b) (ME1 absolute addressing) =====
    case 0xA1: addr = fetch16(); A = alu_sub(A, readME1(addr), flagC()); return 17;

    // ===== ADC #(a,b) =====
    case 0xA3: addr = fetch16(); A = alu_add(A, readME1(addr), flagC()); return 17;

    // ===== LDA #(a,b) =====
    case 0xA5: addr = fetch16(); A = readME1(addr); setZFlag(A); return 16;

    // ===== CPA #(a,b) =====
    case 0xA7: addr = fetch16(); alu_cmp(A, readME1(addr)); return 17;

    // ===== STA #(a,b) =====
    case 0xAE: addr = fetch16(); writeME1(addr, A); return 16;

    // ===== AND #(a,b) =====
    case 0xA9: addr = fetch16(); A = alu_and(A, readME1(addr)); return 17;

    // ===== ORA #(a,b) =====
    case 0xAB: addr = fetch16(); A = alu_ora(A, readME1(addr)); return 17;

    // ===== EOR #(a,b) =====
    case 0xAD: addr = fetch16(); A = alu_eor(A, readME1(addr)); return 17;

    // ===== BIT #(a,b) =====
    case 0xAF: addr = fetch16(); setZFlag(A & readME1(addr)); return 17;

    // ===== SIE (set interrupt enable) =====
    case 0x81: setFlag(FLAG_IE, true); irqInhibit = 1; return 8; // SIE + inhibit

    // ===== RIE (reset interrupt enable) =====
    case 0xBE: setFlag(FLAG_IE, false); return 8;

    // ===== RDP (reset display) =====
    case 0xC0: DISP_ff = false; return 8;

    // ===== SDP (set display) =====
    case 0xC1: DISP_ff = true; return 8;

    // ===== PSH A =====
    case 0xC8: push8(A); return 11;

    // ===== POP A =====
    case 0x8A: A = pop8(); setZFlag(A); return 12;

    // ===== PSH X =====
    case 0x88: push16(X); return 14;

    // ===== PSH Y =====
    case 0x98: push16(Y); return 14;

    // ===== PSH U =====
    case 0xA8: push16(U); return 14;

    // ===== ATT (A to T status register) =====
    case 0xEC: T = A & 0x1F; if (flagIE()) irqInhibit = 1; return 9;

    // ===== TTA (T status to A) =====
    case 0xAA: A = T; setZFlag(A); return 9;

    // ===== ITA (input port to A) =====
    // Must dynamically read from IOPort, not cached inputPort.
    // The ROM keyboard scan writes different PA values and reads IN
    // multiple times per scan cycle; caching gives stale data.
    case 0xBA:
        A = ioPort ? ioPort->readKeyInput() : inputPort;
        setZFlag(A);
        return 9;

    // ===== DCA #(R) (ME1 indirect, BCD add) =====
    case 0x8C: A = alu_dca(A, readME1(X), flagC()); return 19;
    case 0x9C: A = alu_dca(A, readME1(Y), flagC()); return 19;
    case 0xAC: A = alu_dca(A, readME1(U), flagC()); return 19;

    // ===== HLT (halt until an interrupt request) =====
    case 0xB1: halted = true; return 9;

    // ===== OFF (power off: stop the clock until the ON key) =====
    case 0x4C: offMode = true; return 8;

    // ===== AM0 (timer, set low byte) =====
    case 0xCE: TM = (TM & 0x100) | A; return 9;

    // ===== AM1 (load A into timer with bit 8 set) =====
    case 0xDE: TM = (uint16_t)A | 0x100; return 9;

    // ===== CDV (divider clear) =====
    case 0x8E: return 8;

    // ===== ATP (A to output port) =====
    case 0xCC: return 9;

    // NOTE: there are no FD-prefixed vector calls — VMJ/VCx/VZx/VVx live on
    // the main opcode page (0xC1-0xCF odd). Per MAME/PockEmul, FD C3..CF
    // are illegal and fall through to the default below.

    // ===== ADR (16-bit register add with A) =====
    // ADR X
    case 0xCA: {
        uint16_t low = (X & 0xFF) + A;
        if (low > 0xFF) {
            X = ((X + 0x0100) & 0xFF00) | (low & 0xFF);
        } else {
            X = (X & 0xFF00) | (low & 0xFF);
        }
        return 11;
    }

    // ADR Y
    case 0xDA: {
        uint16_t low = (Y & 0xFF) + A;
        if (low > 0xFF) {
            Y = ((Y + 0x0100) & 0xFF00) | (low & 0xFF);
        } else {
            Y = (Y & 0xFF00) | (low & 0xFF);
        }
        return 11;
    }

    // ADR U
    case 0xEA: {
        uint16_t low = (U & 0xFF) + A;
        if (low > 0xFF) {
            U = ((U + 0x0100) & 0xFF00) | (low & 0xFF);
        } else {
            U = (U & 0xFF00) | (low & 0xFF);
        }
        return 11;
    }

    // ===== DRR #(X) (digit rotate right, ME1 variant) =====
    // Per MAME/PockEmul: A' = M; M' = (A << 4) | (M >> 4)
    case 0xD3: {
        uint8_t m = readME1(X);
        uint8_t newM = (uint8_t)((A << 4) | (m >> 4));
        A = m;
        writeME1(X, newM);
        return 16;
    }

    // ===== DRL #(X) (digit rotate left, ME1 variant) =====
    // Per MAME/PockEmul: A' = M; M' = (M << 4) | (A >> 4)
    case 0xD7: {
        uint8_t m = readME1(X);
        uint8_t newM = (uint8_t)((m << 4) | (A >> 4));
        A = m;
        writeME1(X, newM);
        return 16;
    }

    // ===== ANI #(a,b),i (ME1 absolute with immediate) =====
    case 0xE9: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME1(addr);
        writeME1(addr, alu_and(val, imm));
        return 19;
    }

    // ===== ORI #(a,b),i =====
    case 0xEB: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME1(addr);
        writeME1(addr, alu_ora(val, imm));
        return 19;
    }

    // ===== BII #(a,b),i =====
    case 0xED: {
        addr = fetch16();
        imm = fetch();
        setZFlag(readME1(addr) & imm);
        return 16;
    }

    // ===== ADI #(a,b),i =====
    case 0xEF: {
        addr = fetch16();
        imm = fetch();
        uint8_t val = readME1(addr);
        writeME1(addr, alu_add(val, imm, false));
        return 19;
    }

    default: return 5;  // Unhandled FD opcode
    }
}
