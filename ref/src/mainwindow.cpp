// mainwindow.cpp - PC-1500 Simulator main window
#include "mainwindow.h"
#include "lh5801.h"
#include "memory.h"
#include "ioport.h"
#include "lcd.h"
#include "keyboard.h"

#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QStatusBar>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QFrame>
#include <QDir>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGroupBox>
#include <QDirIterator>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_running(false),
      m_cycleBase(0),
      m_lastCycleCount(0), m_lastInstructionCount(0), m_instructionCount(0),
      m_lastLoadType(0),
      m_nextTimerIRQ(TIMER_IRQ_INTERVAL)
{
    // Create emulation components
    m_memory = std::make_unique<Memory>();
    m_ioPort = std::make_unique<IOPort>();
    m_memory->setIOPort(m_ioPort.get());
    m_cpu = std::make_unique<LH5801>(m_memory.get());

    // Give the CPU a reference to the IOPort for dynamic keyboard reads
    m_cpu->ioPort = m_ioPort.get();

    setupUI();
    createMenus();

    // Emulation timer: ~60Hz refresh rate
    m_emulationTimer = new QTimer(this);
    connect(m_emulationTimer, &QTimer::timeout, this, &MainWindow::onEmulationTick);

    // Status update timer: 2Hz for performance display
    m_statusTimer = new QTimer(this);
    connect(m_statusTimer, &QTimer::timeout, this, &MainWindow::onStatusUpdate);
    m_statusTimer->start(500);

    // Performance timer
    m_perfTimer.start();

    // Scan for ROMs in the rom/ directory (recursive)
    scanROMDirectory();

    setWindowTitle("PC-1500 Simulator");
    statusBar()->showMessage("Select a ROM to begin emulation.");
}

MainWindow::~MainWindow() = default;

