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
    void onLoadROM();        // Load ROM from file dialog
    void onLoadSelectedROM(); // Load ROM selected in combo box
    void onReset();
    void onPause();
    void onStatusUpdate();   // Update status panel info

private:
    void createMenus();
    void setupUI();
    void scanROMDirectory();  // Scan rom/ for available ROMs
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
    QPushButton *m_loadBtn;
    QPushButton *m_resetBtn;
    QPushButton *m_pauseBtn;
    QLabel      *m_statusLabel;

    // Execution status labels
    QLabel      *m_ipsLabel;     // Instructions per second
    QLabel      *m_pcLabel;      // Program counter
    QLabel      *m_regLabel;     // Register values
    QLabel      *m_memLabel;     // Memory usage

    // Emulation timer (drives CPU execution)
    QTimer *m_emulationTimer;
    bool    m_running;

    // Status update timer (1Hz)
    QTimer *m_statusTimer;

    // Performance tracking
    QElapsedTimer m_perfTimer;
    uint64_t m_lastCycleCount;
    uint64_t m_lastInstructionCount;
    uint64_t m_instructionCount;

    // Path to rom/ directory (relative to executable)
    QString m_romDir;

    // CPU cycles per timer tick
    // PC-1500 runs at 1.3MHz, timer at ~60Hz => ~21667 cycles per tick
    static const int CYCLES_PER_TICK = 21667;
};

#endif // MAINWINDOW_H
