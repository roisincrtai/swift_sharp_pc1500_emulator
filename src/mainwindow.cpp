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
      m_speedMultiplier(1),
      m_lastCycleCount(0), m_lastInstructionCount(0), m_instructionCount(0)
{
    // Create emulation components
    m_memory = std::make_unique<Memory>();
    m_ioPort = std::make_unique<IOPort>();
    m_memory->setIOPort(m_ioPort.get());
    m_cpu = std::make_unique<LH5801>(m_memory.get());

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
    connect(m_romCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onLoadSelectedROM);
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

    layout->addLayout(romPanel);

    // === Speed Control Panel ===
    QHBoxLayout *speedPanel = new QHBoxLayout();
    speedPanel->setSpacing(8);

    QLabel *speedTitle = new QLabel("Speed:", this);
    speedTitle->setStyleSheet("font-weight: bold;");
    speedPanel->addWidget(speedTitle);

    m_speedCombo = new QComboBox(this);
    m_speedCombo->addItem("1x (1.3 MHz)", 1);
    m_speedCombo->addItem("2x (2.6 MHz)", 2);
    m_speedCombo->addItem("5x (6.5 MHz)", 5);
    m_speedCombo->addItem("10x (13 MHz)", 10);
    m_speedCombo->addItem("25x (32.5 MHz)", 25);
    m_speedCombo->addItem("50x (65 MHz)", 50);
    m_speedCombo->addItem("100x (130 MHz)", 100);
    m_speedCombo->setCurrentIndex(3);  // Default to 10x
    m_speedMultiplier = 10;
    connect(m_speedCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onSpeedChanged);
    speedPanel->addWidget(m_speedCombo);

    m_speedLabel = new QLabel("Effective: ~13 MHz", this);
    m_speedLabel->setStyleSheet("color: #666; font-size: 11px;");
    speedPanel->addWidget(m_speedLabel);

    speedPanel->addStretch(1);

    // Status label
    m_statusLabel = new QLabel("No ROM loaded", this);
    m_statusLabel->setStyleSheet("color: #888; font-size: 11px; padding: 2px;");
    speedPanel->addWidget(m_statusLabel);

    layout->addLayout(speedPanel);

    // Separator
    QFrame *line1 = new QFrame(this);
    line1->setFrameShape(QFrame::HLine);
    line1->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line1);

    // LCD display (scale 6 = larger display)
    m_lcd = new LcdWidget(m_memory.get(), this);
    m_lcd->setScale(6);
    m_lcd->setCpu(m_cpu.get());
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

void MainWindow::onSpeedChanged(int index) {
    m_speedMultiplier = m_speedCombo->currentData().toInt();
    double mhz = 1.3 * m_speedMultiplier;
    m_speedLabel->setText(QString("Effective: ~%1 MHz").arg(mhz, 0, 'f', 1));
}

void MainWindow::scanROMDirectory() {
    // Block signals while populating to prevent auto-load triggers
    m_romCombo->blockSignals(true);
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
        m_romCombo->blockSignals(false);
        return;
    }

    // Recursively scan for ROM files (case-insensitive matching)
    QStringList filters;
    filters << "*.ROM" << "*.rom" << "*.bin" << "*.dump";

    QDirIterator it(m_romDir, filters, QDir::Files, QDirIterator::Subdirectories);

    QList<QPair<QString, QString>> romFiles;  // label, path

    while (it.hasNext()) {
        it.next();
        QFileInfo fi = it.fileInfo();

        // Build label with relative path from rom/ directory
        QString relPath = QDir(m_romDir).relativeFilePath(fi.absoluteFilePath());
        QString label = QString("%1  (%2 KB)")
            .arg(relPath)
            .arg(fi.size() / 1024.0, 0, 'f', 1);
        romFiles.append(qMakePair(label, fi.absoluteFilePath()));
    }

    // Sort by label
    std::sort(romFiles.begin(), romFiles.end(),
        [](const QPair<QString,QString> &a, const QPair<QString,QString> &b) {
            return a.first < b.first;
        });

    if (romFiles.isEmpty()) {
        m_romCombo->addItem("(no ROM files found)");
        m_statusLabel->setText("No ROM files in " + m_romDir);
        m_romCombo->blockSignals(false);
        return;
    }

    for (const auto &rom : romFiles) {
        m_romCombo->addItem(rom.first, rom.second);
    }

    m_statusLabel->setText(QString("Found %1 ROM(s) in %2")
        .arg(romFiles.size()).arg(m_romDir));
    m_romCombo->blockSignals(false);
}

