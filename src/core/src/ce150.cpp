// ce150.cpp - CE-150 colour graphic printer emulation (see ce150.h)
#include "ce150.h"
#include <algorithm>
#include <cstring>

// Direction of a two-phase stepper move between two energised patterns:
// +1 if `to` is `from` rotated left within the nibble, -1 if rotated right.
static int phaseDirection(uint8_t from, uint8_t to) {
    if (from == 0 || to == 0 || from == to) return 0;
    uint8_t rotl = (uint8_t)(((from << 1) | (from >> 3)) & 0x0F);
    uint8_t rotr = (uint8_t)(((from >> 1) | (from << 3)) & 0x0F);
    if (to == rotl) return +1;
    if (to == rotr) return -1;
    return 0;
}

CE150::CE150()
    : m_x(120), m_y(0), m_drum(5), m_penDown(false),
      m_xPhase(0x03), m_yPhase(0x03), m_paperKey(false),
      m_top(0), m_rows(0), m_version(0)
{
    reset();
}

void CE150::reset() {
    m_U = m_L = m_F = m_OPC = m_G = m_MSK = m_IF = 0;
    m_DDA = m_DDB = m_OPA = m_OPB = 0;
}

uint8_t CE150::read(uint8_t reg) const {
    switch (reg & 0x0F) {
    case 0x05: return m_U;
    case 0x06: return m_L;
    case 0x07: return m_F;
    case 0x08: return m_OPC;
    case 0x09: return m_G;
    case 0x0A:
        // Low nibble: mask bits; bit 5 reflects the PB7 input level
        return (uint8_t)((m_MSK & 0x0F) | (m_paperKey ? 0x20 : 0x00));
    case 0x0B: return m_IF;
    case 0x0C: return m_DDA;
    case 0x0D: return m_DDB;
    case 0x0E:
        // PA inputs (PA5 manual print mode, PA0) read 0
        return (uint8_t)(m_OPA & m_DDA);
    case 0x0F: {
        uint8_t in = 0;
        if (m_drum == 0) in |= 0x04;   // colour detection switch closed
        // PB6 low battery: 0 = battery OK
        if (m_paperKey)  in |= 0x80;
        return (uint8_t)((m_OPB & m_DDB) | (in & ~m_DDB));
    }
    default: return 0x00;
    }
}

void CE150::write(uint8_t reg, uint8_t data) {
    switch (reg & 0x0F) {
    case 0x05: m_U = data; break;
    case 0x06: m_L = data; break;
    case 0x07: m_F = data; break;
    case 0x08: {
        m_OPC = data;
        uint8_t xp = data & 0x0F;
        uint8_t yp = (uint8_t)(data >> 4);
        if (xp) { stepX(-phaseDirection(m_xPhase, xp)); m_xPhase = xp; }
        if (yp) { stepY(phaseDirection(m_yPhase, yp)); m_yPhase = yp; }
        break;
    }
    case 0x09: m_G = data; break;
    case 0x0A: m_MSK = data; break;
    case 0x0B: m_IF = data; break;
    case 0x0C: m_DDA = data; break;
    case 0x0D: m_DDB = data; break;
    case 0x0E: m_OPA = data; break;
    case 0x0F:
        m_OPB = data;
        if (data & 0x01) m_penDown = false;       // pen up solenoid
        if (data & 0x02) {                        // pen down solenoid
            m_penDown = true;
            plot();
        }
        break;
    default: break;
    }
}

void CE150::stepX(int dir) {
    if (dir == 0) return;
    int nx = std::clamp(m_x + dir, 0, X_MAX);
    if (nx == m_x) return;                         // stalled at a stop
    // Driving into the left stop pushes the pen drum lever one detent
    if (nx == 0 && m_x > 0) m_drum = (m_drum + 1) % 12;
    m_x = nx;
    if (m_penDown) plot();
}

void CE150::stepY(int dir) {
    if (dir == 0) return;
    m_y += dir;
    if (m_penDown) plot();
}

int CE150::penRow() const {
    return m_y - m_top;
}

void CE150::plot() {
    int col = m_x - X_ORIGIN + PAPER_MARGIN;
    if (col < 0 || col >= PAPER_WIDTH) return;

    if (m_rows == 0) {
        m_top = m_y;
        m_rows = 1;
        m_paper.assign(PAPER_WIDTH, 0);
    } else if (m_y < m_top) {
        // Paper fed backwards past the first row: prepend blank rows
        int add = m_top - m_y;
        m_paper.insert(m_paper.begin(), (size_t)add * PAPER_WIDTH, 0);
        m_top = m_y;
        m_rows += add;
    } else if (m_y >= m_top + m_rows) {
        int add = m_y - (m_top + m_rows) + 1;
        m_paper.resize(m_paper.size() + (size_t)add * PAPER_WIDTH, 0);
        m_rows += add;
    }
    if (m_rows > PAPER_MAX_ROWS) {
        // Tear off the oldest paper
        int drop = m_rows - PAPER_MAX_ROWS;
        m_paper.erase(m_paper.begin(), m_paper.begin() + (size_t)drop * PAPER_WIDTH);
        m_top += drop;
        m_rows -= drop;
        if (m_y < m_top) return;
    }
    m_paper[(size_t)(m_y - m_top) * PAPER_WIDTH + col] = (uint8_t)(penColor() + 1);
    m_version++;
}

void CE150::copyPaper(uint8_t *dest) const {
    if (!m_paper.empty()) std::memcpy(dest, m_paper.data(), m_paper.size());
}

void CE150::clearPaper() {
    m_paper.clear();
    m_rows = 0;
    m_top = m_y;
    m_version++;
}
