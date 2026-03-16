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
