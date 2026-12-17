// videowriterworker.h
#ifndef VIDEOWRITERWORKER_H
#define VIDEOWRITERWORKER_H

#include <QObject>
#include <QImage>
#include <QMutex>
#include <opencv2/opencv.hpp>

class VideoWriterWorker : public QObject
{
    Q_OBJECT
public:
    explicit VideoWriterWorker(const QString &videoPath, int width, int height, double fps, int fourcc, QObject *parent = nullptr);
    ~VideoWriterWorker();

public slots:
    void init();
    void writeFrame(const QImage &frame);
    void writeFrames(const QImage &frame, int count);
    void stop();

signals:
    void finished();
    void error(const QString &err);

private:
    cv::VideoWriter videoWriter;
    QString videoPath;
    int frameWidth;
    int frameHeight;
    double fps;
    int fourcc;
    bool running;
    QMutex mutex;
};

#endif // VIDEOWRITERWORKER_H
