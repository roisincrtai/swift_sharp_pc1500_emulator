// keyboard.h - PC-1500 keyboard widget
// Emulates the 62-key QWERTY keyboard with key matrix scanning
#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <QWidget>
#include <QMap>
#include <QPair>

class IOPort;

// Key mapping: Qt key -> (column, row) in the PC-1500 key matrix
struct PC1500Key {
    int col;        // Column: 0-7 via PA, 8-15 via PB
    int row;        // IN row (0-7)
    QString label;  // Display label on the button
};

class KeyboardWidget : public QWidget {
    Q_OBJECT

public:
    explicit KeyboardWidget(IOPort *ioPort, QWidget *parent = nullptr);
    ~KeyboardWidget() override = default;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;

private:
    IOPort *m_ioPort;

    // Button layout
    struct ButtonRect {
        QRect rect;
        PC1500Key key;
        bool pressed;
    };
    QVector<ButtonRect> m_buttons;

    void setupLayout();
    int  hitTest(const QPoint &pos) const;

    // PC keyboard -> PC-1500 key mapping
    void mapHostKey(int qtKey, bool pressed);

    // Key matrix mapping table (from manual section 4-4)
    // Column = PA0-PA7 strobe, Row = IN0-IN7 input
    static const QMap<int, QPair<int,int>> s_hostKeyMap;
};

#endif // KEYBOARD_H