bool MainWindow::loadROMFile(const QString &path) {
    if (path.isEmpty()) return false;

    // Stop current emulation
    m_running = false;
    m_emulationTimer->stop();

    // Clear display buffer and refresh LCD before loading new ROM
    m_memory->clearDisplayBuffer();
    m_lcd->refresh();

    if (!m_memory->loadROM(path.toUtf8().constData())) {
        return false;
    }

    m_cpu->reset();
    m_instructionCount = 0;
    m_lastCycleCount = 0;
    m_lastInstructionCount = 0;
    m_perfTimer.restart();
    m_running = true;
    m_emulationTimer->start(16);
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
            "Emulates the LH5801 CPU, 156x7 LCD,\n"
            "and keyboard matrix.\n\n"
            "ROMs are loaded from the rom/ directory.\n"
            "Subdirectories are scanned recursively.");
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
        m_statusLabel->setText(QString("Loaded: %1 (%2 KB) - Running")
            .arg(fi.fileName()).arg(fi.size() / 1024.0, 0, 'f', 1));
        statusBar()->showMessage("ROM loaded. Emulation running.");
    } else {
        QMessageBox::warning(this, "Error",
            "Failed to load ROM file:\n" + filename);
    }
}

void MainWindow::onLoadSelectedROM(int index) {
    if (index < 0) return;

    QString path = m_romCombo->itemData(index).toString();
    if (path.isEmpty()) return;  // Placeholder item like "(no ROM files found)"

    if (loadROMFile(path)) {
        QFileInfo fi(path);
        m_statusLabel->setText(QString("Loaded: %1 (%2 KB) - Running")
            .arg(fi.fileName()).arg(fi.size() / 1024.0, 0, 'f', 1));
        statusBar()->showMessage("ROM loaded. Emulation running.");
    } else {
        QMessageBox::warning(this, "Error",
            "Failed to load ROM file:\n" + path);
    }
}

void MainWindow::onReset() {
    m_cpu->reset();
    m_instructionCount = 0;
    m_lastCycleCount = 0;
    m_lastInstructionCount = 0;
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
        m_perfTimer.restart();
        m_lastCycleCount = m_cpu->totalCycles;
        m_lastInstructionCount = m_instructionCount;
        statusBar()->showMessage("Emulation resumed.");
    }
}

void MainWindow::onEmulationTick() {
    if (!m_running) return;

    // Read keyboard input ONCE per tick (not per instruction)
    m_cpu->inputPort = m_ioPort->readKeyInput();

    // Execute enough CPU cycles for one frame, scaled by speed multiplier
    int targetCycles = BASE_CYCLES_PER_TICK * m_speedMultiplier;
    int cyclesThisTick = 0;

    while (cyclesThisTick < targetCycles) {
        int cycles = m_cpu->step();
        cyclesThisTick += cycles;
        m_instructionCount++;

        // Poll keyboard periodically during long ticks (every ~5000 cycles)
        // This ensures keyboard responsiveness at high speed multipliers
        if (m_speedMultiplier > 5 && (cyclesThisTick % 5000) < cycles) {
            m_cpu->inputPort = m_ioPort->readKeyInput();
        }
    }

    // Refresh the LCD display
    m_lcd->refresh();
}

void MainWindow::onStatusUpdate() {
    if (!m_running) {
        // Show static state when paused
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
        // Calculate instructions per second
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

    // Update register display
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

        // Memory status
        bool romLoaded = m_memory->isRomLoaded();
        m_memLabel->setText(QString("ROM: %1 | Cycles: %2")
            .arg(romLoaded ? "Loaded" : "None")
            .arg(m_cpu->totalCycles));
    }
}