void MainWindow::setupUI() {
    QWidget *central = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(central);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    // === ROM Selection Panel ===
    QHBoxLayout *romPanel = new QHBoxLayout();
    romPanel->setSpacing(8);

    QLabel *romLabel = new QLabel("ROM:", this);
    romLabel->setStyleSheet("font-weight: bold;");
    romPanel->addWidget(romLabel);

    m_romCombo = new QComboBox(this);
    m_romCombo->setMinimumWidth(300);
    m_romCombo->setToolTip("Select a ROM image — auto-loads on selection");
    // Use activated() so clicking the already-selected item also triggers load
    connect(m_romCombo, QOverload<int>::of(&QComboBox::activated),
            this, &MainWindow::onRomActivated);
    romPanel->addWidget(m_romCombo, 1);

    QPushButton *browseBtn = new QPushButton("Browse...", this);
    browseBtn->setToolTip("Browse for a ROM file on disk");
    connect(browseBtn, &QPushButton::clicked, this, &MainWindow::onLoadROM);
    romPanel->addWidget(browseBtn);

    romPanel->addSpacing(16);

    m_resetBtn = new QPushButton("Reset", this);
    m_resetBtn->setToolTip("Reset the CPU (Ctrl+R)");
    connect(m_resetBtn, &QPushButton::clicked, this, &MainWindow::onReset);
    romPanel->addWidget(m_resetBtn);

    m_pauseBtn = new QPushButton("Pause", this);
    m_pauseBtn->setToolTip("Pause/resume emulation (Ctrl+P)");
    connect(m_pauseBtn, &QPushButton::clicked, this, &MainWindow::onPause);
    romPanel->addWidget(m_pauseBtn);

    // Status label on the same row
    m_statusLabel = new QLabel("No ROM loaded", this);
    m_statusLabel->setStyleSheet("color: #888; font-size: 11px; padding: 2px;");
    romPanel->addWidget(m_statusLabel);

    layout->addLayout(romPanel);

    // Separator
    QFrame *line1 = new QFrame(this);
    line1->setFrameShape(QFrame::HLine);
    line1->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line1);

    // LCD display (scale 6 = larger display)
    m_lcd = new LcdWidget(m_memory.get(), this);
    m_lcd->setScale(6);
    layout->addWidget(m_lcd, 0, Qt::AlignCenter);

    // Separator
    QFrame *line2 = new QFrame(this);
    line2->setFrameShape(QFrame::HLine);
    line2->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line2);

    // === Execution Status Panel ===
    QGroupBox *statusGroup = new QGroupBox("Execution Status", this);
    QGridLayout *statusGrid = new QGridLayout(statusGroup);
    statusGrid->setContentsMargins(8, 4, 8, 4);
    statusGrid->setHorizontalSpacing(20);
    statusGrid->setVerticalSpacing(2);

    QString labelStyle = "font-family: monospace; font-size: 11px;";
    QString valueStyle = "font-family: monospace; font-size: 11px; color: #0066CC;";

    QLabel *ipsTitle = new QLabel("Speed:", this);
    ipsTitle->setStyleSheet(labelStyle);
    m_ipsLabel = new QLabel("-- IPS / -- Hz", this);
    m_ipsLabel->setStyleSheet(valueStyle);
    statusGrid->addWidget(ipsTitle, 0, 0);
    statusGrid->addWidget(m_ipsLabel, 0, 1);

    QLabel *pcTitle = new QLabel("PC:", this);
    pcTitle->setStyleSheet(labelStyle);
    m_pcLabel = new QLabel("P=---- S=---- A=--", this);
    m_pcLabel->setStyleSheet(valueStyle);
    statusGrid->addWidget(pcTitle, 0, 2);
    statusGrid->addWidget(m_pcLabel, 0, 3);

    QLabel *regTitle = new QLabel("Regs:", this);
    regTitle->setStyleSheet(labelStyle);
    m_regLabel = new QLabel("X=---- Y=---- U=---- T=--", this);
    m_regLabel->setStyleSheet(valueStyle);
    statusGrid->addWidget(regTitle, 1, 0);
    statusGrid->addWidget(m_regLabel, 1, 1);

    QLabel *memTitle = new QLabel("Mem:", this);
    memTitle->setStyleSheet(labelStyle);
    m_memLabel = new QLabel("ROM: -- | RAM: --", this);
    m_memLabel->setStyleSheet(valueStyle);
    statusGrid->addWidget(memTitle, 1, 2);
    statusGrid->addWidget(m_memLabel, 1, 3);

    statusGrid->setColumnStretch(1, 1);
    statusGrid->setColumnStretch(3, 1);

    layout->addWidget(statusGroup);

    // Separator
    QFrame *line3 = new QFrame(this);
    line3->setFrameShape(QFrame::HLine);
    line3->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line3);

    // Keyboard
    m_keyboard = new KeyboardWidget(m_ioPort.get(), this);
    layout->addWidget(m_keyboard, 0, Qt::AlignCenter);

    setCentralWidget(central);
}

void MainWindow::scanROMDirectory() {
    m_romCombo->clear();

    // Look for rom/ directory in several likely locations
    QStringList searchPaths;
    searchPaths << QCoreApplication::applicationDirPath() + "/rom";
    searchPaths << QCoreApplication::applicationDirPath() + "/../rom";
    searchPaths << QCoreApplication::applicationDirPath() + "/../../rom";
    searchPaths << QDir::currentPath() + "/rom";
    searchPaths << "rom";

    m_romDir.clear();
    for (const QString &path : searchPaths) {
        QDir dir(path);
        if (dir.exists()) {
            m_romDir = dir.absolutePath();
            break;
        }
    }

    if (m_romDir.isEmpty()) {
        m_romCombo->addItem("(no rom/ directory found)");
        m_statusLabel->setText("Warning: rom/ directory not found. Use Browse to load a ROM.");
        return;
    }

    // Recursively scan for ROM files
    QStringList filters;
    filters << "*.ROM" << "*.rom" << "*.bin" << "*.dump";

    QDirIterator it(m_romDir, filters, QDir::Files, QDirIterator::Subdirectories);

    QList<QPair<QString, QString>> romFiles;

    while (it.hasNext()) {
        it.next();
        QFileInfo fi = it.fileInfo();
        QString relPath = QDir(m_romDir).relativeFilePath(fi.absoluteFilePath());
        QString label = QString("%1  (%2 KB)")
            .arg(relPath)
            .arg(fi.size() / 1024.0, 0, 'f', 1);
        romFiles.append(qMakePair(label, fi.absoluteFilePath()));
    }

    std::sort(romFiles.begin(), romFiles.end(),
        [](const QPair<QString,QString> &a, const QPair<QString,QString> &b) {
            return a.first < b.first;
        });

    if (romFiles.isEmpty()) {
        m_romCombo->addItem("(no ROM files found)");
        m_statusLabel->setText("No ROM files in " + m_romDir);
        return;
    }

    for (const auto &rom : romFiles) {
        m_romCombo->addItem(rom.first, rom.second);
    }

    m_statusLabel->setText(QString("Found %1 ROM(s) in %2")
        .arg(romFiles.size()).arg(m_romDir));
}

