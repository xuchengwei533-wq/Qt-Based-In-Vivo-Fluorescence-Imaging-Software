#include "video_source.h"
#include <QCamera>
#include <QMediaCaptureSession>
#include <QMutex>
#include <QPainter>
#include <QVideoFrame>
#include <QVideoSink>
#include <cmath>

namespace studio {

// The acquisition backend can outpace the GUI. Retain only the newest frame and
// its serial, so capture requests can distinguish pending previews from new data.
struct FrameMailbox {
    QMutex mutex;
    QVideoFrame latest;
    quint64 serial = 0;
};

namespace {
QImage calibrationChart(bool infrared)
{
    QImage chart(960, 720, QImage::Format_RGB32);
    chart.fill(QColor("#e9e9e7"));
    QPainter p(&chart);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QColor ink("#1a2028");
    p.setBrush(ink);
    const QPointF center(480, 315);
    for (int i = 0; i < 72; ++i)
        p.drawPie(QRectF(230, 65, 500, 500), i * 80, 40);
    p.setBrush(QColor("#efefed"));
    p.drawEllipse(center, 29, 29);
    p.setBrush(ink);
    p.drawEllipse(center, 13, 13);
    for (int side : {0,1}) {
        for (int band = 0; band < 6; ++band) {
            p.save();
            p.translate(side ? 849 : 111, 100 + band*85);
            if (band % 2) p.rotate(90);
            p.setBrush(ink);
            const int period = 16 - (band/2)*6;
            for (int n = -32; n < 32; n += period)
                p.drawRect(QRectF(n,-32,period/2.0,64));
            p.restore();
        }
    }
    const QColor colors[] = {"#b33e45", "#dc7343", "#e7b83e", "#9bba5a", "#4c9370",
                             "#56b6bd", "#3f80ab", "#3e50a4", "#725495", "#c55489",
                             "#e8c3a3", "#995d4c"};
    for (int i = 0; i < 12; ++i) {
        const int shade = qRound(i * 255 / 11.0);
        p.fillRect(60+i*70, 609, 70, 48, infrared ? QColor(shade,shade,shade) : colors[i]);
    }
    p.setPen(QPen(ink, 2));
    p.setBrush(Qt::NoBrush);
    for (const auto &point : {QPoint(34,34),QPoint(926,34),QPoint(34,686),QPoint(926,686)}) {
        p.drawEllipse(point, 11, 11);
        p.drawLine(point - QPoint(18,0), point + QPoint(18,0));
        p.drawLine(point - QPoint(0,18), point + QPoint(0,18));
    }
    p.end();
    return chart;
}
}

VideoSource::VideoSource(bool infrared, QObject *parent) : QObject(parent), infrared_(infrared)
{
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &VideoSource::consume);
}

VideoSource::~VideoSource()
{
    timer_.stop();
    if (camera_) camera_->stop();
}

QByteArray VideoSource::deviceId() const
{
    return camera_ ? camera_->cameraDevice().id() : QByteArray();
}

void VideoSource::start(const QCameraDevice &device)
{
    if (active()) return;
    if (device.isNull()) {
        emit error("未检测到相机，请连接后刷新设备");
        return;
    }
    simulated_ = false;
    mailbox_ = std::make_shared<FrameMailbox>();
    camera_ = std::make_unique<QCamera>(device);
    session_ = std::make_unique<QMediaCaptureSession>();
    sink_ = std::make_unique<QVideoSink>();
    // The connection owns the mailbox, not this widget or a borrowed QImage.
    connect(sink_.get(), &QVideoSink::videoFrameChanged, sink_.get(),
            [mailbox = mailbox_](const QVideoFrame &frame) {
        if (!frame.isValid()) return;
        QMutexLocker lock(&mailbox->mutex);
        mailbox->latest = frame;
        ++mailbox->serial;
    }, Qt::DirectConnection);
    connect(camera_.get(), &QCamera::errorOccurred, this,
            [this, channel = mailbox_](QCamera::Error, const QString &message) {
        if (channel == mailbox_) fail(message);
    }, Qt::QueuedConnection);
    session_->setCamera(camera_.get());
    session_->setVideoSink(sink_.get());
    const auto formats = device.videoFormats();
    QCameraFormat preferred;
    for (const auto &format : formats) {
        if (format.resolution() == QSize(1920, 1080)
            && (preferred.isNull() || preferred.maxFrameRate() < format.maxFrameRate()))
            preferred = format;
    }
    if (!preferred.isNull()) camera_->setCameraFormat(preferred);
    begin();
    camera_->start();
}

