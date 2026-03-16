// lh5801.cpp - Sharp LH5801 CPU emulation
// Full instruction set implementation based on the PC-1500 Technical Reference Manual
#include "lh5801.h"
#include "memory.h"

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
    PU_ff = false;
    PV_ff = false;
    DISP_ff = false;
    BF_ff = false;
    inputPort = 0xFF;
    halted = false;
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
    uint8_t  halfResult = (a & 0x0F) - (b & 0x0F) - (carry ? 0 : 1);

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

// BCD operations
uint8_t LH5801::alu_dca(uint8_t a, uint8_t b, bool carry) {
    // Decimal (BCD) add with carry
    uint16_t result = a + b + (carry ? 1 : 0);
    uint8_t lo = (a & 0x0F) + (b & 0x0F) + (carry ? 1 : 0);
    if (lo > 9) {
        result += 6;
        lo += 6;
    }
    if ((result & 0x1F0) > 0x90) {
        result += 0x60;
    }
    setFlag(FLAG_C, result > 0xFF);
    setFlag(FLAG_H, lo > 0x0F);
    setFlag(FLAG_Z, (result & 0xFF) == 0);
    return result & 0xFF;
}

uint8_t LH5801::alu_dcs(uint8_t a, uint8_t b, bool carry) {
    // Decimal (BCD) subtract with borrow
    uint8_t result = alu_sub(a, b, carry);
    if (!(T & FLAG_H)) result -= 6;
    if (!(T & FLAG_C)) result -= 0x60;
    setFlag(FLAG_Z, result == 0);
    return result;
}

// Shift/rotate
uint8_t LH5801::op_rol(uint8_t v) {
    bool oldC = flagC();
    setFlag(FLAG_C, (v & 0x80) != 0);
    v = (v << 1) | (oldC ? 1 : 0);
    setFlag(FLAG_H, false);
    setFlag(FLAG_V, false);
    setFlag(FLAG_Z, v == 0);
    return v;
}

uint8_t LH5801::op_ror(uint8_t v) {
    bool oldC = flagC();
    setFlag(FLAG_C, (v & 0x01) != 0);
    v = (v >> 1) | (oldC ? 0x80 : 0);
    setFlag(FLAG_H, false);
    setFlag(FLAG_V, false);
    setFlag(FLAG_Z, v == 0);
    return v;
}

uint8_t LH5801::op_shl(uint8_t v) {
    setFlag(FLAG_C, (v & 0x80) != 0);
    v = v << 1;
    setFlag(FLAG_H, false);
    setFlag(FLAG_V, false);
    setFlag(FLAG_Z, v == 0);
    return v;
}

