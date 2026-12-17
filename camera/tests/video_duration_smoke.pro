QT += core gui
CONFIG += console c++17
CONFIG -= app_bundle
TARGET = video_duration_smoke

SOURCES += \
    video_duration_smoke.cpp \
    ../InGaAs_Cam/videowriterworker.cpp

HEADERS += \
    ../InGaAs_Cam/videowriterworker.h

win32-msvc* {
    # 与主工程一致：优先用环境变量 OPENCV_DIR（build_local.ps1 会设置），否则退回默认值。
    isEmpty(OPENCV_DIR): OPENCV_DIR = $$(OPENCV_DIR)
    isEmpty(OPENCV_DIR): OPENCV_DIR = D:/opencv/build
    INCLUDEPATH += $$OPENCV_DIR/include ../InGaAs_Cam
    LIBS += -L$$OPENCV_DIR/x64/vc16/lib -lopencv_world4120
    QMAKE_CFLAGS += /utf-8
    QMAKE_CXXFLAGS += /utf-8
}
