// lcd.cpp - PC-1500 LCD display widget
// Renders the 156x7 dot matrix LCD from the display buffer in memory
//
// The PC-1500 uses four SC882G 4-bit display driver chips:
//   Chips 1,3 -> memory 7600H-76FFH (left half)
//   Chips 2,4 -> memory 7700H-77FFH (right half)
//
// Each byte in the display buffer represents a column of pixels:
//   Lower nybble (D0-D3) goes to chips 1 or 2 (rows 0-3)
//   Upper nybble (D4-D7) goes to chips 3 or 4 (rows 4-6, with bit 7 unused)
//
// The display is arranged as 156 columns x 7 rows.

#include "lcd.h"
#include "memory.h"
#include <QPainter>
#include <QPaintEvent>

LcdWidget::LcdWidget(Memory *mem, QWidget *parent)
    : QWidget(parent), m_mem(mem), m_scale(4)
{
    // Classic green LCD colors
    m_bgColor = QColor(0xA0, 0xB8, 0x70);  // LCD background (greenish)
    m_fgColor = QColor(0x20, 0x30, 0x10);  // LCD pixel on (dark)

    setMinimumSize(minimumSizeHint());
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize LcdWidget::sizeHint() const {
    // Add some padding around the LCD
    int pad = m_scale * 4;
    return QSize(LCD_WIDTH * m_scale + pad * 2,
                 LCD_HEIGHT * m_scale + pad * 2);
}

QSize LcdWidget::minimumSizeHint() const {
    return QSize(LCD_WIDTH * m_scale, LCD_HEIGHT * m_scale);
}

void LcdWidget::refresh() {
    update();  // Triggers paintEvent
}

void LcdWidget::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    int pad = m_scale * 4;
    int lcdW = LCD_WIDTH * m_scale;
    int lcdH = LCD_HEIGHT * m_scale;

    // Draw LCD bezel / background
    painter.fillRect(rect(), QColor(0x50, 0x50, 0x50));

    // Draw LCD panel background
    QRect lcdRect(pad, pad, lcdW, lcdH);
    painter.fillRect(lcdRect, m_bgColor);

    if (!m_mem) return;

    const uint8_t *buf = m_mem->displayBuffer();

    // Render pixels from display buffer
    // The display buffer maps columns of the LCD:
    //   7600-76FF: columns 0-155 (lower 4 bits = rows 0-3 via chip 1,3)
    //   7700-77FF: columns 0-155 (lower 4 bits = rows 4-6 via chip 2,4)
    //
    // Layout from the memory map (page 96):
    //   7600+col: lower nybble = rows 0-3 for chips 1,3
    //   7700+col: lower nybble continuation
    //
    // Simplified model for initial rendering:
    // Each column c (0-155): rows 0-6 are packed into two bytes
    //   Byte at 7600+c: bits 0-3 = rows 0-3
    //   Byte at 7700+c: bits 0-2 = rows 4-6

    for (int col = 0; col < LCD_WIDTH && col < 0x100; col++) {
        uint8_t byte1 = buf[col];          // 7600+col (chips 1,3)
        uint8_t byte2 = buf[0x100 + col];  // 7700+col (chips 2,4)

        for (int row = 0; row < 4; row++) {
            if (byte1 & (1 << row)) {
                painter.fillRect(
                    pad + col * m_scale, pad + row * m_scale,
                    m_scale - 1, m_scale - 1,
                    m_fgColor);
            }
        }
        for (int row = 0; row < 3; row++) {
            if (byte2 & (1 << row)) {
                painter.fillRect(
                    pad + col * m_scale, pad + (row + 4) * m_scale,
                    m_scale - 1, m_scale - 1,
                    m_fgColor);
            }
        }
    }
}
