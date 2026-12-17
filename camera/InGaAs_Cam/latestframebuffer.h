#ifndef LATESTFRAMEBUFFER_H
#define LATESTFRAMEBUFFER_H

#include <QImage>
#include <QMutex>
#include <QMutexLocker>

// Shared lifetime lets queued UI notifications outlive the camera worker safely.
class LatestFrameBuffer
{
public:
    bool publish(const QImage &frame)
    {
        QMutexLocker lock(&mutex);
        latest = frame;
        if (pending) return false;
        pending = true;
        return true;
    }

    QImage take()
    {
        QMutexLocker lock(&mutex);
        QImage frame;
        frame.swap(latest);
        pending = false;
        return frame;
    }

private:
    QMutex mutex;
    QImage latest;
    bool pending = false;
};

#endif
