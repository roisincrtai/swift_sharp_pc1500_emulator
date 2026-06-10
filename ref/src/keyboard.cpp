// keyboard.cpp - PC-1500 keyboard widget
// Renders a clickable keyboard and maps host keys to the PC-1500 key matrix
//
// Key matrix from section 4-4 of the technical reference:
// PA0-PA7 are column strobes, IN0-IN7 are row inputs
// The key code chart maps each key to (high nybble=col, low nybble=row)

#include "keyboard.h"
#include "ioport.h"
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFont>

// Key definitions: label, column (PA), row (IN)
// Based on the key code chart from the manual (page 109)
struct KeyDef {
    const char *label;
    int col;    // PA (0-5)
    int row;    // IN (0-7)
    int x, y;   // Grid position for layout
    int w, h;   // Grid size (1=normal)
};

// Simplified PC-1500 keyboard layout (6 columns x ~16 rows)
// From the key code chart: High nybble = column (0-5), Low nybble = row (0-F)
static const KeyDef keyDefs[] = {
    // Top row: function keys and special
    {"OFF",  0x0F, 0,  0, 0, 1, 1},
    {"MODE", 0x0F, 1,  1, 0, 1, 1},
    {"/",    0x0E, 2,  2, 0, 1, 1},
    {"-",    0x0D, 3,  3, 0, 1, 1},
    {"=",    0x0D, 4,  4, 0, 1, 1},
    {"+",    0x0C, 5,  5, 0, 1, 1},
    {"*",    0x0A, 6,  6, 0, 1, 1},
    {"DEF",  0x0B, 7,  7, 0, 1, 1},

    // Row 2: arrows and recall
    {"<",    0x08, 0,  0, 1, 1, 1},
    {"^",    0x09, 1,  1, 1, 1, 1},
    {"v",    0x0B, 2,  2, 1, 1, 1},
    {">",    0x0C, 3,  3, 1, 1, 1},
    {"RCL",  0x09, 4,  4, 1, 1, 1},
    {"CL",   0x08, 5,  5, 1, 1, 1},
    {"ENTER",0x00, 6,  6, 1, 2, 1},

    // Row 3: numbers top row
    {"7",    0x06, 0,  0, 2, 1, 1},
    {"8",    0x06, 1,  1, 2, 1, 1},
    {"9",    0x06, 2,  2, 2, 1, 1},
    {"(",    0x06, 3,  3, 2, 1, 1},
    {")",    0x06, 4,  4, 2, 1, 1},
    {"F1",   0x01, 5,  5, 2, 1, 1},
    {"F2",   0x02, 6,  6, 2, 1, 1},
    {"F3",   0x03, 7,  7, 2, 1, 1},

    // Row 4: numbers middle row
    {"4",    0x04, 0,  0, 3, 1, 1},
    {"5",    0x04, 1,  1, 3, 1, 1},
    {"6",    0x04, 2,  2, 3, 1, 1},
    {"D",    0x04, 3,  3, 3, 1, 1},
    {"E",    0x04, 4,  4, 3, 1, 1},
    {"F",    0x04, 5,  5, 3, 1, 1},
    {"F4",   0x04, 6,  6, 3, 1, 1},
    {"F5",   0x05, 7,  7, 3, 1, 1},

    // Row 5: numbers bottom row
    {"1",    0x02, 0,  0, 4, 1, 1},
    {"2",    0x02, 1,  1, 4, 1, 1},
    {"3",    0x02, 2,  2, 4, 1, 1},
    {"A",    0x02, 3,  3, 4, 1, 1},
    {"B",    0x02, 4,  4, 4, 1, 1},
    {"C",    0x02, 5,  5, 4, 1, 1},
    {"F6",   0x06, 6,  6, 4, 1, 1},

    // Row 6: 0, period, SPC
    {"0",    0x00, 0,  0, 5, 1, 1},
    {".",    0x00, 1,  1, 5, 1, 1},
    {"SPC",  0x00, 2,  2, 5, 2, 1},

    // Row 7-8: QWERTY layout
    {"Q",    0x05, 0,  0, 6, 1, 1},
    {"W",    0x05, 1,  1, 6, 1, 1},
    {"E",    0x05, 2,  2, 6, 1, 1},
    {"R",    0x05, 3,  3, 6, 1, 1},
    {"T",    0x05, 4,  4, 6, 1, 1},
    {"Y",    0x05, 5,  5, 6, 1, 1},
    {"U",    0x05, 6,  6, 6, 1, 1},
    {"I",    0x05, 7,  7, 6, 1, 1},

    {"O",    0x03, 0,  0, 7, 1, 1},
    {"P",    0x03, 1,  1, 7, 1, 1},
    {"A",    0x03, 2,  2, 7, 1, 1},
    {"S",    0x03, 3,  3, 7, 1, 1},
    {"D",    0x03, 4,  4, 7, 1, 1},
    {"F",    0x03, 5,  5, 7, 1, 1},
    {"G",    0x03, 6,  6, 7, 1, 1},
    {"H",    0x03, 7,  7, 7, 1, 1},

    {"I",    0x01, 0,  0, 8, 1, 1},
    {"J",    0x01, 1,  1, 8, 1, 1},
    {"K",    0x01, 2,  2, 8, 1, 1},
    {"L",    0x01, 3,  3, 8, 1, 1},
    {"M",    0x01, 4,  4, 8, 1, 1},
    {"N",    0x01, 5,  5, 8, 1, 1},
    {"Z",    0x01, 6,  6, 8, 1, 1},
    {"X",    0x01, 7,  7, 8, 1, 1},

    // Modifier keys
    {"SHIFT",0x01, 0,  0, 9, 2, 1},
    {"SML",  0x02, 1,  2, 9, 1, 1},
};

