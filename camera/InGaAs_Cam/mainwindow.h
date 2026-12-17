// mainwindow.h
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QCameraInfo>
#include <QThread>
#include <QTimer>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <opencv2/opencv.hpp>
#include "cameraworker.h"
#include "imageprocessing.h"
#include "previewmarker.h"
#include "videowriterworker.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MediaViewerDialog;
class FullScreenPreviewDialog;
class QAction;
class QMenu;
class QToolButton;
class QTranslator;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void on_startButton_left_clicked();
    void on_stopButton_left_clicked();
    void on_startButton_right_clicked();
    void on_stopButton_right_clicked();
    void on_color_switch_clicked();
    void on_Capture_clicked();
    void on_pushButtonRecordVideoStart_clicked();
    void on_pushButtonRecordVideoEnd_clicked();
    void updateDevices();
    void on_pushButton_BlindDetection_clicked();
    void on_pushButton_BlindElementCorrection_clicked();
    void ValueChanged(int val);
    void on_wrtConfigBt_clicked();
    void on_openCOMBt_clicked();
    void readSerialData();
    void on_openTEC_clicked();
    void on_closeTEC_clicked();
    void on_showFullScreenImage_clicked();
    void on_pushButton_clicked();
    void on_startDataTransBt_clicked();
    void on_endDataTransBt_clicked();
    void applyExposureText();
    void finalizeExposureText();
    void chooseSaveRootDirectory();

    void updateLeftFrame(const QImage &frame);
    void updateRightFrame(const QImage &frame);
    void handleCameraError(const QString &error);
    void handleSerialError(QSerialPort::SerialPortError error);

