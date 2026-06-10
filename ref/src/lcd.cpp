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
#include "lh5801.h"
#include "memory.h"
#include <QPainter>
#include <QPaintEvent>

LcdWidget::LcdWidget(Memory *mem, QWidget *parent)
    : QWidget(parent), m_mem(mem), m_cpu(nullptr), m_scale(6),
      m_framebuffer(LCD_WIDTH, LCD_HEIGHT, QImage::Format_RGB32)
{
    // Classic green LCD colors
    m_bgColor = QColor(0xA0, 0xB8, 0x70);  // LCD background (greenish)
    m_fgColor = QColor(0x20, 0x30, 0x10);  // LCD pixel on (dark)

    m_framebuffer.fill(m_bgColor);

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
    if (!m_mem) return;

    // Build framebuffer from display buffer
    const uint8_t *buf = m_mem->displayBuffer();
    QRgb bgRgb = m_bgColor.rgb();
    QRgb fgRgb = m_fgColor.rgb();

    // Clear framebuffer
    m_framebuffer.fill(bgRgb);

    // Note: The LCD controller (SC882G chips) always renders the display buffer
    // regardless of the CPU's DISP flip-flop. The DISP_ff only controls whether
    // the CPU drives the display buffer, not whether the hardware shows it.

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
                    m_framebuffer.setPixel(colLeft, row, fgRgb);
                }
            }
        }

        // High nybble: right column, rows 0-3
        if (colRight < LCD_WIDTH) {
            for (int row = 0; row < 4; row++) {
                if (hi & (1 << row)) {
                    m_framebuffer.setPixel(colRight, row, fgRgb);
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
                    m_framebuffer.setPixel(colLeft, row + 4, fgRgb);
                }
            }
        }

        // High nybble: right column, rows 4-6
        if (colRight < LCD_WIDTH) {
            for (int row = 0; row < 3; row++) {
                if (hi & (1 << row)) {
                    m_framebuffer.setPixel(colRight, row + 4, fgRgb);
                }
            }
        }
    }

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

    // Draw scaled framebuffer onto the LCD panel area
    QRect lcdRect(pad, pad, lcdW, lcdH);

    // Scale the 156x7 framebuffer to the display size with no smoothing
    // This gives crisp pixel-perfect scaling
    QImage scaled = m_framebuffer.scaled(lcdW, lcdH, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    painter.drawImage(lcdRect, scaled);

    // Draw grid lines (subtle, between pixels) for a more realistic LCD look
    if (m_scale >= 4) {
        painter.setPen(QPen(QColor(0x90, 0xA8, 0x60, 80), 1));
        // Vertical lines
        for (int x = 0; x <= LCD_WIDTH; x++) {
            int px = pad + x * m_scale;
            painter.drawLine(px, pad, px, pad + lcdH);
        }
        // Horizontal lines
        for (int y = 0; y <= LCD_HEIGHT; y++) {
            int py = pad + y * m_scale;
            painter.drawLine(pad, py, pad + lcdW, py);
        }
    }
}