static const int NUM_KEYS = sizeof(keyDefs) / sizeof(keyDefs[0]);

KeyboardWidget::KeyboardWidget(IOPort *ioPort, QWidget *parent)
    : QWidget(parent), m_ioPort(ioPort)
{
    setFocusPolicy(Qt::StrongFocus);
    setupLayout();
}

void KeyboardWidget::setupLayout() {
    m_buttons.clear();

    const int cellW = 50;
    const int cellH = 35;
    const int margin = 5;

    for (int i = 0; i < NUM_KEYS; i++) {
        const KeyDef &kd = keyDefs[i];
        ButtonRect br;
        br.rect = QRect(
            margin + kd.x * cellW,
            margin + kd.y * cellH,
            kd.w * cellW - 4,
            kd.h * cellH - 4
        );
        br.key.col = kd.col;
        br.key.row = kd.row;
        br.key.label = QString(kd.label);
        br.pressed = false;
        m_buttons.append(br);
    }
}

QSize KeyboardWidget::sizeHint() const {
    return QSize(420, 370);
}

QSize KeyboardWidget::minimumSizeHint() const {
    return QSize(400, 350);
}

void KeyboardWidget::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Background
    painter.fillRect(rect(), QColor(0x30, 0x30, 0x35));

    QFont font("Monospace", 9);
    font.setBold(true);
    painter.setFont(font);

    for (const auto &btn : m_buttons) {
        QColor bg = btn.pressed ? QColor(0x80, 0x80, 0x90) : QColor(0x50, 0x50, 0x58);
        QColor fg = Qt::white;
        QColor border = btn.pressed ? QColor(0x60, 0x60, 0x70) : QColor(0x70, 0x70, 0x78);

        painter.setPen(border);
        painter.setBrush(bg);
        painter.drawRoundedRect(btn.rect, 4, 4);

        painter.setPen(fg);
        painter.drawText(btn.rect, Qt::AlignCenter, btn.key.label);
    }
}

