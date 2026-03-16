##############################################################################
# PC-1500 Simulator - qmake project file
# Sharp PC-1500 pocket computer emulator using Qt and C++
##############################################################################

QT       += core gui widgets

TARGET    = pc1500simulator
TEMPLATE  = app

CONFIG   += c++17
CONFIG   += warn_on

# Optimisation for release builds
QMAKE_CXXFLAGS_RELEASE += -O2

# Build output goes into build/ directory
DESTDIR     = build
OBJECTS_DIR = build/obj
MOC_DIR     = build/moc
RCC_DIR     = build/rcc
UI_DIR      = build/ui

# Clean targets: also remove app bundle and build directory contents
macx: QMAKE_CLEAN += -r build/pc1500simulator.app
QMAKE_CLEAN += build/pc1500simulator build/pc1500simulator.exe
QMAKE_DISTCLEAN += -r build/

INCLUDEPATH += src

##############################################################################
# Source files
##############################################################################

HEADERS += \
    src/lh5801.h \
    src/memory.h \
    src/lcd.h \
    src/keyboard.h \
    src/ioport.h \
    src/mainwindow.h

SOURCES += \
    src/main.cpp \
    src/lh5801.cpp \
    src/memory.cpp \
    src/lcd.cpp \
    src/keyboard.cpp \
    src/ioport.cpp \
    src/mainwindow.cpp