private:
    Ui::MainWindow *ui;
    QSerialPort *serialPort;
    bool CompensatedSwitch;
    bool FalseColorSwitch_left;
    bool isBlinkVisible;

    // 相机线程状态。用它取代"指针是否为空"来判断相机在干什么：
    // 指针在停止时立刻置空会掩盖"线程其实还在跑"，这正是之前偶发崩溃的根源。
    enum class CameraState { Idle, Starting, Running, Stopping };

    QThread *thread_left;
    QPointer<CameraWorker> worker_left;   // QPointer：worker 在相机线程里自删后自动变空
    QThread *thread_right;
    QPointer<CameraWorker> worker_right;
    CameraState cameraStateLeft = CameraState::Idle;
    CameraState cameraStateRight = CameraState::Idle;
    // 关窗口时如果相机还没停：先忽略这次关闭、请求停止，等线程真正退出后再关。
    bool closingAfterCameraStop = false;
    QElapsedTimer closeWaitTimer;

    QTimer *recordBlinkTimer;
    cv::Mat mask;

    QStringList currentSerialPorts;
    QStringList currentCameraDevices;
    QMap<QString, QString> cameraNameToDeviceMap;

    void detectDeadPixels(const cv::Mat &frame, cv::Mat &mask, double threshold);
    void createDesktopShortcutIfMissing();
    void initializeToolbar();
    void ensureMediaViewer();
    void openImageViewer();
    void openVideoViewer();
    void saveToolbarImage();
    void activateProcessingMode(DisplayProcessingMode mode);
    // 选择"去噪点"使用的算法；返回 false 表示用户取消
    bool chooseDenoiseAlgorithm();
    void refreshLeftPreview();
    void displayLeftPreview(const QImage &frame);
    void displayPreview(bool isLeft, const QImage &frame);
    void updateOverlayFor(bool isLeft);
    // 画面适配方式（原画/裁切/拉伸）
    void setupFitButtons();
    void applyFitMode(FitMode mode);
    void updateFitMenuChecks();
    void repositionFitButtons();
    void beginSelection(bool isLeft, const QPoint &labelPos);
    void updateSelectionDrag(bool isLeft, const QPoint &labelPos);
    void endSelection(bool isLeft, const QPoint &labelPos);
    void clearMarker(bool isLeft);
    void resetMarker(bool isLeft);
    QString selectionValueText(bool isLeft) const;
    // 亮度采样用的帧：左侧优先用原始灰度（伪彩/滤波之前），没有时退回当前帧。
    const QImage &leftMeasurementFrame() const;
    void startCamera(bool isLeft);
    void stopCamera(bool isLeft);
    void onCameraWorkerFinished(bool isLeft);
    void shutdownCamera(bool isLeft);
    void updateCameraUi(bool isLeft);
    void setCameraState(bool isLeft, CameraState state);
    void waitForCamerasThenClose();
    void toggleLanguage();
    void applyLanguage(bool useEnglish);
    void retranslateDynamicUi();
    void checkTemperatureFreshness();
    void showAboutDialog();
    void initializeStorageControls();
    bool ensureStorageDirectories();
    QString imageDirectory() const;
    QString videoDirectory() const;
    void updateSavePathButton();
    QString defaultSaveRootDirectory() const;
    QString formatExposureMilliseconds(int rawValue) const;
    int exposureMillisecondsToRaw(const QString &text, bool *ok) const;
    void setExposureRawValue(int rawValue, bool sendCommand);
    bool sendExposureCommand(int rawValue);
    bool writeSerialCommand(const QByteArray &data, const QString &actionName, bool showPopup);
    void showStatusMessage(const QString &message, int timeoutMs = 3000);
    void setTecControlsTemporarilyDisabled();

    // 每路预览各自的选择（图像像素坐标，与控件尺寸无关）
    Selection selectionLeft;
    Selection selectionRight;
    // 按下但还没抬起时的拖拽状态，用来区分"单击"和"拖拽框选"
    struct DragState {
        bool pressed = false;
        bool moved = false;
        QPoint pressLabelPos;
        QPointF start;
        QPointF current;
    };
    DragState dragLeft;
    DragState dragRight;
    PreviewOverlay *overlayLeft = nullptr;
    PreviewOverlay *overlayRight = nullptr;

    // 画面适配方式：原画（可能留黑边）/ 裁切（铺满并裁掉超出部分）/ 拉伸（铺满但变形）
    FitMode fitMode = FitMode::Original;
    QToolButton *fitButtonLeft = nullptr;
    QToolButton *fitButtonRight = nullptr;
    QMenu *fitMenuLeft = nullptr;
    QMenu *fitMenuRight = nullptr;
    QAction *fitActionOriginal = nullptr;
    QAction *fitActionCrop = nullptr;
    QAction *fitActionStretch = nullptr;

    // 视频录制相关
    bool isRecording;
    QString currentVideoPath;
    QString pendingVideoSavePath;
    QImage lastLeftFrame;  // 保存最后一帧用于录制
    QImage lastRightFrame; // 右侧原始帧，用于该路标记的亮度采样
    QImage lastLeftGrayFrame; // 左侧原始灰度帧（伪彩/滤波之前），亮度采样用
    QImage lastDisplayedLeftFrame;

    // 视频写入线程相关
    QThread *videoWriterThread;
    VideoWriterWorker *videoWriterWorker;
    void startVideoWriterThread(const QString &videoPath, int width, int height, double fps, int fourcc);
    void stopVideoWriterThread();
    void enqueueRecordingFrames(int targetFrameCount);

    // 视频格式选择
    QComboBox *comboBoxVideoFormat;
    QPushButton *selectSavePathButton;
    QLineEdit *exposureSecondsEdit;
    QString saveRootDir;
    QByteArray serialRxBuffer;
    // 温度显示的新鲜度：解析成功后记录时刻，超过阈值就显示"温度未更新"，
    // 避免串口不再上报后界面一直挂着旧值。
    QTimer *temperatureWatchdog = nullptr;
    QElapsedTimer temperatureLastUpdate;
    bool temperatureValid = false;
    bool updatingExposureUi;

    MediaViewerDialog *mediaViewer;
    FullScreenPreviewDialog *fullScreenPreview;
    // 全屏当前显示的是哪一路：true=左侧 InGaAs，false=右侧可见光
    bool fullScreenShowsLeft = true;
    QTranslator *appTranslator;
    DisplayProcessingMode displayProcessingMode;
    double gammaValue;
    DenoiseAlgorithm denoiseAlgorithm = DenoiseAlgorithm::Median3;
    QAction *denoiseAction = nullptr;
    bool englishUi;

    // 录制时长显示
    QElapsedTimer recordElapsedTimer;
    QTimer *recordDurationTimer;
    QTimer *recordFrameTimer;
    int recordedFrameCount;
};

#endif // MAINWINDOW_H
