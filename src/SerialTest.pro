QT += core gui widgets serialport bluetooth network printsupport concurrent

# Windows-only build.

# PEAK PCAN-Basic support (dynamically loads PCANBasic.dll)
SOURCES += pcanbackend.cpp
HEADERS += pcanbackend.h

SOURCES += miuixstyle.cpp
HEADERS += miuixstyle.h

win32-msvc* {
    # For Bluetooth LE in WinRT
    CONFIG += c++17
    SOURCES += winrtbluetooth.cpp
    HEADERS += winrtbluetooth.h
    LIBS += -lwindowsapp
} else {
    CONFIG += c++11
}


# The following define makes your compiler emit warnings if you use
# any Qt feature that has been marked deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    adaptivestackedwidget.cpp \
    connection.cpp \
    controlitem.cpp \
    ctrltab.cpp \
    datatab.cpp \
    devicetab.cpp \
    legenditemdialog.cpp \
    main.cpp \
    mainwindow.cpp \
    multicombobox.cpp \
    metadata.cpp \
    mycustomplot.cpp \
    mysettings.cpp \
    onlineupdater.cpp \
    plottab.cpp \
    protocol.cpp \
    protocoltab.cpp \
    serialpinout.cpp \
    settingstab.cpp \
    util.cpp

HEADERS += \
    metadata.h \
    adaptivestackedwidget.h \
    connection.h \
    controlitem.h \
    ctrltab.h \
    datatab.h \
    devicetab.h \
    legenditemdialog.h \
    mainwindow.h \
    multicombobox.h \
    mycustomplot.h \
    mysettings.h \
    onlineupdater.h \
    plottab.h \
    protocol.h \
    protocoltab.h \
    serialpinout.h \
    settingstab.h \
    util.h

FORMS += \
    ui/settingstab.ui \
    ui/legenditemdialog.ui \
    ui/serialpinout.ui \
    ui/devicetab.ui \
    ui/datatab.ui \
    ui/ctrltab.ui \
    ui/controlitem.ui \
    ui/mainwindow.ui \
    ui/plottab.ui \
    ui/protocoltab.ui

TRANSLATIONS += \
    i18n/SerialTest_zh_CN.ts

RC_ICONS = icon/icon.ico

VERSION = 0.3.5.3
QMAKE_TARGET_PRODUCT = "SerialTest"
QMAKE_TARGET_DESCRIPTION = "SerialTest"
QMAKE_TARGET_COMPANY = "Jamin-hub"
# Expose VERSION to the source files.
DEFINES += APP_VERSION=\\\"$$VERSION\\\"

RESOURCES += \
    i18n/language.qrc \
    miuix/miuix.qrc

SOURCES += qcustomplot.cpp
HEADERS += qcustomplot.h
