// lcd.h - PC-1500 LCD display widget
// 156 x 7 dot matrix LCD using SC882G display driver chips
// Display buffer at 7600-76FF (chips 1,3) and 7700-77FF (chips 2,4)
#ifndef LCD_H
#define LCD_H

#include <QWidget>
#include <QImage>

class Memory;
class LH5801;

class LcdWidget : public QWidget {
    Q_OBJECT

public:
    explicit LcdWidget(Memory *mem, QWidget *parent = nullptr);
    ~LcdWidget() override = default;

    // Pixel scale factor
    void setScale(int scale) { m_scale = scale; updateGeometry(); }
    int scale() const { return m_scale; }

    // Set CPU reference (for DISP flip-flop check)
    void setCpu(LH5801 *cpu) { m_cpu = cpu; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

public slots:
    void refresh();   // Call to update display from memory buffer

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Memory *m_mem;
    LH5801 *m_cpu;
    int m_scale;

    // LCD dimensions
    static const int LCD_WIDTH  = 156;
    static const int LCD_HEIGHT = 7;

    // Offscreen framebuffer (1 pixel per LCD dot)
    QImage m_framebuffer;

    // Colours
    QColor m_bgColor;
    QColor m_fgColor;
};

#endif // LCD_H