bool MainWindow::loadROMFile(const QString &path) {
    if (path.isEmpty()) return false;

    // Stop current emulation
    m_running = false;
    m_emulationTimer->stop();

    // Full reset: clear display buffer, all RAM
    m_memory->clearAll();
    m_lcd->refresh();

    // Auto-detect ROM type and load accordingly
    m_lastLoadType = m_memory->loadAuto(path.toUtf8().constData());
    if (m_lastLoadType == 0) {
        return false;
    }

    m_cpu->reset();
    m_instructionCount = 0;
    m_lastCycleCount = 0;
    m_lastInstructionCount = 0;
    m_cycleBase = 0;
    m_nextTimerIRQ = TIMER_IRQ_INTERVAL;
    m_rtcTimer.start();
    m_perfTimer.restart();
    m_running = true;
    m_emulationTimer->start(16);  // ~60Hz
    m_pauseBtn->setText("Pause");
    return true;
}

void MainWindow::createMenus() {
    QMenu *fileMenu = menuBar()->addMenu("&File");

    QAction *loadAct = fileMenu->addAction("&Load ROM...");
    loadAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    connect(loadAct, &QAction::triggered, this, &MainWindow::onLoadROM);

    QAction *rescanAct = fileMenu->addAction("Re&scan ROM directory");
    connect(rescanAct, &QAction::triggered, this, &MainWindow::scanROMDirectory);

    fileMenu->addSeparator();

    QAction *quit = fileMenu->addAction("&Quit");
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    QMenu *emulationMenu = menuBar()->addMenu("&Emulation");

    QAction *resetAct = emulationMenu->addAction("&Reset");
    resetAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    connect(resetAct, &QAction::triggered, this, &MainWindow::onReset);

    QAction *pauseAct = emulationMenu->addAction("&Pause/Resume");
    pauseAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    connect(pauseAct, &QAction::triggered, this, &MainWindow::onPause);

    QMenu *helpMenu = menuBar()->addMenu("&Help");
    QAction *aboutAct = helpMenu->addAction("&About");
    connect(aboutAct, &QAction::triggered, this, [this]() {
        QMessageBox::about(this, "About PC-1500 Simulator",
            "Sharp PC-1500 Pocket Computer Simulator\n\n"
            "Emulates the LH5801 CPU at 1.3 MHz,\n"
            "156x7 LCD, and keyboard matrix.\n\n"
            "Synchronized to real-time clock.");
    });
}

void MainWindow::onLoadROM() {
    QString startDir = m_romDir.isEmpty() ? QString() : m_romDir;
    QString filename = QFileDialog::getOpenFileName(
        this, "Load PC-1500 ROM", startDir,
        "ROM files (*.bin *.rom *.ROM *.dump);;All files (*)");

    if (filename.isEmpty()) return;

    if (loadROMFile(filename)) {
        QFileInfo fi(filename);
        QString typeStr, msg;
        switch (m_lastLoadType) {
            case 2:  typeStr = "Option Module";
                     msg = "Option module loaded at 0000-3FFF. Need system ROM for full boot."; break;
            case 3:  typeStr = "Peripheral ROM";
                     msg = "CE-158 peripheral ROM loaded at 8000-BFFF."; break;
            default: typeStr = "System ROM";
                     msg = "System ROM loaded. Emulation running at 1.3 MHz."; break;
        }
        m_statusLabel->setText(QString("Loaded: %1 (%2 KB, %3) - Running")
            .arg(fi.fileName()).arg(fi.size() / 1024.0, 0, 'f', 1).arg(typeStr));
        statusBar()->showMessage(msg);
    } else {
        QMessageBox::warning(this, "Error",
            "Failed to load ROM file:\n" + filename);
    }
}