void VideoSource::startSimulation()
{
    if (active()) return;
    simulated_ = true;
    chart_ = calibrationChart(infrared_);
    begin();
    consume();
}

void VideoSource::begin()
{
    clock_.start();
    lastFrameMs_ = sampleStartMs_ = 0;
    frames_ = 0;
    consumed_ = 0;
    fps_ = 0;
    timer_.start(33);
    emit stateChanged();
}

void VideoSource::stop()
{
    if (!active()) return;
    timer_.stop();
    if (camera_) camera_->stop();
    session_.reset();
    sink_.reset();
    camera_.reset();
    mailbox_.reset();
    frame_ = {};
    chart_ = {};
    simulated_ = false;
    fps_ = 0;
    emit stateChanged();
}

quint64 VideoSource::published() const
{
    if (!mailbox_) return consumed_;
    QMutexLocker lock(&mailbox_->mutex);
    return mailbox_->serial;
}

void VideoSource::fail(const QString &reason)
{
    stop();
    emit error(reason);
}

void VideoSource::setStagePosition(double x, double y)
{
    stage_ = QPointF(x, y);
}

QImage VideoSource::simulationFrame()
{
    auto image = chart_.copy();
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const double t = clock_.elapsed() / 1000.0;
    const QPointF center(480 + 110 * std::sin(stage_.x()/12),
                         315 + 110 * std::sin(stage_.y()/12));
    p.setPen(QPen(infrared_ ? Qt::white : QColor("#007aff"), 4));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(center, 35 + 4*std::sin(t * 2), 35 + 4*std::sin(t * 2));
    p.fillRect(QRectF(60, 671, 840 * std::fmod(t / 10, 1.0), 4), QColor("#626873"));
    p.end();
    return infrared_ ? image.convertToFormat(QImage::Format_Grayscale8) : image;
}

void VideoSource::consume()
{
    const qint64 elapsed = clock_.elapsed();
    if (simulated_) {
        frame_ = simulationFrame();
        ++consumed_;
    } else {
        QVideoFrame video;
        {
            QMutexLocker lock(&mailbox_->mutex);
            if (mailbox_->serial > consumed_) {
                video = mailbox_->latest;
                consumed_ = mailbox_->serial;
            }
        }
        if (!video.isValid()) {
            if (elapsed - lastFrameMs_ > (frame_.isNull() ? 8000 : 3000))
                fail("未收到新图像，已停止采集");
            return;
        }
        QImage fresh = video.toImage();
        if (fresh.isNull()) {
            fail("无法解码相机画面");
            return;
        }
        if (infrared_) {
            // Keep the original centered 4:3 sensor area, excluding border padding.
            const int width = qMin(fresh.width(), fresh.height() * 4 / 3);
            const int height = qMin(fresh.height(), fresh.width() * 3 / 4);
            if (width != fresh.width() || height != fresh.height())
                fresh = fresh.copy((fresh.width() - width)/2, (fresh.height() - height)/2, width, height);
            fresh = fresh.convertToFormat(QImage::Format_Grayscale8);
        }
        frame_ = std::move(fresh);
    }
    lastFrameMs_ = elapsed;
    ++frames_;
    if (elapsed - sampleStartMs_ >= 1000) {
        fps_ = 1000.0 * frames_ / (elapsed - sampleStartMs_);
        sampleStartMs_ = elapsed;
        frames_ = 0;
    }
    emit frameReady(consumed_);
}
} // namespace studio
