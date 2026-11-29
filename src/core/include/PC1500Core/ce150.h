// ce150.h - CE-150 colour graphic printer / cassette interface
//
// The CE-150 has its own LH5810 I/O controller on ME1 B000-B00F and an
// 8 KB ROM at A000-BFFF (extra BASIC commands and the plotter driver).
// Port wiring (TRM 4-3-4, "CE-150 I/O PC"):
//   PC0-PC3  X (pen carriage) stepper phases
//   PC4-PC7  Y (paper) stepper phases
//   PB0      pen up (lift) solenoid        PB1  pen down solenoid
//   PB2      colour detection switch (in)  PB6  low battery (in, 0 = OK)
//   PB7      paper feed key (in)           PA1-PA4 cassette remote
//
// Mechanics as driven by the ROM:
//   - Both steppers use two-phase full steps 3->6->C->9. X: rotating the
//     phase pattern left moves the carriage left. Y: rotating left feeds
//     the paper (the pen moves down the page).
//   - The carriage has a mechanical stop at the left end. Each time it is
//     driven into the stop, the pen drum advances one detent; there are 12
//     detents per revolution, 3 per pen. The colour detection switch is
//     closed only at detent 0 (pen 0, black). The ROM finds it at power-on
//     and changes pen with three pushes.
//   - The ROM's print origin is 45 steps right of the stop.
// Paper is retained as both raster marks for preview and pen strokes for
// vector export. Raster colours 1-4 are black, blue, green and red.
#ifndef CE150_H
#define CE150_H

#include <cstdint>
#include <vector>

struct PlotterSegment {
    int x0, y0, x1, y1;
    int color;
};

class CE150 {
public:
    // Paper raster geometry: columns cover carriage positions
    // X_ORIGIN - PAPER_MARGIN ... X_ORIGIN - PAPER_MARGIN + PAPER_WIDTH - 1
    static constexpr int X_ORIGIN     = 45;    // steps from the left stop
    static constexpr int X_MAX        = 300;   // right mechanical limit
    static constexpr int PAPER_MARGIN = 8;
    static constexpr int PAPER_WIDTH  = 240;
    static constexpr int PAPER_MAX_ROWS = 32768;

    CE150();
    void setPlotterEnabled(bool enabled);
    bool cassetteInputOpen() const { return !(m_DDA & 1); }

    // Power-on: clears the LH5810 registers. The carriage, pen drum and
    // paper are mechanical state and are kept.
    void reset();

    // LH5810 register access, reg = address & 0x0F
    uint8_t read(uint8_t reg) const;
    void    write(uint8_t reg, uint8_t data);

    // Paper feed key (PB7). The rising edge sets IF bit 1; with MSK bit 1
    // set this asserts INT, which is wired to the PC-1500's IRQ input.
    void setPaperFeedKey(bool pressed) {
        if (pressed && !m_paperKey) m_IF |= 0x02;
        m_paperKey = pressed;
    }
    bool interruptRequest() const { return (m_IF & m_MSK & 0x03) != 0; }

    // Pen coordinates in motor steps, with X relative to the print origin.
    int penX() const { return m_x - X_ORIGIN; }
    int penY() const { return m_y; }
    int penColor() const { return m_drum / 3; }

    // Paper output
    int  paperWidth() const  { return PAPER_WIDTH; }
    int  paperHeight() const { return m_rows; }
    int  paperTop() const { return m_top; }
    void copyPaper(uint8_t *dest) const;      // paperWidth() * paperHeight()
    int  segmentCount() const { return static_cast<int>(m_segments.size()); }
    void copySegments(PlotterSegment *dest) const;
    int  penRow() const;                      // paper row under the pen
    uint32_t paperVersion() const { return m_version; }
    void clearPaper();

private:
    bool m_plotterEnabled = true;
    void stepX(int dir);
    void stepY(int dir);
    void plot();
    void recordMark(int x, int y);
    void trimSegments();

    // LH5810 registers
    uint8_t m_U, m_L, m_F, m_OPC, m_G, m_MSK, m_IF, m_DDA, m_DDB, m_OPA, m_OPB;

    // Mechanics
    int     m_x;          // carriage position, 0 = left stop
    int     m_y;          // paper position (steps fed)
    int     m_drum;       // pen drum detent 0-11
    bool    m_penDown;
    uint8_t m_xPhase;     // last energised phase pattern (nibble)
    uint8_t m_yPhase;
    bool    m_paperKey;

    // Paper raster: row r holds paper position m_top + r
    std::vector<uint8_t> m_paper;
    // Stroke coordinates use raster columns and unshifted paper positions.
    std::vector<PlotterSegment> m_segments;
    bool m_extendStroke = false;
    int      m_top;
    int      m_rows;
    uint32_t m_version;
};

#endif // CE150_H
