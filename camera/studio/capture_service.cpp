#include "capture_service.h"
#include <QtConcurrentRun>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMediaFormat>
#include <QSaveFile>
#include <QUuid>
#include <QVideoFrame>
#include <QUrl>

namespace studio {
namespace {
QString recordingName(bool simulated)
{
    const auto timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    const auto suffix = QUuid::createUuid().toString(QUuid::Id128).left(8);
    return (simulated ? "DEMO_" : "") + timestamp + "_" + suffix;
}

PhotoResult savePhotos(const QString &folder, std::array<QImage, 2> frames, bool simulated,
                       const std::shared_ptr<std::atomic_bool> &cancelled)
{
    if (!QDir().mkpath(folder)) return {{}, "无法创建图像目录：" + folder};
    const QString base = QDir(folder).filePath(recordingName(simulated));
    PhotoResult result;
    for (int channel = 0; channel < 2; ++channel) {
        if (frames[channel].isNull()) continue;
        const QString path = base + (channel ? "_VIS.png" : "_IR.png");
        QSaveFile file(path);
        if (cancelled->load()) break;
        if (!file.open(QIODevice::WriteOnly) || !frames[channel].save(&file, "PNG") || !file.commit()) {
            result.error = "图像保存失败：" + path + " · " + file.errorString();
            break;
        }
        result.paths << path;
    }
    if (cancelled->load()) result.error = "本次拍照已取消";
    if (!result.error.isEmpty()) {
        for (const auto &path : result.paths)
            if (!QFile::remove(path)) result.error += "，请检查残留文件 " + path;
        result.paths.clear();
    }
    return result;
}
}

CaptureService::CaptureService(QObject *parent) : QObject(parent)
{
    for (int channel : {0, 1}) {
        auto &video = source(channel);
        connect(&video, &VideoSource::frameReady, this,
                [this, channel](quint64 serial) { acceptFrame(channel, serial); });
        connect(&video, &VideoSource::stateChanged, this, [this, channel] {
            if (!source(channel).active()) channelStopped(channel);
        });
    }
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this, [this] { complete({{}, "等待相机新帧超时"}); });
    connect(&writer_, &QFutureWatcher<PhotoResult>::finished, this, [this] {
        auto result = writer_.result();
        if (cancelled_ && cancelled_->load() && result.error.isEmpty()) {
            for (const auto &path : result.paths) QFile::remove(path);
            result = {{}, "本次拍照已取消"};
        }
        complete(std::move(result));
    });

    session_.setVideoFrameInput(&input_);
    session_.setRecorder(&recorder_);
    recordingClock_.setTimerType(Qt::PreciseTimer);
    connect(&recordingClock_, &QTimer::timeout, this, &CaptureService::pumpRecorder);
    connect(&recorder_, &QMediaRecorder::errorOccurred, this,
            [this](QMediaRecorder::Error, const QString &error) { finishRecording(error); });
    connect(&recorder_, &QMediaRecorder::recorderStateChanged, this,
            [this](QMediaRecorder::RecorderState state) {
        if (state == QMediaRecorder::StoppedState && recording())
            finishRecording(recorder_.error() == QMediaRecorder::NoError ? QString() : recorder_.errorString());
    });
}

CaptureService::~CaptureService()
{
    shutdown();
    writer_.waitForFinished();
}

bool CaptureService::available(Capture mode) const
{
    return mode >= Capture::None && mode <= Capture::Both
        && (!includesChannel(mode, 0) || infrared_.ready())
        && (!includesChannel(mode, 1) || visible_.ready());
}

void CaptureService::capture(quint64 ticket, Capture channels, const QString &folder)
{
    if (capturing() || !available(channels) || channels == Capture::None || folder.isEmpty()) {
        emit captureFinished(ticket, {}, capturing() ? "上一张图像仍在保存" : "请先打开所选通道并设置保存目录");
        return;
    }
    pending_ = channels;
    ticket_ = ticket;
    photoFolder_ = QDir(folder).filePath("Image");
    after_ = {infrared_.published(), visible_.published()};
    frames_ = {};
    timeout_.start(5000);
}

