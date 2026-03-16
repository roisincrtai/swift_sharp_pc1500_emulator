// mainwindow.h - PC-1500 Simulator main window
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QElapsedTimer>
#include <memory>

class QComboBox;
class QPushButton;
class QLabel;
class LH5801;
class Memory;
class IOPort;
class LcdWidget;
class KeyboardWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void onEmulationTick();
    void onLoadROM();           // Load ROM from file dialog
    void onRomActivated(int index); // Auto-load ROM on combo selection
    void onReset();
    void onPause();
    void onStatusUpdate();      // Update status panel info

private:
    void createMenus();
    void setupUI();
    void scanROMDirectory();    // Scan rom/ for available ROMs (recursive)
    bool loadROMFile(const QString &path);

    // Emulation components
    std::unique_ptr<Memory>   m_memory;
    std::unique_ptr<IOPort>   m_ioPort;
    std::unique_ptr<LH5801>   m_cpu;

    // UI components
    LcdWidget      *m_lcd;
    KeyboardWidget *m_keyboard;

    // ROM selection panel
    QComboBox   *m_romCombo;
    QPushButton *m_resetBtn;
    QPushButton *m_pauseBtn;
    QLabel      *m_statusLabel;

    // Execution status labels
    QLabel      *m_ipsLabel;
    QLabel      *m_pcLabel;
    QLabel      *m_regLabel;
    QLabel      *m_memLabel;

    // Emulation timer (drives CPU execution at ~60Hz)
    QTimer *m_emulationTimer;
    bool    m_running;

    // Status update timer (2Hz)
    QTimer *m_statusTimer;

    // RTC-synchronized timing
    QElapsedTimer m_rtcTimer;   // Real-time clock for cycle pacing
    uint64_t m_cycleBase;       // CPU cycles at last RTC reset

    // Performance tracking
    QElapsedTimer m_perfTimer;
    uint64_t m_lastCycleCount;
    uint64_t m_lastInstructionCount;
    uint64_t m_instructionCount;

    // Path to rom/ directory
    QString m_romDir;

    // Last ROM load type: 0=error, 1=system ROM, 2=option module
    int m_lastLoadType;

    // Timer interrupt tracking
    uint64_t m_nextTimerIRQ;  // Cycle count at which next timer IRQ fires

    // CPU clock speed: 1.3 MHz = 1.3 cycles per microsecond
    static constexpr double CPU_CLOCK_MHZ = 1.3;
    // Max cycles per tick to prevent UI freeze (50ms worth)
    static const int MAX_CYCLES_PER_TICK = 65000;
    // Timer interrupt interval: 512Hz at 1.3MHz = ~2539 cycles
    static const int TIMER_IRQ_INTERVAL = 2539;
};

#endif // MAINWINDOW_H
