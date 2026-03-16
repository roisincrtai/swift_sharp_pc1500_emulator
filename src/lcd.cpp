// lcd.cpp - PC-1500 LCD display widget
// Renders the 156x7 dot matrix LCD from the display buffer in memory
//
// The PC-1500 uses four SC882G 4-bit display driver chips:
//   Chip 1 (7600H low nybble):  left 78 columns, top 4 rows
//   Chip 3 (7600H high nybble): right 78 columns, top 4 rows
//   Chip 2 (7700H low nybble):  left 78 columns, bottom 3 rows
//   Chip 4 (7700H high nybble): right 78 columns, bottom 3 rows
//
// Display buffer layout (from Technical Reference Manual, page 98):
//   7600-764D (78 bytes): Top 4 dot rows
//     Low nybble (D0-D3) -> columns 0-77 (left half), 4 bits = rows 0-3
//     High nybble (D4-D7) -> columns 78-155 (right half), 4 bits = rows 0-3
//   7700-774D (78 bytes): Bottom 3 dot rows
//     Low nybble (D0-D2) -> columns 0-77, 3 bits = rows 4-6 (D3 unused)
//     High nybble (D4-D6) -> columns 78-155, 3 bits = rows 4-6 (D7 unused)
//   764E-764F: Indicator symbols (DEF, RUN, PRO, SHIFT, etc.)
//
// The display is 156 columns x 7 rows.

#include "lcd.h"
#include "memory.h"
#include <QPainter>
#include <QPaintEvent>

LcdWidget::LcdWidget(Memory *mem, QWidget *parent)
    : QWidget(parent), m_mem(mem), m_scale(6)
{
    // Classic green LCD colors
    m_bgColor = QColor(0xA0, 0xB8, 0x70);  // LCD background (greenish)
    m_fgColor = QColor(0x20, 0x30, 0x10);  // LCD pixel on (dark)

    setMinimumSize(minimumSizeHint());
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize LcdWidget::sizeHint() const {
    // Add padding around the LCD for the bezel
    int pad = m_scale * 3;
    return QSize(LCD_WIDTH * m_scale + pad * 2,
                 LCD_HEIGHT * m_scale + pad * 2);
}

QSize LcdWidget::minimumSizeHint() const {
    int pad = m_scale * 3;
    return QSize(LCD_WIDTH * m_scale + pad * 2,
                 LCD_HEIGHT * m_scale + pad * 2);
}

void LcdWidget::refresh() {
    update();  // Triggers paintEvent
}

void LcdWidget::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    int pad = m_scale * 3;
    int lcdW = LCD_WIDTH * m_scale;
    int lcdH = LCD_HEIGHT * m_scale;

    // Draw LCD bezel / background (dark grey frame)
    painter.fillRect(rect(), QColor(0x50, 0x50, 0x50));

    // Draw LCD panel background (green)
    QRect lcdRect(pad, pad, lcdW, lcdH);
    painter.fillRect(lcdRect, m_bgColor);

    if (!m_mem) return;

    const uint8_t *buf = m_mem->displayBuffer();

    // === Top 4 rows: from display buffer offsets 0x00-0x4D (7600-764D) ===
    for (int offset = 0; offset < 0x4E; offset++) {
        uint8_t byteVal = buf[offset];
        uint8_t lo = byteVal & 0x0F;        // Low nybble -> left half column
        uint8_t hi = (byteVal >> 4) & 0x0F; // High nybble -> right half column

        int colLeft  = offset;       // Columns 0-77
        int colRight = 78 + offset;  // Columns 78-155

        // Low nybble: left column, rows 0-3
        if (colLeft < LCD_WIDTH) {
            for (int row = 0; row < 4; row++) {
                if (lo & (1 << row)) {
                    painter.fillRect(
                        pad + colLeft * m_scale, pad + row * m_scale,
                        m_scale - 1, m_scale - 1,
                        m_fgColor);
                }
            }
        }

        // High nybble: right column, rows 0-3
        if (colRight < LCD_WIDTH) {
            for (int row = 0; row < 4; row++) {
                if (hi & (1 << row)) {
                    painter.fillRect(
                        pad + colRight * m_scale, pad + row * m_scale,
                        m_scale - 1, m_scale - 1,
                        m_fgColor);
                }
            }
        }
    }

    // === Bottom 3 rows: from display buffer offsets 0x100-0x14D (7700-774D) ===
    for (int offset = 0; offset < 0x4E; offset++) {
        uint8_t byteVal = buf[0x100 + offset];
        uint8_t lo = byteVal & 0x0F;
        uint8_t hi = (byteVal >> 4) & 0x0F;

        int colLeft  = offset;
        int colRight = 78 + offset;

        // Low nybble: left column, rows 4-6
        if (colLeft < LCD_WIDTH) {
            for (int row = 0; row < 3; row++) {
                if (lo & (1 << row)) {
                    painter.fillRect(
                        pad + colLeft * m_scale, pad + (row + 4) * m_scale,
                        m_scale - 1, m_scale - 1,
                        m_fgColor);
                }
            }
        }

        // High nybble: right column, rows 4-6
        if (colRight < LCD_WIDTH) {
            for (int row = 0; row < 3; row++) {
                if (hi & (1 << row)) {
                    painter.fillRect(
                        pad + colRight * m_scale, pad + (row + 4) * m_scale,
                        m_scale - 1, m_scale - 1,
                        m_fgColor);
                }
            }
        }
    }
}
