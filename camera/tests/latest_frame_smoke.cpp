#include "../InGaAs_Cam/latestframebuffer.h"
#include <QCoreApplication>
#include <QDebug>
#include <QThread>
#include <atomic>
#include <thread>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    LatestFrameBuffer buffer;
    QImage frame(64, 64, QImage::Format_RGB32);
    for (int i = 0; i < 100000; ++i) {
        frame.fill(qRgb(i % 256, 0, 0));
        if (buffer.publish(frame) != (i == 0)) return 1;
    }
    if (qRed(buffer.take().pixel(0, 0)) != 99999 % 256) return 2;
    if (!buffer.take().isNull()) return 3;
    std::atomic_bool done(false);
    std::atomic_int pending(0), maximum(0);
    std::thread producer([&]() {
        for (int i = 0; i < 100000; ++i) {
            if (buffer.publish(frame)) {
                const int count = ++pending;
                if (count > maximum.load()) maximum = count;
            }
        }
        done = true;
    });
    int consumed = 0;
    while (!done || pending > 0) {
        if (pending > 0) {
            --pending;
            if (buffer.take().isNull()) return 4;
            ++consumed;
            QThread::msleep(1);
        } else {
            QThread::yieldCurrentThread();
        }
    }
    producer.join();
    if (maximum != 1 || consumed == 0) return 5;
    qInfo() << "PASS: latest frame retained; 200000 publishes; max pending notifications:" << maximum.load();
    return 0;
}
