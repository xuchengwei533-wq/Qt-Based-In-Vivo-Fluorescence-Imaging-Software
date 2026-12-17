#ifndef CAMERAWORKER_H
#define CAMERAWORKER_H

#include <QObject>
#include <QImage>
#include <QMutex>
#include <atomic>
#include <memory>
#include "latestframebuffer.h"
#include <opencv2/opencv.hpp>

// 辅助函数声明，因为它在worker和mainwindow中都可能用到
cv::Mat centerCropWithAspectRatio(const cv::Mat& input, double targetAspectRatio);

class CameraWorker : public QObject
{
    Q_OBJECT
public:
    explicit CameraWorker(int cameraIndex, bool isLeft, QObject *parent = nullptr);
    ~CameraWorker();

    void setRunning(bool running);
    void setFalseColor(bool enabled);
    std::shared_ptr<LatestFrameBuffer> frameBuffer() const { return m_frames; }
    // 与 frameBuffer() 同步产出的“原始灰度帧”，不经过伪彩/显示处理，供亮度采样使用。
    std::shared_ptr<LatestFrameBuffer> grayFrameBuffer() const { return m_grayFrames; }

public slots:
    void process(); // 主要的工作循环

signals:
    void frameAvailable();
    void grayFrameAvailable();
    void finished();
    void error(const QString &err);

private:
    cv::VideoCapture cap;
    std::atomic_bool m_running;
    // 打开相机可能要数秒（MSMF 每次 set 都会重新协商），期间用户可能已经点了“停止”。
    // 用这个标志把那次停止请求记住，避免打开完成后又把它覆盖成“运行中”。
    std::atomic_bool m_stopRequested{false};
    int m_cameraIndex;
    bool m_isLeft; // 标识是左侧还是右侧摄像头
    std::atomic_bool m_falseColor;
    std::shared_ptr<LatestFrameBuffer> m_frames = std::make_shared<LatestFrameBuffer>();
    std::shared_ptr<LatestFrameBuffer> m_grayFrames = std::make_shared<LatestFrameBuffer>();

    QImage matToQImage(const cv::Mat& mat);
    // grayOut 非空时，额外输出一路 8 位灰度（伪彩之前），供亮度采样使用。
    cv::Mat processSingleFrame(const cv::Mat& inputFrame, bool applyFalseColor,
                               cv::Mat *grayOut = nullptr);
};

#endif // CAMERAWORKER_H
