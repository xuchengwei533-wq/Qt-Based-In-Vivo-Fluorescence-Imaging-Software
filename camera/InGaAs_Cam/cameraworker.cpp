#include "cameraworker.h"
#include <QDebug>
#include <QThread>

cv::Mat centerCropWithAspectRatio(const cv::Mat& input, double targetAspectRatio) {
    if (input.empty() || targetAspectRatio <= 0) return input;
    const int inputWidth = input.cols;
    const int inputHeight = input.rows;
    const double inputAspectRatio = (double)inputWidth / inputHeight;
    int cropWidth, cropHeight, x, y;
    if (inputAspectRatio > targetAspectRatio) {
        cropHeight = inputHeight;
        cropWidth = static_cast<int>(inputHeight * targetAspectRatio);
        x = (inputWidth - cropWidth) / 2;
        y = 0;
    } else {
        cropWidth = inputWidth;
        cropHeight = static_cast<int>(inputWidth / targetAspectRatio);
        x = 0;
        y = (inputHeight - cropHeight) / 2;
    }
    if (cropWidth > 0 && cropHeight > 0) return input(cv::Rect(x, y, cropWidth, cropHeight));
    return input;
}

CameraWorker::CameraWorker(int cameraIndex, bool isLeft, QObject *parent)
    : QObject(parent), m_cameraIndex(cameraIndex), m_isLeft(isLeft)
{
    m_running = false;
    m_falseColor = false;
}

CameraWorker::~CameraWorker()
{
    if(cap.isOpened()) {
        cap.release();
    }
    qDebug() << "CameraWorker destroyed for camera index:" << m_cameraIndex;
}

void CameraWorker::setRunning(bool running)
{
    if (!running) {
        m_stopRequested = true;
    }
    m_running = running;
}

void CameraWorker::setFalseColor(bool enabled)
{
    m_falseColor = enabled;
}

void CameraWorker::process()
{
    // 线程还没真正开始就被要求停止（例如启动瞬间双击了“停止”）。
    if (m_stopRequested) {
        emit finished();
        return;
    }

    if (cap.open(m_cameraIndex)) {
        cap.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
        cap.set(cv::CAP_PROP_FRAME_WIDTH, 1920);
        cap.set(cv::CAP_PROP_FRAME_HEIGHT, 1080);

        // open() 及其后的 set() 在部分驱动上要花数秒。若这段时间内用户点了“停止”，
        // 必须在这里退出并释放设备，否则会覆盖停止请求，相机一直开着。
        if (m_stopRequested) {
            cap.release();
            qDebug() << (m_isLeft ? "Left" : "Right") << "camera open cancelled by user";
            emit finished();
            return;
        }

        m_running = true;

        double w = cap.get(cv::CAP_PROP_FRAME_WIDTH);
        double h = cap.get(cv::CAP_PROP_FRAME_HEIGHT);
        qDebug() << (m_isLeft ? "Left" : "Right") << "camera thread started. Actual resolution:" << w << "x" << h;

        int failedReadCount = 0;
        const int maxFailedReadCount = 100;

        while(m_running) {
            cv::Mat frame;
            if (!cap.read(frame) || frame.empty()) {
                ++failedReadCount;
                if (failedReadCount >= maxFailedReadCount) {
                    emit error(QString("摄像头 %1 信号丢失，请检查连接").arg(m_cameraIndex));
                    m_running = false;
                    break;
                }
                QThread::msleep(10); // 如果读取失败，稍等一下
                continue;
            }
            failedReadCount = 0;

            cv::Mat processed_frame;
            cv::Mat gray_frame;
            if (m_isLeft) {
                const double targetAspectRatio = 600.0 / 450.0;
                cv::Mat cropped_frame = centerCropWithAspectRatio(frame, targetAspectRatio);
                processed_frame = processSingleFrame(cropped_frame, m_falseColor, &gray_frame);
            } else {
                processed_frame = processSingleFrame(frame, false, nullptr);
            }

            QImage qimg = matToQImage(processed_frame);
            // Keep only the latest preview frame and at most one queued notification.
            if (m_frames->publish(qimg)) {
                emit frameAvailable();
            }

            // 原始灰度单独走一路：它在伪彩之前取得，之后也不参与任何显示处理/滤波，
            // 亮度采样只认这一路，读数才对应传感器像素值。
            if (!gray_frame.empty()) {
                const QImage grayImage = matToQImage(gray_frame);
                if (m_grayFrames->publish(grayImage)) {
                    emit grayFrameAvailable();
                }
            }
        }

        cap.release();
        qDebug() << (m_isLeft ? "Left" : "Right") << "camera thread finished.";

    } else {
        emit error(QString("无法在线程中打开摄像头 %1").arg(m_cameraIndex));
    }
    emit finished();
}

QImage CameraWorker::matToQImage(const cv::Mat& mat)
{
    if (mat.empty()) return QImage();
    if (mat.type() == CV_8UC3) {
        // 直接使用mat.data，避免拷贝，因为我们立即创建QImage
        return QImage(mat.data, mat.cols, mat.rows, mat.step, QImage::Format_BGR888).copy();
    } else if (mat.type() == CV_8UC1) {
        return QImage(mat.data, mat.cols, mat.rows, mat.step, QImage::Format_Grayscale8).copy();
    }
    return QImage();
}

cv::Mat CameraWorker::processSingleFrame(const cv::Mat& inputFrame, bool applyFalseColor,
                                        cv::Mat *grayOut)
{
    // 这个函数只处理伪彩，裁剪在 process() 中完成。
    // 无论是否伪彩，都先算一份 8 位灰度：伪彩用它做查表，亮度采样也用它。
    cv::Mat gray_frame;
    if (inputFrame.channels() == 3) {
        cv::cvtColor(inputFrame, gray_frame, cv::COLOR_BGR2GRAY);
    } else if (inputFrame.channels() == 1) {
        gray_frame = inputFrame;
    }

    if (grayOut && !gray_frame.empty()) {
        *grayOut = gray_frame; // 浅拷贝，共享数据；调用方只读
    }

    if (applyFalseColor && !gray_frame.empty()) {
        cv::Mat colorMapped;
        cv::applyColorMap(gray_frame, colorMapped, cv::COLORMAP_JET);
        return colorMapped;
    }
    return inputFrame;
}
