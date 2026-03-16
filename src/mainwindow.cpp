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

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_running(false)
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

    // Scan for ROMs in the rom/ directory
    scanROMDirectory();

    setWindowTitle("PC-1500 Simulator");
    statusBar()->showMessage("Select a ROM and click Load to begin.");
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
    m_romCombo->setMinimumWidth(220);
    m_romCombo->setToolTip("Select a ROM image from the rom/ directory");
    romPanel->addWidget(m_romCombo, 1);

    m_loadBtn = new QPushButton("Load", this);
    m_loadBtn->setToolTip("Load the selected ROM and start emulation");
    connect(m_loadBtn, &QPushButton::clicked, this, &MainWindow::onLoadSelectedROM);
    romPanel->addWidget(m_loadBtn);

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

    // Status label
    m_statusLabel = new QLabel("No ROM loaded", this);
    m_statusLabel->setStyleSheet("color: #888; font-size: 11px; padding: 2px;");
    layout->addWidget(m_statusLabel);

    // Separator
    QFrame *line1 = new QFrame(this);
    line1->setFrameShape(QFrame::HLine);
    line1->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line1);

    // LCD display
    m_lcd = new LcdWidget(m_memory.get(), this);
    m_lcd->setScale(4);
    layout->addWidget(m_lcd, 0, Qt::AlignCenter);

    // Separator
    QFrame *line2 = new QFrame(this);
    line2->setFrameShape(QFrame::HLine);
    line2->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line2);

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

    // Scan for ROM files (case-insensitive matching)
    QDir dir(m_romDir);
    QStringList filters;
    filters << "*.ROM" << "*.rom" << "*.bin" << "*.dump";
    QFileInfoList romFiles = dir.entryInfoList(filters, QDir::Files, QDir::Name);

    if (romFiles.isEmpty()) {
        m_romCombo->addItem("(no ROM files found)");
        m_statusLabel->setText("No ROM files in " + m_romDir);
        return;
    }

    for (const QFileInfo &fi : romFiles) {
        QString label = QString("%1  (%2 KB)")
            .arg(fi.fileName())
            .arg(fi.size() / 1024.0, 0, 'f', 1);
        m_romCombo->addItem(label, fi.absoluteFilePath());
    }

    m_statusLabel->setText(QString("Found %1 ROM(s) in %2")
        .arg(romFiles.size()).arg(m_romDir));
}

bool MainWindow::loadROMFile(const QString &path) {
    if (path.isEmpty()) return false;

    // Stop current emulation
    m_running = false;
    m_emulationTimer->stop();

    if (!m_memory->loadROM(path.toUtf8().constData())) {
        return false;
    }

    m_cpu->reset();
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
            "ROMs are loaded from the rom/ directory.");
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

void MainWindow::onLoadSelectedROM() {
    int idx = m_romCombo->currentIndex();
    if (idx < 0) return;

    QString path = m_romCombo->currentData().toString();
    if (path.isEmpty()) {
        QMessageBox::information(this, "No ROM",
            "No valid ROM file selected.\nUse Browse to find a ROM file.");
        return;
    }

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
        statusBar()->showMessage("Emulation resumed.");
    }
}

void MainWindow::onEmulationTick() {
    if (!m_running) return;

    // Execute enough CPU cycles for one frame (~1.3MHz / 60Hz = ~21667 cycles)
    int cyclesThisTick = 0;
    while (cyclesThisTick < CYCLES_PER_TICK) {
        // Read keyboard input into CPU input port
        m_cpu->inputPort = m_ioPort->readKeyInput();

        int cycles = m_cpu->step();
        cyclesThisTick += cycles;
    }

    // Refresh the LCD display
    m_lcd->refresh();
}