int KeyboardWidget::hitTest(const QPoint &pos) const {
    for (int i = 0; i < m_buttons.size(); i++) {
        if (m_buttons[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

void KeyboardWidget::mousePressEvent(QMouseEvent *event) {
    int idx = hitTest(event->pos());
    if (idx >= 0) {
        m_buttons[idx].pressed = true;
        m_ioPort->setKeyState(m_buttons[idx].key.col, m_buttons[idx].key.row, true);
        update();
    }
}

void KeyboardWidget::mouseReleaseEvent(QMouseEvent *event) {
    Q_UNUSED(event);
    for (auto &btn : m_buttons) {
        if (btn.pressed) {
            btn.pressed = false;
            m_ioPort->setKeyState(btn.key.col, btn.key.row, false);
        }
    }
    update();
}

void KeyboardWidget::keyPressEvent(QKeyEvent *event) {
    mapHostKey(event->key(), true);
}

void KeyboardWidget::keyReleaseEvent(QKeyEvent *event) {
    mapHostKey(event->key(), false);
}

void KeyboardWidget::mapHostKey(int qtKey, bool pressed) {
    // Map common PC keyboard keys to PC-1500 keys
    int col = -1, row = -1;

    switch (qtKey) {
    // Alphabet keys -> map to QWERTY positions
    case Qt::Key_Q: col = 5; row = 0; break;
    case Qt::Key_W: col = 5; row = 1; break;
    case Qt::Key_E: col = 5; row = 2; break;
    case Qt::Key_R: col = 5; row = 3; break;
    case Qt::Key_T: col = 5; row = 4; break;
    case Qt::Key_Y: col = 5; row = 5; break;
    case Qt::Key_U: col = 5; row = 6; break;
    case Qt::Key_I: col = 5; row = 7; break;
    case Qt::Key_O: col = 3; row = 0; break;
    case Qt::Key_P: col = 3; row = 1; break;
    case Qt::Key_A: col = 3; row = 2; break;
    case Qt::Key_S: col = 3; row = 3; break;
    case Qt::Key_D: col = 3; row = 4; break;
    case Qt::Key_F: col = 3; row = 5; break;
    case Qt::Key_G: col = 3; row = 6; break;
    case Qt::Key_H: col = 3; row = 7; break;
    case Qt::Key_J: col = 1; row = 1; break;
    case Qt::Key_K: col = 1; row = 2; break;
    case Qt::Key_L: col = 1; row = 3; break;
    case Qt::Key_M: col = 1; row = 4; break;
    case Qt::Key_N: col = 1; row = 5; break;
    case Qt::Key_Z: col = 1; row = 6; break;
    case Qt::Key_X: col = 1; row = 7; break;

    // Number keys
    case Qt::Key_0: col = 0; row = 0; break;
    case Qt::Key_1: col = 2; row = 0; break;
    case Qt::Key_2: col = 2; row = 1; break;
    case Qt::Key_3: col = 2; row = 2; break;
    case Qt::Key_4: col = 4; row = 0; break;
    case Qt::Key_5: col = 4; row = 1; break;
    case Qt::Key_6: col = 4; row = 2; break;
    case Qt::Key_7: col = 6; row = 0; break;
    case Qt::Key_8: col = 6; row = 1; break;
    case Qt::Key_9: col = 6; row = 2; break;

    // Special keys
    case Qt::Key_Return:
    case Qt::Key_Enter: col = 0; row = 6; break;
    case Qt::Key_Space:  col = 0; row = 2; break;
    case Qt::Key_Backspace: col = 8; row = 5; break; // CL key
    case Qt::Key_Left:  col = 8; row = 0; break;
    case Qt::Key_Right: col = 0xC; row = 3; break;
    case Qt::Key_Up:    col = 9; row = 1; break;
    case Qt::Key_Down:  col = 0xB; row = 2; break;

    // F-keys
    case Qt::Key_F1: col = 1; row = 5; break;
    case Qt::Key_F2: col = 2; row = 6; break;
    case Qt::Key_F3: col = 3; row = 7; break;
    case Qt::Key_F4: col = 4; row = 6; break;
    case Qt::Key_F5: col = 5; row = 7; break;
    case Qt::Key_F6: col = 6; row = 6; break;

    default: return;
    }

    if (col >= 0 && row >= 0) {
        m_ioPort->setKeyState(col, row, pressed);
        // Update visual state of matching button
        for (auto &btn : m_buttons) {
            if (btn.key.col == col && btn.key.row == row) {
                btn.pressed = pressed;
            }
        }
        update();
    }
}

// Static member (not used in this implementation, kept for reference)
const QMap<int, QPair<int,int>> KeyboardWidget::s_hostKeyMap;