void MainWindow::onRomActivated(int index) {
    if (index < 0) return;

    QString path = m_romCombo->itemData(index).toString();
    if (path.isEmpty()) return;

    if (loadROMFile(path)) {
        QFileInfo fi(path);
        QString typeStr, msg;
        switch (m_lastLoadType) {
            case 2:  typeStr = "Option Module";
                     msg = "Option module loaded at 0000-3FFF. Need system ROM for full boot."; break;
            case 3:  typeStr = "Peripheral ROM";
                     msg = "CE-158 peripheral ROM loaded at 8000-BFFF."; break;
            default: typeStr = "System ROM";
                     msg = "System ROM loaded. Emulation running at 1.3 MHz."; break;
        }
        m_statusLabel->setText(QString("Loaded: %1 (%2 KB, %3) - Running")
            .arg(fi.fileName()).arg(fi.size() / 1024.0, 0, 'f', 1).arg(typeStr));
        statusBar()->showMessage(msg);
    } else {
        QMessageBox::warning(this, "Error",
            "Failed to load ROM file:\n" + path);
    }
}

void MainWindow::onReset() {
    m_memory->clearAll();
    // Re-load current ROM if one is loaded
    int idx = m_romCombo->currentIndex();
    if (idx >= 0) {
        QString path = m_romCombo->itemData(idx).toString();
        if (!path.isEmpty()) {
            m_memory->loadAuto(path.toUtf8().constData());
        }
    }
    m_cpu->reset();
    m_instructionCount = 0;
    m_lastCycleCount = 0;
    m_lastInstructionCount = 0;
    m_cycleBase = 0;
    m_nextTimerIRQ = TIMER_IRQ_INTERVAL;
    m_rtcTimer.start();
    m_perfTimer.restart();
    statusBar()->showMessage("CPU reset.");
    if (!m_running) {
        m_running = true;
        m_emulationTimer->start(16);
        m_pauseBtn->setText("Pause");
    }
}

void MainWindow::onPause() {
    if (m_running) {
        m_running = false;
        m_emulationTimer->stop();
        m_pauseBtn->setText("Resume");
        statusBar()->showMessage("Emulation paused.");
    } else {
        m_running = true;
        m_emulationTimer->start(16);
        m_pauseBtn->setText("Pause");
        // Reset RTC base to prevent burst of catch-up cycles
        m_cycleBase = m_cpu->totalCycles;
        m_rtcTimer.restart();
        m_perfTimer.restart();
        m_lastCycleCount = m_cpu->totalCycles;
        m_lastInstructionCount = m_instructionCount;
        statusBar()->showMessage("Emulation resumed.");
    }
}

