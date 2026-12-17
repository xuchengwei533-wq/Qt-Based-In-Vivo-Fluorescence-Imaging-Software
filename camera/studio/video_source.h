#pragma once

#include <QCameraDevice>
#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <memory>

class QCamera;
class QMediaCaptureSession;
class QVideoSink;

namespace studio {

struct FrameMailbox;

class VideoSource final : public QObject {
    Q_OBJECT
public:
    explicit VideoSource(bool infrared, QObject *parent = nullptr);
    ~VideoSource() override;
    bool active() const { return timer_.isActive(); }
    bool ready() const { return active() && !frame_.isNull(); }
    bool simulated() const { return simulated_; }
    QByteArray deviceId() const;
    void start(const QCameraDevice &device);
    void startSimulation();
    void stop();
    const QImage &frame() const { return frame_; }
    quint64 published() const;
    double fps() const { return fps_; }
    void setStagePosition(double x, double y);

signals:
    void frameReady(quint64 serial);
    void stateChanged();
    void error(QString text);

private:
    void begin();
    void consume();
    void fail(const QString &reason);
    QImage simulationFrame();
    const bool infrared_;
    bool simulated_ = false;
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 lastFrameMs_ = 0, sampleStartMs_ = 0;
    quint64 consumed_ = 0;
    int frames_ = 0;
    double fps_ = 0;
    QImage frame_;
    QImage chart_;
    QPointF stage_;
    std::shared_ptr<FrameMailbox> mailbox_;
    std::unique_ptr<QCamera> camera_;
    std::unique_ptr<QVideoSink> sink_;
    std::unique_ptr<QMediaCaptureSession> session_;
};
} // namespace studio
