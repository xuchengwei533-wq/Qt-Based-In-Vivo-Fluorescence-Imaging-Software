QT       += core gui widgets serialport multimedia multimediawidgets concurrent network
greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17
CONFIG += lrelease embed_translations

TRANSLATIONS += translations/InGaAs_Cam_en.ts
QM_FILES_RESOURCE_PREFIX = /i18n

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
    cameraworker.cpp \
    fullscreenpreviewdialog.cpp \
    imageprocessing.cpp \
    main.cpp \
    mainwindow.cpp \
    mediaviewerdialog.cpp \
    previewmarker.cpp \
    videowriterworker.cpp

HEADERS += \
    cameraworker.h \
    fullscreenpreviewdialog.h \
    latestframebuffer.h \
    imageprocessing.h \
    mainwindow.h \
    mediaviewerdialog.h \
    previewmarker.h \
    videowriterworker.h

FORMS += \
    mainwindow.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target

win32-msvc* {
    # 本机路径覆盖顺序：local.pri > 环境变量 OPENCV_DIR > 默认值。
    # local.pri 不入库，见 local.pri.example，避免把某台机器的绝对路径写死在这里。
    exists($$PWD/local.pri): include($$PWD/local.pri)
    isEmpty(OPENCV_DIR): OPENCV_DIR = $$(OPENCV_DIR)
    isEmpty(OPENCV_DIR): OPENCV_DIR = D:/opencv/build
    !exists($$OPENCV_DIR/include/opencv2/opencv.hpp): error("找不到 OpenCV：请设置环境变量 OPENCV_DIR 或创建 local.pri（参考 local.pri.example），当前值：$$OPENCV_DIR")

    INCLUDEPATH += $$OPENCV_DIR/include
    LIBS += -L$$OPENCV_DIR/x64/vc16/lib
    QMAKE_CFLAGS += /utf-8
    QMAKE_CXXFLAGS += /utf-8

    CONFIG(debug, debug|release) {
        LIBS += -lopencv_world4120d
        OPENCV_WORLD_DLL = $$OPENCV_DIR/x64/vc16/bin/opencv_world4120d.dll
        OPENCV_DLL_TARGET_DIR = $$OUT_PWD/debug
    } else {
        LIBS += -lopencv_world4120
        OPENCV_WORLD_DLL = $$OPENCV_DIR/x64/vc16/bin/opencv_world4120.dll
        OPENCV_DLL_TARGET_DIR = $$OUT_PWD/release
    }

    OPENCV_FFMPEG_DLL = $$OPENCV_DIR/x64/vc16/bin/opencv_videoio_ffmpeg4120_64.dll
    LIBS += ole32.lib uuid.lib shell32.lib
    RC_ICONS = icon/cam.ico
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_path($$OPENCV_WORLD_DLL) $$shell_path($$OPENCV_DLL_TARGET_DIR) $$escape_expand(\\n\\t)
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_path($$OPENCV_FFMPEG_DLL) $$shell_path($$OPENCV_DLL_TARGET_DIR) $$escape_expand(\\n\\t)
}

win32-g++ {
    INCLUDEPATH += C:/OpenCV-MinGW-1/include

    LIBS += -LC:/OpenCV-MinGW-1/x64/mingw/lib
    LIBS += -lopencv_core348 \
            -lopencv_imgproc348 \
            -lopencv_highgui348 \
            -lopencv_imgcodecs348 \
            -lopencv_videoio348 \
            -lopencv_photo348
}

RESOURCES += \
    icon/icon.qrc \
    myimage.qrc \
    pic.qrc
QT += widgets


