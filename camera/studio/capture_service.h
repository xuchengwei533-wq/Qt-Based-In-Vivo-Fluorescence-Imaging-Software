#pragma once

#include "interfaces/capture.h"
#include "video_source.h"
#include <QFutureWatcher>
#include <QMediaCaptureSession>
#include <QMediaRecorder>
#include <QVideoFrameInput>
#include <array>
#include <atomic>

namespace studio {

struct PhotoResult {
    QStringList paths;
    QString error;
};

class CaptureService final : public QObject {
    Q_OBJECT
public:
    explicit CaptureService(QObject *parent = nullptr);
    ~CaptureService() override;
    VideoSource &source(int channel) { return channel == 0 ? infrared_ : visible_; }
    bool available(Capture channels) const;
    void capture(quint64 ticket, Capture channels, const QString &folder);
    void cancel(quint64 ticket);
    bool capturing() const { return pending_ != Capture::None; }
    bool recording() const { return recordingChannel_ >= 0; }
    int recordingChannel() const { return recordingChannel_; }
    void startRecording(int channel, const QString &folder, bool avi);
    void stopRecording();
    void shutdown();

signals:
    void captureFinished(quint64 ticket, QStringList paths, QString error);
    void recordingChanged(bool active);
    void videoReady(QString path);
    void message(QString text);

private:
    void acceptFrame(int channel, quint64 serial);
    void complete(PhotoResult result);
    void channelStopped(int channel);
    void pumpRecorder();
    void finishRecording(const QString &error);
    VideoSource infrared_{true};
    VideoSource visible_{false};
    Capture pending_ = Capture::None;
    std::array<quint64, 2> after_{};
    std::array<QImage, 2> frames_;
    quint64 ticket_ = 0;
    QString photoFolder_;
    QTimer timeout_;
    QFutureWatcher<PhotoResult> writer_;
    std::shared_ptr<std::atomic_bool> cancelled_;

    QMediaCaptureSession session_;
    QMediaRecorder recorder_;
    QVideoFrameInput input_;
    QElapsedTimer elapsed_;
    QTimer recordingClock_;
    int recordingChannel_ = -1;
    qint64 sentFrames_ = 0;
    QString path_;
    bool finishing_ = false;
};
} // namespace studio
