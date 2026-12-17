#include "videowriterworker.h"

#include <QCoreApplication>
#include <QColor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QImage>

#include <opencv2/videoio.hpp>

#include <cmath>

namespace {
constexpr double kFps = 30.0;

bool verifyDuration(const QString &label, const QString &filePath, int fourcc,
                    int frameCount, double expectedSeconds)
{
    QFile::remove(filePath);
    bool writerFailed = false;
    VideoWriterWorker writer(filePath, 64, 48, kFps, fourcc);
    QObject::connect(&writer, &VideoWriterWorker::error, [&writerFailed](const QString &error) {
        writerFailed = true;
        qCritical() << error;
    });

    writer.init();
    QImage frame(64, 48, QImage::Format_RGB888);
    frame.fill(QColor(40, 120, 200));
    writer.writeFrames(frame, frameCount);
    writer.stop();
    if (writerFailed) {
        return false;
    }

    cv::VideoCapture capture(filePath.toStdString());
    if (!capture.isOpened()) {
        qCritical() << "Could not reopen" << filePath;
        return false;
    }
    const double fps = capture.get(cv::CAP_PROP_FPS);
    const double frames = capture.get(cv::CAP_PROP_FRAME_COUNT);
    const double durationSeconds = fps > 0.0 ? frames / fps : 0.0;
    qInfo().nospace() << label << ": " << frameCount << " frames, fps=" << fps
                      << ", duration=" << durationSeconds << " s";
    capture.release();
    QFile::remove(filePath);
    return std::abs(durationSeconds - expectedSeconds) < 0.001;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    const QString tempDirectory = QDir::tempPath();
    const int aviCodec = cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
    const int mp4Codec = cv::VideoWriter::fourcc('m', 'p', '4', 'v');
    const bool aviOneSecond = verifyDuration(
        "AVI/MJPG", QDir(tempDirectory).filePath("ingaas_duration_1s.avi"),
        aviCodec, 30, 1.0);
    const bool aviTenSeconds = verifyDuration(
        "AVI/MJPG", QDir(tempDirectory).filePath("ingaas_duration_10s.avi"),
        aviCodec, 300, 10.0);
    const bool mp4OneSecond = verifyDuration(
        "MP4/mp4v", QDir(tempDirectory).filePath("ingaas_duration_1s.mp4"),
        mp4Codec, 30, 1.0);
    const bool mp4TenSeconds = verifyDuration(
        "MP4/mp4v", QDir(tempDirectory).filePath("ingaas_duration_10s.mp4"),
        mp4Codec, 300, 10.0);
    return aviOneSecond && aviTenSeconds && mp4OneSecond && mp4TenSeconds ? 0 : 1;
}