void CaptureService::acceptFrame(int channel, quint64 serial)
{
    if (!includesChannel(pending_, channel) || cancelled_ || serial <= after_[channel]
        || !frames_[channel].isNull()) return;
    frames_[channel] = source(channel).frame();
    for (int i : {0, 1})
        if (includesChannel(pending_, i) && frames_[i].isNull()) return;
    timeout_.stop();
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    writer_.setFuture(QtConcurrent::run(savePhotos, photoFolder_, frames_,
                                        source(channel).simulated(), cancelled_));
}

void CaptureService::complete(PhotoResult result)
{
    if (!capturing()) return;
    timeout_.stop();
    pending_ = Capture::None;
    cancelled_.reset();
    frames_ = {};
    emit captureFinished(ticket_, result.paths, result.error);
}

void CaptureService::cancel(quint64 ticket)
{
    if (ticket != ticket_ || !capturing()) return;
    if (cancelled_) cancelled_->store(true);
    else complete({{}, "本次拍照已取消"});
}

void CaptureService::channelStopped(int channel)
{
    if (includesChannel(pending_, channel) && !cancelled_) complete({{}, "采集通道已关闭"});
    if (recordingChannel_ == channel) stopRecording();
}

void CaptureService::startRecording(int channel, const QString &folder, bool avi)
{
    if (recording() || (channel != 0 && channel != 1) || !source(channel).ready()) {
        emit message("请先打开录像通道并等待图像");
        return;
    }
    const QString directory = QDir(folder).filePath("Videos");
    if (folder.isEmpty() || !QDir().mkpath(directory)) {
        emit message("无法创建录像目录");
        return;
    }
    QMediaFormat format(avi ? QMediaFormat::AVI : QMediaFormat::MPEG4);
    format.setVideoCodec(avi ? QMediaFormat::VideoCodec::MotionJPEG : QMediaFormat::VideoCodec::MPEG4);
    if (!format.isSupported(QMediaFormat::Encode)) {
        emit message("当前多媒体后端不支持所选格式，请切换录像格式");
        return;
    }
    path_ = QDir(directory).filePath(recordingName(source(channel).simulated())
            + (channel == 0 ? "_IR" : "_VIS") + (avi ? ".avi" : ".mp4"));
    recorder_.setMediaFormat(format);
    recorder_.setVideoFrameRate(30);
    recorder_.setVideoResolution(source(channel).frame().size());
    recorder_.setQuality(QMediaRecorder::HighQuality);
    recorder_.setOutputLocation(QUrl::fromLocalFile(path_));
    recordingChannel_ = channel;
    finishing_ = false;
    sentFrames_ = 0;
    elapsed_.start();
    recorder_.record();
    if (!recording()) return;
    recordingClock_.start(16);
    emit recordingChanged(true);
}

void CaptureService::pumpRecorder()
{
    if (!recording() || finishing_) return;
    if (sentFrames_ == 0 && elapsed_.elapsed() > 5000) {
        finishRecording("录像编码器启动超时");
        recorder_.stop();
        return;
    }
    // Timestamp frames on the wall clock. Drop excess work instead of accumulating
    // an unbounded backlog if the encoder cannot sustain the preview rate.
    const qint64 index = elapsed_.elapsed() * 30 / 1000;
    if (index < sentFrames_) return;
    QVideoFrame frame(source(recordingChannel_).frame());
    frame.setStartTime(index * 1000000 / 30);
    frame.setEndTime((index + 1) * 1000000 / 30);
    if (input_.sendVideoFrame(frame)) sentFrames_ = index + 1;
}

void CaptureService::stopRecording()
{
    if (!recording() || finishing_) return;
    recordingClock_.stop();
    finishing_ = true;
    recorder_.stop();
    if (recorder_.recorderState() == QMediaRecorder::StoppedState && recording())
        finishRecording(recorder_.errorString());
}

void CaptureService::finishRecording(const QString &error)
{
    if (!recording()) return;
    recordingClock_.stop();
    recordingChannel_ = -1;
    finishing_ = false;
    if (error.isEmpty() && sentFrames_ && QFileInfo(path_).size() > 0) {
        emit videoReady(path_);
    } else {
        emit message("录像失败：" + (error.isEmpty() ? "未生成有效视频" : error));
    }
    emit recordingChanged(false);
}

void CaptureService::shutdown()
{
    if (capturing()) cancel(ticket_);
    stopRecording();
    infrared_.stop();
    visible_.stop();
}
} // namespace studio