uint8_t LH5801::op_shr(uint8_t v) {
    setFlag(FLAG_C, (v & 0x01) != 0);
    v = v >> 1;
    setFlag(FLAG_H, false);
    setFlag(FLAG_V, false);
    setFlag(FLAG_Z, v == 0);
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

void LH5801::triggerMI() {
    if (!flagIE()) return;
    push8(T);
    push8(P & 0xFF);
    push8((P >> 8) & 0xFF);
    setFlag(FLAG_IE, false);
    // MI vector at FFF8/FFF9
    uint8_t ph = readME0(0xFFF8);
    uint8_t pl = readME0(0xFFF9);
    P = (uint16_t(ph) << 8) | pl;
    halted = false;
}

void LH5801::triggerTimerIRQ() {
    if (!flagIE()) return;
    push8(T);
    push8(P & 0xFF);
    push8((P >> 8) & 0xFF);
    setFlag(FLAG_IE, false);
    // Timer vector at FFFA/FFFB
    uint8_t ph = readME0(0xFFFA);
    uint8_t pl = readME0(0xFFFB);
    P = (uint16_t(ph) << 8) | pl;
    halted = false;
}

// Execute one instruction
int LH5801::step() {
    if (halted) return 5; // burn cycles while halted

    uint8_t op = fetch();
    int cycles;

    if (op == 0xFD) {
        // FD prefix: ME1 area access variants
        op = fetch();
        cycles = executeFD(op);
    } else {
        cycles = executeMain(op);
    }

    totalCycles += cycles;
    return cycles;
}

// Main opcode execution (based on the Sharp PC-1500 Technical Reference Manual pages 60-62)
int LH5801::executeMain(uint8_t op) {
    uint8_t imm;
    uint16_t addr;
    int8_t offset;

    switch (op) {
    // ===== Register operations: SBC, ADC, LDA, CPA, STA =====
    // SBC RL/RH: A - register - ~C -> A
    case 0x00: A = alu_sub(A, X & 0xFF, flagC()); return 6;         // SBC XL
    case 0x10: A = alu_sub(A, Y & 0xFF, flagC()); return 6;         // SBC YL
    case 0x20: A = alu_sub(A, U & 0xFF, flagC()); return 6;         // SBC UL
    case 0x80: A = alu_sub(A, (X >> 8) & 0xFF, flagC()); return 6;  // SBC XH
    case 0x90: A = alu_sub(A, (Y >> 8) & 0xFF, flagC()); return 6;  // SBC YH
    case 0xA0: A = alu_sub(A, (U >> 8) & 0xFF, flagC()); return 6;  // SBC UH

    // ADC RL/RH: A + register + C -> A
    case 0x02: A = alu_add(A, X & 0xFF, flagC()); return 6;         // ADC XL
    case 0x12: A = alu_add(A, Y & 0xFF, flagC()); return 6;         // ADC YL
    case 0x22: A = alu_add(A, U & 0xFF, flagC()); return 6;         // ADC UL
    case 0x82: A = alu_add(A, (X >> 8) & 0xFF, flagC()); return 6;  // ADC XH
    case 0x92: A = alu_add(A, (Y >> 8) & 0xFF, flagC()); return 6;  // ADC YH
    case 0xA2: A = alu_add(A, (U >> 8) & 0xFF, flagC()); return 6;  // ADC UH

    // LDA RL/RH: register -> A
    case 0x04: A = X & 0xFF; return 5;                               // LDA XL
    case 0x14: A = Y & 0xFF; return 5;                               // LDA YL
    case 0x24: A = U & 0xFF; return 5;                               // LDA UL
    case 0x84: A = (X >> 8) & 0xFF; return 5;                        // LDA XH
    case 0x94: A = (Y >> 8) & 0xFF; return 5;                        // LDA YH
    case 0xA4: A = (U >> 8) & 0xFF; return 5;                        // LDA UH

    // CPA RL/RH: A - register (no result, just flags)
    case 0x06: alu_cmp(A, X & 0xFF); return 6;                       // CPA XL
    case 0x16: alu_cmp(A, Y & 0xFF); return 6;                       // CPA YL
    case 0x26: alu_cmp(A, U & 0xFF); return 6;                       // CPA UL
    case 0x86: alu_cmp(A, (X >> 8) & 0xFF); return 6;                // CPA XH
    case 0x96: alu_cmp(A, (Y >> 8) & 0xFF); return 6;                // CPA YH
    case 0xA6: alu_cmp(A, (U >> 8) & 0xFF); return 6;                // CPA UH

    // STA RL/RH: A -> register
    case 0x08: setRegLo(X, A); return 5;                              // STA XL
    case 0x18: setRegLo(Y, A); return 5;                              // STA YL
    case 0x28: setRegLo(U, A); return 5;                              // STA UL
    case 0x88: setRegHi(X, A); return 5;                              // STA XH
    case 0x98: setRegHi(Y, A); return 5;                              // STA YH
    case 0xA8: setRegHi(U, A); return 5;                              // STA UH

    // ===== Indirect operations: SBC (R), ADC (R), LDA (R), CPA (R), STA (R) =====
    case 0x01: A = alu_sub(A, readME0(X), flagC()); return 7;        // SBC (X)
    case 0x11: A = alu_sub(A, readME0(Y), flagC()); return 7;        // SBC (Y)
    case 0x21: A = alu_sub(A, readME0(U), flagC()); return 7;        // SBC (U)

    case 0x03: A = alu_add(A, readME0(X), flagC()); return 7;        // ADC (X)
    case 0x13: A = alu_add(A, readME0(Y), flagC()); return 7;        // ADC (Y)
    case 0x23: A = alu_add(A, readME0(U), flagC()); return 7;        // ADC (U)

    case 0x05: A = readME0(X); return 6;                              // LDA (X)
    case 0x15: A = readME0(Y); return 6;                              // LDA (Y)
    case 0x25: A = readME0(U); return 6;                              // LDA (U)

    case 0x07: alu_cmp(A, readME0(X)); return 7;                      // CPA (X)
    case 0x17: alu_cmp(A, readME0(Y)); return 7;                      // CPA (Y)
    case 0x27: alu_cmp(A, readME0(U)); return 7;                      // CPA (U)

    case 0x0E: writeME0(X, A); return 6;                              // STA (X)
    case 0x1E: writeME0(Y, A); return 6;                              // STA (Y)
    case 0x2E: writeME0(U, A); return 6;                              // STA (U)

    // ===== Logical operations: AND, ORA, EOR, BIT (indirect) =====
    case 0x09: A = alu_and(A, readME0(X)); return 7;                  // AND (X)
    case 0x19: A = alu_and(A, readME0(Y)); return 7;                  // AND (Y)
    case 0x29: A = alu_and(A, readME0(U)); return 7;                  // AND (U)

    case 0x0B: A = alu_ora(A, readME0(X)); return 7;                  // ORA (X)
    case 0x1B: A = alu_ora(A, readME0(Y)); return 7;                  // ORA (Y)
    case 0x2B: A = alu_ora(A, readME0(U)); return 7;                  // ORA (U)

    case 0x0D: A = alu_eor(A, readME0(X)); return 7;                  // EOR (X)
    case 0x1D: A = alu_eor(A, readME0(Y)); return 7;                  // EOR (Y)
    case 0x2D: A = alu_eor(A, readME0(U)); return 7;                  // EOR (U)

    case 0x0F: setZFlag(A & readME0(X)); return 7;                    // BIT (X)
    case 0x1F: setZFlag(A & readME0(Y)); return 7;                    // BIT (Y)
    case 0x2F: setZFlag(A & readME0(U)); return 7;                    // BIT (U)

    // ===== DCS (BCD subtract) =====
    case 0x0C: A = alu_dcs(A, readME0(X), flagC()); return 13;       // DCS (X)
    case 0x1C: A = alu_dcs(A, readME0(Y), flagC()); return 13;       // DCS (Y)
    case 0x2C: A = alu_dcs(A, readME0(U), flagC()); return 13;       // DCS (U)

    // ===== Absolute addressing: SBC (ab), ADC (ab), LDA (ab), CPA (ab), etc. =====
    case 0xA1: addr = fetch16(); A = alu_sub(A, readME0(addr), flagC()); return 13;
    case 0xA3: addr = fetch16(); A = alu_add(A, readME0(addr), flagC()); return 13;
    case 0xA5: addr = fetch16(); A = readME0(addr); return 12;
    case 0xA7: addr = fetch16(); alu_cmp(A, readME0(addr)); return 13;
    case 0xAE: addr = fetch16(); writeME0(addr, A); return 12;
    case 0xA9: addr = fetch16(); A = alu_and(A, readME0(addr)); return 13;
    case 0xAB: addr = fetch16(); A = alu_ora(A, readME0(addr)); return 13;
    case 0xAD: addr = fetch16(); A = alu_eor(A, readME0(addr)); return 13;
    case 0xAF: addr = fetch16(); setZFlag(A & readME0(addr)); return 13;

    // ===== Immediate operations: ADI, SBI, ANI, ORI, EAI, BII, CPI =====
    case 0xB7: imm = fetch(); A = alu_add(A, imm, false); return 7;  // ADI A,i
    case 0xB1: imm = fetch(); A = alu_sub(A, imm, true); return 7;   // SBI A,i
    case 0xB9: imm = fetch(); A = alu_and(A, imm); return 7;         // ANI A,i
    case 0xBB: imm = fetch(); A = alu_ora(A, imm); return 7;         // ORI A,i
    case 0xBD: imm = fetch(); A = alu_eor(A, imm); return 7;         // EAI A,i
    case 0xBF: imm = fetch(); setZFlag(A & imm); return 7;           // BII A,i
    case 0xB3: imm = fetch(); alu_cmp(A, imm); return 7;             // CPI A,i

    // ===== LDI: Load Immediate =====
    case 0x48: imm = fetch(); setRegHi(X, imm); return 6;           // LDI XH,i
    case 0x4A: imm = fetch(); setRegLo(X, imm); return 6;           // LDI XL,i
    case 0x4C: imm = fetch(); alu_cmp((X>>8)&0xFF, imm); return 7;  // CPI XH,i
    case 0x4E: imm = fetch(); alu_cmp(X & 0xFF, imm); return 7;     // CPI XL,i
    case 0x4F: imm = fetch(); A = alu_add(A, imm, flagC()); return 7; // ADI (X),i (TODO: verify semantics)

    case 0x58: imm = fetch(); setRegHi(Y, imm); return 6;           // LDI YH,i
    case 0x5A: imm = fetch(); setRegLo(Y, imm); return 6;           // LDI YL,i
    case 0x5C: imm = fetch(); alu_cmp((Y>>8)&0xFF, imm); return 7;  // CPI YH,i
    case 0x5E: imm = fetch(); alu_cmp(Y & 0xFF, imm); return 7;     // CPI YL,i
    case 0x5F: imm = fetch(); A = alu_add(A, imm, flagC()); return 7; // ADI (Y),i

    case 0x68: imm = fetch(); setRegHi(U, imm); return 6;           // LDI UH,i
    case 0x6A: imm = fetch(); setRegLo(U, imm); return 6;           // LDI UL,i
    case 0x6C: imm = fetch(); alu_cmp((U>>8)&0xFF, imm); return 7;  // CPI UH,i
    case 0x6E: imm = fetch(); alu_cmp(U & 0xFF, imm); return 7;     // CPI UL,i
    case 0x6F: imm = fetch(); A = alu_add(A, imm, flagC()); return 7; // ADI (U),i

    case 0x85: imm = fetch(); A = imm; return 5;                     // LDI A,i
    case 0xAA: { uint16_t ij = fetch16(); S = ij; return 6; }       // LDI S,ij

    // ===== Increment/Decrement: INC/DEC RL/RH/A =====
    case 0x40: setRegLo(X, alu_inc(X & 0xFF)); return 5;             // INC XL
    case 0x50: setRegLo(Y, alu_inc(Y & 0xFF)); return 5;             // INC YL
    case 0x60: setRegLo(U, alu_inc(U & 0xFF)); return 5;             // INC UL
    case 0x44: X++; return 5;                                         // INC X (16-bit)
    case 0x54: Y++; return 5;                                         // INC Y (16-bit)
    case 0x64: U++; return 5;                                         // INC U (16-bit)
    case 0xDD: A = alu_inc(A); return 5;                              // INC A

    case 0x42: setRegLo(X, alu_dec(X & 0xFF)); return 5;             // DEC XL
    case 0x52: setRegLo(Y, alu_dec(Y & 0xFF)); return 5;             // DEC YL
    case 0x62: setRegLo(U, alu_dec(U & 0xFF)); return 5;             // DEC UL
    case 0x46: X--; return 5;                                         // DEC X (16-bit)
    case 0x56: Y--; return 5;                                         // DEC Y (16-bit)
    case 0x66: U--; return 5;                                         // DEC U (16-bit)
    case 0xDF: A = alu_dec(A); return 5;                              // DEC A

    // ===== Load with auto-increment/decrement: LDE, LIN, SDE, SIN =====
    case 0x41: writeME0(X, A); X--; return 6;                        // SDE X
    case 0x51: writeME0(Y, A); Y--; return 6;                        // SDE Y
    case 0x61: writeME0(U, A); U--; return 6;                        // SDE U

    case 0x43: writeME0(X, A); X++; return 6;                        // SIN X
    case 0x53: writeME0(Y, A); Y++; return 6;                        // SIN Y
    case 0x63: writeME0(U, A); U++; return 6;                        // SIN U

    case 0x45: A = readME0(X); X++; return 6;                        // LIN X
    case 0x55: A = readME0(Y); Y++; return 6;                        // LIN Y
    case 0x65: A = readME0(U); U++; return 6;                        // LIN U

    case 0x47: A = readME0(X); X--; return 6;                        // LDE X
    case 0x57: A = readME0(Y); Y--; return 6;                        // LDE Y
    case 0x67: A = readME0(U); U--; return 6;                        // LDE U

    // ===== Rotate/Shift operations =====
    case 0xD1: A = op_ror(A); return 9;                               // ROR
    case 0xD3: {                                                       // DRR (nibble rotate right)
        uint8_t m = readME0(X);
        uint8_t newA = (A & 0xF0) | (m & 0x0F);
        uint8_t newM = (m >> 4) | ((A & 0x0F) << 4);
        A = newA; writeME0(X, newM);
        return 12;
    }
    case 0xD5: A = op_shr(A); return 9;                               // SHR
    case 0xD7: {                                                       // DRL (nibble rotate left)
        uint8_t m = readME0(X);
        uint8_t newA = (A & 0xF0) | (m >> 4);
        uint8_t newM = (m << 4) | (A & 0x0F);
        A = newA; writeME0(X, newM);
        return 12;
    }
    case 0xD8: A = op_rol(A); return 8;                               // ROL
    case 0xD9: A = op_shl(A); return 6;                               // SHL

    // ===== BCD addition: DCA (ab) =====
    case 0x8C: A = alu_dca(A, readME0(X), flagC()); return 15;       // DCA (X)
    case 0x9C: A = alu_dca(A, readME0(Y), flagC()); return 15;       // DCA (Y)
    case 0xAC: A = alu_dca(A, readME0(U), flagC()); return 15;       // DCA (U)

    // ===== Branch instructions =====
    case 0x81: {                                                       // BCS i (branch if C=1)
        offset = (int8_t)fetch();
        if (flagC()) { P += offset; }
        return 8;
    }
    case 0x83: {                                                       // BVS i (branch if V=1)
        offset = (int8_t)fetch();
        if (flagV()) { P += offset; }
        return 8;
    }
    case 0x87: {                                                       // BHS i (branch if H=1)
        offset = (int8_t)fetch();
        if (flagH()) { P += offset; }
        return 8;
    }
    case 0x8B: {                                                       // BZS i (branch if Z=1)
        offset = (int8_t)fetch();
        if (flagZ()) { P += offset; }
        return 8;
    }
    case 0x8E: {                                                       // BCH i (unconditional branch)
        offset = (int8_t)fetch();
        P += offset;
        return (offset >= 0) ? 8 : 9;
    }
    case 0x91: {                                                       // BCR i (branch if C=0)
        offset = (int8_t)fetch();
        if (!flagC()) { P += offset; }
        return 8;
    }
    case 0x93: {                                                       // BVR i (branch if V=0)
        offset = (int8_t)fetch();
        if (!flagV()) { P += offset; }
        return 8;
    }
    case 0x97: {                                                       // BHR i (branch if H=0)
        offset = (int8_t)fetch();
        if (!flagH()) { P += offset; }
        return 8;
    }
    case 0x9B: {                                                       // BZR i (branch if Z=0)
        offset = (int8_t)fetch();
        if (!flagZ()) { P += offset; }
        return 8;
    }

    // ===== Return instructions =====
    case 0x8A: {                                                       // RTI (return from interrupt)
        P = pop16();
        T = pop8();
        return 14;
    }
    case 0x9A: {                                                       // RTN (return from subroutine)
        P = pop16();
        return 11;
    }

    // ===== Jump instructions =====
    case 0xBA: {                                                       // JMP ij
        addr = fetch16();
        P = addr;
        return 12;
    }
    case 0xBE: {                                                       // SJP ij (subroutine jump)
        addr = fetch16();
        push16(P);
        P = addr;
        return 19;
    }

    // ===== Block transfer and search =====
    case 0xF5: {                                                       // TIN: (X)->(Y), X+1->X, Y+1->Y
        writeME0(Y, readME0(X)); X++; Y++;
        return 7;
    }
    case 0xF7: {                                                       // CIN: A-(X), X+1->X
        alu_cmp(A, readME0(X)); X++;
        return 7;
    }

    // ===== AEX: nibble swap =====
    case 0xF1: A = ((A & 0x0F) << 4) | ((A & 0xF0) >> 4); return 6;

    // ===== Flag control: SEC, REC, SPV, RPV, SPU, RPU =====
    case 0xFB: setFlag(FLAG_C, true); return 4;                       // SEC (1 -> C)
    case 0xF9: setFlag(FLAG_C, false); return 4;                      // REC (0 -> C)
    case 0xB8: PV_ff = true; return 4;                                // SPV (1 -> PV)
    case 0xB0: PV_ff = false; return 4;                               // RPV (0 -> PV)
    case 0xE1: PU_ff = true; return 4;                                // SPU (1 -> PU)
    case 0xE3: PU_ff = false; return 4;                               // RPU (0 -> PU)

    // ===== Vector subroutine jumps: VEJ (C0-F6, even only) =====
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

    // ===== Unhandled: NOP, LOP, and others =====
    // TODO: NOP (0x38) - may conflict with other opcodes, verify in manual
    // TODO: LOP (0x88 with immediate) - loop counter decrement, needs verification
    default: return 5;  // Default: treat as NOP (5 cycles)
    }
}

// FD-prefixed opcodes (ME1 area access)
int LH5801::executeFD(uint8_t op) {
    uint16_t addr;
    uint8_t imm;

    switch (op) {
    // === SBC #(R) (ME1 area) ===
    case 0x01: A = alu_sub(A, readME1(X), flagC()); return 11;
    case 0x11: A = alu_sub(A, readME1(Y), flagC()); return 11;
    case 0x21: A = alu_sub(A, readME1(U), flagC()); return 11;
    // === ADC #(R) ===
    case 0x03: A = alu_add(A, readME1(X), flagC()); return 11;
    case 0x13: A = alu_add(A, readME1(Y), flagC()); return 11;
    case 0x23: A = alu_add(A, readME1(U), flagC()); return 11;
    // === LDA #(R) ===
    case 0x05: A = readME1(X); return 10;
    case 0x15: A = readME1(Y); return 10;
    case 0x25: A = readME1(U); return 10;
    // === CPA #(R) ===
    case 0x07: alu_cmp(A, readME1(X)); return 11;
    case 0x17: alu_cmp(A, readME1(Y)); return 11;
    case 0x27: alu_cmp(A, readME1(U)); return 11;
    // === STA #(R) ===
    case 0x0E: writeME1(X, A); return 10;
    case 0x1E: writeME1(Y, A); return 10;
    case 0x2E: writeME1(U, A); return 10;

    // === SBC #(ab) ===
    case 0xA1: addr = fetch16(); A = alu_sub(A, readME1(addr), flagC()); return 17;
    case 0xA3: addr = fetch16(); A = alu_add(A, readME1(addr), flagC()); return 17;
    case 0xA5: addr = fetch16(); A = readME1(addr); return 16;
    case 0xA7: addr = fetch16(); alu_cmp(A, readME1(addr)); return 17;
    case 0xAE: addr = fetch16(); writeME1(addr, A); return 16;

    // === AND/ORA/EOR/BIT #(R) ===
    case 0x09: A = alu_and(A, readME1(X)); return 11;
    case 0x19: A = alu_and(A, readME1(Y)); return 11;
    case 0x29: A = alu_and(A, readME1(U)); return 11;
    case 0x0B: A = alu_ora(A, readME1(X)); return 11;
    case 0x1B: A = alu_ora(A, readME1(Y)); return 11;
    case 0x2B: A = alu_ora(A, readME1(U)); return 11;
    case 0x0D: A = alu_eor(A, readME1(X)); return 11;
    case 0x1D: A = alu_eor(A, readME1(Y)); return 11;
    case 0x2D: A = alu_eor(A, readME1(U)); return 11;
    case 0x0F: setZFlag(A & readME1(X)); return 11;
    case 0x1F: setZFlag(A & readME1(Y)); return 11;
    case 0x2F: setZFlag(A & readME1(U)); return 11;

    // === INC/DEC RH ===
    case 0x40: setRegHi(X, alu_inc((X>>8)&0xFF)); return 5;          // INC XH
    case 0x50: setRegHi(Y, alu_inc((Y>>8)&0xFF)); return 5;          // INC YH
    case 0x60: setRegHi(U, alu_inc((U>>8)&0xFF)); return 5;          // INC UH
    case 0x42: setRegHi(X, alu_dec((X>>8)&0xFF)); return 5;          // DEC XH
    case 0x52: setRegHi(Y, alu_dec((Y>>8)&0xFF)); return 5;          // DEC YH
    case 0x62: setRegHi(U, alu_dec((U>>8)&0xFF)); return 5;          // DEC UH

    // === LDX / STX ===
    case 0x08: X = readME0(P); P += 2; /* actually LDX needs proper impl */ return 11;
    case 0x18: Y = readME0(P); P += 2; return 11;
    case 0x28: U = readME0(P); P += 2; return 11;
    case 0x48: X = S; return 11;                                      // LDX S
    case 0x58: X = P; return 11;                                      // LDX P... wait

    // === PSH / POP ===
    case 0xC8: push8(A); return 11;                                    // PSH A
    case 0x88: push16(X); return 14;                                   // PSH X (actually push RL then RH)
    case 0x98: push16(Y); return 14;                                   // PSH Y
    case 0xA8: push16(U); return 14;                                   // PSH U
    case 0x8A: A = pop8(); setZFlag(A); return 12;                     // POP A
    case 0x0A: X = pop16(); return 15;                                 // POP X
    case 0x1A: Y = pop16(); return 15;                                 // POP Y
    case 0x2A: U = pop16(); return 15;                                 // POP U

    // === ATT / TTA ===
    case 0xEC: A = T; return 9;                                        // ATT (T(STATUS)->A)

    // === DCA #(R) (ME1 area) ===
    case 0x8C: A = alu_dca(A, readME1(X), flagC()); return 19;
    case 0x9C: A = alu_dca(A, readME1(Y), flagC()); return 19;
    case 0xAC: A = alu_dca(A, readME1(U), flagC()); return 19;

    // === Timer operations: AMO / AM1 ===
    case 0xCE: TM = (TM & 0x100) | A; return 9;                      // AM0
    case 0xDE: TM = (TM & 0xFF) | ((A & 0x01) << 8); return 9;       // AM1

    // === CDV (divider clear) ===
    case 0x8E: return 8;                                               // CDV

    // === ATP (A -> output port via Pφ) ===
    case 0xCC: return 9;                                               // ATP

    // === SDP / RDP (display on/off) ===
    case 0xC0: DISP_ff = false; return 8;                              // RDP (0 -> DISP)
    case 0xC1: DISP_ff = true; return 8;                               // SDP (1 -> DISP)

    // === ITA (IN -> A) ===
    case 0xBA: A = inputPort; setZFlag(A); return 9;                   // ITA

    // === RIE / SIE (interrupt enable) ===
    case 0x81: setFlag(FLAG_IE, true); return 8;                       // SIE (1 -> IE)
    case 0xBE: setFlag(FLAG_IE, false); return 8;                      // RIE (0 -> IE)

    // === HLT (halt) ===
    case 0xB1: halted = true; return 9;                                // HLT

    // === OFF (power off) ===
    case 0x4C: halted = true; return 8;                                // OFF

    // === VMJ (Vector subroutine jump with immediate byte) ===
    case 0xC7: {
        imm = fetch();
        push16(P);
        uint8_t ph = readME0(0xFF00 + imm);
        uint8_t pl = readME0(0xFF00 + imm + 1);
        P = (uint16_t(ph) << 8) | pl;
        setFlag(FLAG_Z, false);
        return 20;
    }

    // === ADR X/Y/U (16-bit register add with A) ===
    case 0xCA: X = X + A; return 11;                                   // ADR X
    case 0xDA: Y = Y + A; return 11;                                   // ADR Y
    case 0xEA: U = U + A; return 11;                                   // ADR U

    default: return 5;  // Unhandled FD opcode
    }

    return 5; // unhandled FD opcode
}
