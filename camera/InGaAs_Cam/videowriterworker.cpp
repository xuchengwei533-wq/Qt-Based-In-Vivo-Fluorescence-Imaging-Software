// videowriterworker.cpp
#include "videowriterworker.h"
#include <QDebug>

VideoWriterWorker::VideoWriterWorker(const QString &videoPath, int width, int height, double fps, int fourcc, QObject *parent)
    : QObject(parent)
    , videoPath(videoPath)
    , frameWidth(width)
    , frameHeight(height)
    , fps(fps)
    , fourcc(fourcc)
    , running(true)
{
}

VideoWriterWorker::~VideoWriterWorker()
{
    if (videoWriter.isOpened()) {
        videoWriter.release();
    }
}

void VideoWriterWorker::init()
{
    videoWriter.open(videoPath.toStdString(), fourcc, fps,
                     cv::Size(frameWidth, frameHeight), true);

    if (!videoWriter.isOpened()) {
        emit error("无法创建视频文件！");
        emit finished();
    }
}

void VideoWriterWorker::writeFrame(const QImage &frame)
{
    writeFrames(frame, 1);
}

void VideoWriterWorker::writeFrames(const QImage &frame, int count)
{
    QMutexLocker locker(&mutex);
    if (!running || !videoWriter.isOpened() || frame.isNull() || count <= 0) {
        return;
    }

    // 将QImage转换为cv::Mat
    QImage rgbFrame = frame.convertToFormat(QImage::Format_RGB888);
    cv::Mat mat(rgbFrame.height(), rgbFrame.width(), CV_8UC3,
                const_cast<uchar*>(rgbFrame.bits()),
                static_cast<size_t>(rgbFrame.bytesPerLine()));

    // OpenCV使用BGR格式，需要转换
    cv::Mat bgrMat;
    cv::cvtColor(mat, bgrMat, cv::COLOR_RGB2BGR);

    for (int index = 0; index < count; ++index) {
        videoWriter.write(bgrMat);
    }
}

void VideoWriterWorker::stop()
{
    QMutexLocker locker(&mutex);
    running = false;
    if (videoWriter.isOpened()) {
        videoWriter.release();
    }
    emit finished();
}