void MainWindow::onEmulationTick() {
    if (!m_running) return;

    // RTC-synchronized execution: calculate how many cycles should have run
    qint64 elapsedUs = m_rtcTimer.nsecsElapsed() / 1000;
    uint64_t targetTotalCycles = m_cycleBase + (uint64_t)(elapsedUs * CPU_CLOCK_MHZ);

    // Calculate cycles to run this tick
    uint64_t currentCycles = m_cpu->totalCycles;
    if (targetTotalCycles <= currentCycles) {
        // Ahead of real time — just refresh LCD, don't run more cycles
        m_lcd->refresh();
        return;
    }

    uint64_t cyclesToRun = targetTotalCycles - currentCycles;
    // Cap to prevent UI freeze
    if (cyclesToRun > MAX_CYCLES_PER_TICK) {
        cyclesToRun = MAX_CYCLES_PER_TICK;
        // Reset RTC base to prevent perpetual catch-up
        m_cycleBase = m_cpu->totalCycles + cyclesToRun;
        m_rtcTimer.restart();
    }

    int ran = 0;
    while (ran < (int)cyclesToRun) {
        int cycles = m_cpu->step();
        ran += cycles;
        m_instructionCount++;

        // Fire timer interrupt at 512Hz (every ~2539 cycles)
        if (m_cpu->totalCycles >= m_nextTimerIRQ) {
            // Set IF register bit 0 (timer flag) BEFORE triggering the IRQ.
            // The ROM ISR reads F00B to check what caused the interrupt.
            // Bit 0 = timer, bit 1 = serial/break. Timer must ONLY set bit 0.
            if (m_cpu->ioPort) {
                m_cpu->ioPort->setIFBit(0x01);
            }
            m_cpu->triggerTimerIRQ();
            m_nextTimerIRQ += TIMER_IRQ_INTERVAL;
        }
    }

    // Refresh the LCD display
    m_lcd->refresh();
}

void MainWindow::onStatusUpdate() {
    if (!m_running) {
        if (m_cpu) {
            m_pcLabel->setText(QString("P=%1 S=%2 A=%3")
                .arg(m_cpu->P, 4, 16, QChar('0')).toUpper()
                .arg(m_cpu->S, 4, 16, QChar('0')).toUpper()
                .arg(m_cpu->A, 2, 16, QChar('0')).toUpper());
            m_regLabel->setText(QString("X=%1 Y=%2 U=%3 T=%4")
                .arg(m_cpu->X, 4, 16, QChar('0')).toUpper()
                .arg(m_cpu->Y, 4, 16, QChar('0')).toUpper()
                .arg(m_cpu->U, 4, 16, QChar('0')).toUpper()
                .arg(m_cpu->T, 2, 16, QChar('0')).toUpper());
        }
        m_ipsLabel->setText("PAUSED");
        return;
    }

    qint64 elapsedMs = m_perfTimer.elapsed();
    if (elapsedMs > 0) {
        uint64_t deltaInstr = m_instructionCount - m_lastInstructionCount;
        uint64_t deltaCycles = m_cpu->totalCycles - m_lastCycleCount;

        double ips = (double)deltaInstr * 1000.0 / (double)elapsedMs;
        double mhz = (double)deltaCycles * 1000.0 / (double)elapsedMs / 1000000.0;

        QString ipsStr;
        if (ips > 1000000) {
            ipsStr = QString("%1 MIPS").arg(ips / 1000000.0, 0, 'f', 2);
        } else if (ips > 1000) {
            ipsStr = QString("%1 KIPS").arg(ips / 1000.0, 0, 'f', 1);
        } else {
            ipsStr = QString("%1 IPS").arg((int)ips);
        }
        m_ipsLabel->setText(QString("%1 | %2 MHz")
            .arg(ipsStr).arg(mhz, 0, 'f', 3));

        m_lastInstructionCount = m_instructionCount;
        m_lastCycleCount = m_cpu->totalCycles;
        m_perfTimer.restart();
    }

    if (m_cpu) {
        m_pcLabel->setText(QString("P=%1 S=%2 A=%3")
            .arg(m_cpu->P, 4, 16, QChar('0')).toUpper()
            .arg(m_cpu->S, 4, 16, QChar('0')).toUpper()
            .arg(m_cpu->A, 2, 16, QChar('0')).toUpper());
        m_regLabel->setText(QString("X=%1 Y=%2 U=%3 T=%4")
            .arg(m_cpu->X, 4, 16, QChar('0')).toUpper()
            .arg(m_cpu->Y, 4, 16, QChar('0')).toUpper()
            .arg(m_cpu->U, 4, 16, QChar('0')).toUpper()
            .arg(m_cpu->T, 2, 16, QChar('0')).toUpper());

        bool romLoaded = m_memory->isRomLoaded();
        m_memLabel->setText(QString("ROM: %1 | Cycles: %2")
            .arg(romLoaded ? "Loaded" : "None")
            .arg(m_cpu->totalCycles));
    }
}
