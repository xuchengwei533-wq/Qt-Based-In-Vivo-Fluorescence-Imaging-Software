// mainwindow.cpp - 完整版本
#include "mainwindow.h"
#include "mediaviewerdialog.h"
#include "fullscreenpreviewdialog.h"
#include "ui_mainwindow.h"
#include <QAction>
#include <QMenu>
#include <QToolButton>
#include <QCloseEvent>
#include <QMessageBox>
#include <QDateTime>
#include <QDir>
#include <QCoreApplication>
#include <opencv2/photo.hpp>
#include <QtConcurrent>
#include <QFileDialog>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QDoubleValidator>
#include <QInputDialog>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QFontMetrics>
#include <QProxyStyle>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QStyle>
#include <QStatusBar>
#include <QFileInfo>
#include <QDebug>
#include <QRegularExpression>
#include <QStyleHintReturn>
#include <QStyleOption>
#include <QTranslator>
#include <QtMath>
#include <QPointer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace {
constexpr double kExposureRawPerMillisecond = 20000.0;
constexpr int kTecButtonDisableMs = 1000;
constexpr double kVideoOutputFps = 30.0;
// 关闭窗口时等待相机线程的时间上限；超时后强制 terminate，避免程序关不掉。
constexpr int kCameraThreadShutdownWaitMs = 5000;
// 鼠标移动超过这个距离才算"拖拽框选"，否则按单击处理（防止手抖产生极小选区）。
constexpr int kDragThresholdPx = 4;
// 温度超过这么久没有新数据，就显示"温度未更新"。
constexpr int kTemperatureStaleMs = 3000;

class AbsoluteClickSliderStyle final : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;

    int styleHint(StyleHint hint,
                  const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr,
                  QStyleHintReturn *returnData = nullptr) const override
    {
        if (hint == QStyle::SH_Slider_AbsoluteSetButtons) {
            return Qt::LeftButton;
        }
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
};

// 工具箱现在装在滚动区域里，滚轮落在下拉框/滑条上时 QComboBox、QSlider 会自己吃掉
// 事件去改值（曝光滑条改值会立刻发串口指令），所以把这些控件的滚轮统一转交给滚动区。
class ToolboxWheelGuard final : public QObject
{
public:
    explicit ToolboxWheelGuard(QScrollArea *scrollArea, QObject *parent = nullptr)
        : QObject(parent), m_scrollArea(scrollArea) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Wheel && m_scrollArea) {
            QCoreApplication::sendEvent(m_scrollArea->viewport(), event);
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QScrollArea *m_scrollArea;
};
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , serialPort(new QSerialPort(this))
    , CompensatedSwitch(false)
    , FalseColorSwitch_left(false)
    , isBlinkVisible(false)
    , thread_left(nullptr)
    , worker_left(nullptr)
    , thread_right(nullptr)
    , worker_right(nullptr)
    , recordBlinkTimer(nullptr)
    , isRecording(false)
    , videoWriterThread(nullptr)
    , videoWriterWorker(nullptr)
    , comboBoxVideoFormat(nullptr)
    , selectSavePathButton(nullptr)
    , exposureSecondsEdit(nullptr)
    , updatingExposureUi(false)
    , mediaViewer(nullptr)
    , fullScreenPreview(nullptr)
    , appTranslator(new QTranslator(this))
    , displayProcessingMode(DisplayProcessingMode::None)
    , gammaValue(0.7)
    , englishUi(false)
    , recordDurationTimer(nullptr)
    , recordFrameTimer(nullptr)
    , recordedFrameCount(0)
{
    ui->setupUi(this);
    this->showMaximized();
    this->setWindowTitle(tr("制冷型InGaAs活体荧光成像仪-CRIS-FL-100"));
    createDesktopShortcutIfMissing();

    ui->videoLabel_left->setAlignment(Qt::AlignCenter);
    ui->videoLabel_right->setAlignment(Qt::AlignCenter);
    ui->videoLabel_left->setScaledContents(false);
    ui->videoLabel_right->setScaledContents(false);

    // 设置label的尺寸策略，允许随窗口大小自由调整
    ui->videoLabel_left->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->videoLabel_right->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // 设置最小尺寸，防止控件变得太小
    ui->videoLabel_left->setMinimumSize(320, 240);
    ui->videoLabel_right->setMinimumSize(320, 240);

    // 预览画面上的鼠标交互：左键标记亮度，右键清除；左右两路各自独立。
    // 操作提示不用 tooltip（会跟随鼠标、滞留），改为进入画面时在右下角显示。
    overlayLeft = new PreviewOverlay(ui->videoLabel_left);
    overlayLeft->setGeometry(ui->videoLabel_left->rect());
    overlayLeft->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    overlayLeft->show();

    overlayRight = new PreviewOverlay(ui->videoLabel_right);
    overlayRight->setGeometry(ui->videoLabel_right->rect());
    overlayRight->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    overlayRight->show();

    // 画面适配方式：右下角的“适应画面比例”菜单（原画/裁切/拉伸）。
    setupFitButtons();
    {
        QSettings settings("USST", "InGaAs_Cam");
        const int saved = settings.value("display/fit", int(FitMode::Original)).toInt();
        const bool valid = saved >= int(FitMode::Original) && saved <= int(FitMode::Stretch);
        fitMode = valid ? static_cast<FitMode>(saved) : FitMode::Original;
    }
    updateFitMenuChecks();

    ui->videoLabel_left->installEventFilter(this);
    ui->videoLabel_left->setCursor(Qt::CrossCursor);
    ui->videoLabel_right->installEventFilter(this);
    ui->videoLabel_right->setCursor(Qt::CrossCursor);

    QTimer *deviceTimer = new QTimer(this);
    connect(deviceTimer, &QTimer::timeout, this, &MainWindow::updateDevices);
    deviceTimer->start(1000);
    updateDevices();

    connect(ui->exposureTimeSld, SIGNAL(valueChanged(int)), this, SLOT(ValueChanged(int)));
    connect(serialPort, &QSerialPort::readyRead, this, &MainWindow::readSerialData);
    connect(serialPort, &QSerialPort::errorOccurred, this, &MainWindow::handleSerialError);

    // 温度新鲜度看门狗：串口不再上报时把旧读数改成"温度未更新"。
    temperatureWatchdog = new QTimer(this);
    temperatureWatchdog->setInterval(1000);
    connect(temperatureWatchdog, &QTimer::timeout, this, &MainWindow::checkTemperatureFreshness);
    temperatureWatchdog->start();
    ui->label_7->setText(tr("温度未更新")); // 覆盖 .ui 里的示例值，避免显示假读数

    ui->exposureTimeSld->show();
    ui->label->setText("ms");
    ui->exposureTimeSld->setTracking(true);
    auto *absoluteSliderStyle = new AbsoluteClickSliderStyle;
    absoluteSliderStyle->setParent(ui->exposureTimeSld);
    ui->exposureTimeSld->setStyle(absoluteSliderStyle);
    exposureSecondsEdit = new QLineEdit(ui->layoutWidget_6);
    exposureSecondsEdit->setObjectName("exposureSecondsEdit");
    exposureSecondsEdit->setFont(ui->expoTimeDisp->font());
    exposureSecondsEdit->setAlignment(Qt::AlignCenter);
    exposureSecondsEdit->setPlaceholderText("0.020 - 300.000");
    exposureSecondsEdit->setMinimumWidth(110);
    exposureSecondsEdit->setMaximumWidth(135);
    exposureSecondsEdit->setMinimumHeight(28);
    exposureSecondsEdit->setStyleSheet("QLineEdit { background: white; border: 1px solid #9aa7b3; border-radius: 3px; padding: 2px 6px; }");
    auto *exposureValidator = new QDoubleValidator(-1000000.0, 1000000.0, 3,
                                                   exposureSecondsEdit);
    exposureValidator->setNotation(QDoubleValidator::StandardNotation);
    exposureValidator->setLocale(QLocale::c());
    exposureSecondsEdit->setValidator(exposureValidator);
    ui->horizontalLayout_5->replaceWidget(ui->expoTimeDisp, exposureSecondsEdit);
    ui->expoTimeDisp->hide();
    connect(exposureSecondsEdit, &QLineEdit::textEdited, this, &MainWindow::applyExposureText);
    connect(exposureSecondsEdit, &QLineEdit::editingFinished, this, &MainWindow::finalizeExposureText);
    setExposureRawValue(ui->exposureTimeSld->value(), false);

    // Video format and save path controls near the capture/record buttons.
    comboBoxVideoFormat = new QComboBox(ui->dockWidgetContents);
    comboBoxVideoFormat->setObjectName("comboBoxVideoFormat");
    comboBoxVideoFormat->setGeometry(10, 506, 261, 28);
    comboBoxVideoFormat->setFont(QFont("微软雅黑", 10));
    comboBoxVideoFormat->addItem(tr("视频格式：AVI (*.avi)"), "avi_mjpg");
    comboBoxVideoFormat->addItem(tr("视频格式：MP4 (*.mp4)"), "mp4");
    comboBoxVideoFormat->setCurrentIndex(0);
    comboBoxVideoFormat->show();

    selectSavePathButton = new QPushButton(ui->dockWidgetContents);
    selectSavePathButton->setObjectName("selectSavePathButton");
    selectSavePathButton->setGeometry(10, 538, 261, 28);
    selectSavePathButton->setFont(QFont("微软雅黑", 10));
    selectSavePathButton->setText(tr("保存路径：选择/查看..."));
    connect(selectSavePathButton, &QPushButton::clicked, this, &MainWindow::chooseSaveRootDirectory);
    selectSavePathButton->show();
    initializeStorageControls();

    // Reflow the left toolbox so the new save/format controls stay visible.
    ui->label_12->move(10, 570);
    ui->layoutWidget_7->move(10, 604);
    ui->label_8->setGeometry(10, 676, 261, 34);
    ui->label_10->move(10, 720);
    ui->layoutWidget_5->move(10, 750);
    ui->showFullScreenImage->move(10, 822);
    ui->label_13->move(10, 855);
    ui->openTEC->move(10, 887);
    ui->closeTEC->move(150, 887);
    ui->label_6->move(10, 933);
    ui->label_7->move(20, 962);
    comboBoxVideoFormat->raise();
    selectSavePathButton->raise();

    // 工具箱里的控件是按绝对坐标排到 y≈990 px 的：屏幕较矮或窗口被压扁时，底部
    // （TEC 开关、温度显示）会被裁掉且无法到达。这里用滚动区域包一层：
    // 内容保持原有尺寸，空间不足时出现滚动条，窗口拉高时内容也跟着铺开。
    int toolboxContentRight = 0;
    int toolboxContentBottom = 0;
    const auto toolboxWidgets =
        ui->dockWidgetContents->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *toolboxWidget : toolboxWidgets) {
        toolboxContentRight = qMax(toolboxContentRight, toolboxWidget->geometry().right() + 1);
        toolboxContentBottom = qMax(toolboxContentBottom, toolboxWidget->geometry().bottom() + 1);
    }
    ui->dockWidgetContents->setMinimumSize(qMax(toolboxContentRight, 281),
                                           qMax(toolboxContentBottom, 600));

    auto *toolboxScrollArea = new QScrollArea(ui->dockWidget);
    toolboxScrollArea->setObjectName(QStringLiteral("toolboxScrollArea"));
    toolboxScrollArea->setFrameShape(QFrame::NoFrame);
    toolboxScrollArea->setWidgetResizable(true);
    toolboxScrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    toolboxScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    toolboxScrollArea->setWidget(ui->dockWidgetContents);
    ui->dockWidget->setWidget(toolboxScrollArea);

    // 纵向滚动条会占掉 ~17 px，dock 若仍按原来的 275 px 最小宽度，内容会被横向裁掉
    // （"高"、"NDRO"、"ms" 等右边缘的字看不见），这里把最小宽度补足。
    const int scrollBarExtent = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    ui->dockWidget->setMinimumWidth(toolboxContentRight + scrollBarExtent + 2);

    // 滚轮落在这些控件上时不要改值，交给滚动区域滚动。
    auto *toolboxWheelGuard = new ToolboxWheelGuard(toolboxScrollArea, this);
    QWidget *const wheelSensitiveWidgets[] = {
        ui->camSerialCb,
        ui->exposureTimeSld,
        comboBoxVideoFormat
    };
    for (QWidget *wheelSensitive : wheelSensitiveWidgets) {
        wheelSensitive->installEventFilter(toolboxWheelGuard);
    }

    // 录制时长计时器
    recordDurationTimer = new QTimer(this);
    connect(recordDurationTimer, &QTimer::timeout, this, [this]() {
        if (!isRecording) return;
        qint64 elapsed = recordElapsedTimer.elapsed() / 1000;
        int h = elapsed / 3600;
        int m = (elapsed % 3600) / 60;
        int s = elapsed % 60;
        ui->label_8->setText(tr("录制中 %1:%2:%3")
                             .arg(h, 2, 10, QChar('0'))
                             .arg(m, 2, 10, QChar('0'))
                             .arg(s, 2, 10, QChar('0')));
    });

    recordFrameTimer = new QTimer(this);
    recordFrameTimer->setTimerType(Qt::PreciseTimer);
    recordFrameTimer->setInterval(10);
    connect(recordFrameTimer, &QTimer::timeout, this, [this]() {
        if (!isRecording) {
            recordFrameTimer->stop();
            return;
        }

        const qint64 elapsedMs = recordElapsedTimer.elapsed();
        const int targetFrameCount = qMax(
            1, qCeil(elapsedMs * kVideoOutputFps / 1000.0));
        enqueueRecordingFrames(targetFrameCount);
    });

    QSettings settings("USST", "InGaAs_Cam");
    gammaValue = settings.value("display/gamma", 0.7).toDouble();
    initializeToolbar();
    if (!appTranslator->load(":/i18n/InGaAs_Cam_en.qm")) {
        qWarning() << "Failed to load the embedded English translation";
    }
    applyLanguage(settings.value("ui/language", "zh").toString() == "en");


}

void MainWindow::createDesktopShortcutIfMissing()
{
#ifdef Q_OS_WIN
    const QString desktopDir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (desktopDir.isEmpty()) {
        return;
    }

    const QString linkPath = QDir(desktopDir).filePath("InGaAs_Cam.lnk");
    const QString exePath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString workDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    const QString nativeLinkPath = QDir::toNativeSeparators(linkPath);

    const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninitialize = SUCCEEDED(initResult);
    if (FAILED(initResult) && initResult != RPC_E_CHANGED_MODE) {
        qWarning() << "Failed to initialize COM for shortcut creation:" << initResult;
        return;
    }

    IShellLinkW *shellLink = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_IShellLinkW, reinterpret_cast<void **>(&shellLink));
    if (SUCCEEDED(result) && shellLink) {
        shellLink->SetPath(reinterpret_cast<LPCWSTR>(exePath.utf16()));
        shellLink->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(workDir.utf16()));
        shellLink->SetIconLocation(reinterpret_cast<LPCWSTR>(exePath.utf16()), 0);

        IPersistFile *persistFile = nullptr;
        result = shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persistFile));
        if (SUCCEEDED(result) && persistFile) {
            result = persistFile->Save(reinterpret_cast<LPCOLESTR>(nativeLinkPath.utf16()), TRUE);
            persistFile->Release();
            if (SUCCEEDED(result)) {
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW,
                               reinterpret_cast<LPCWSTR>(nativeLinkPath.utf16()), nullptr);
            }
        }
        shellLink->Release();
    }

    if (FAILED(result)) {
        qWarning() << "Failed to create desktop shortcut:" << result << linkPath;
    }

    if (shouldUninitialize) {
        CoUninitialize();
    }
#endif
}

void MainWindow::initializeToolbar()
{
    ui->mainToolBar->setWindowTitle(tr("工具栏"));

    ui->action_H->setCheckable(true);
    ui->action_J->setCheckable(true);
    ui->action_B->setCheckable(true);
    ui->action_Y->setCheckable(true);
    ui->action_G->setCheckable(true);

    connect(ui->action_Open, &QAction::triggered, this, &MainWindow::openImageViewer);
    connect(ui->action_V, &QAction::triggered, this, &MainWindow::openVideoViewer);
    connect(ui->action_Save, &QAction::triggered, this, &MainWindow::saveToolbarImage);
    connect(ui->action_H, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::Grayscale);
    });
    connect(ui->action_J, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::MeanBlur);
    });
    connect(ui->action_B, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::EdgeDetection);
    });
    connect(ui->action_Y, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::EdgeOverlay);
    });
    connect(ui->action_G, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::Gamma);
    });
    connect(ui->action_L, &QAction::triggered, this, &MainWindow::toggleLanguage);
    connect(ui->action_About, &QAction::triggered, this, &MainWindow::showAboutDialog);

    // “去噪点”：算法可选，开启时弹框选择并记住上次的选择（现场相机与本机不同，便于现场调整）。
    denoiseAction = new QAction(QIcon(":/myImage/images/RemoveNoisePoints.png"), tr("去噪点(&D)"), this);
    denoiseAction->setCheckable(true);
    denoiseAction->setToolTip(tr("去噪点：点击选择算法并启用"));
    ui->mainToolBar->insertAction(ui->action_G, denoiseAction);
    connect(denoiseAction, &QAction::triggered, this, [this]() {
        activateProcessingMode(DisplayProcessingMode::Denoise);
    });
    {
        QSettings settings("USST", "InGaAs_Cam");
        const int saved = settings.value("display/denoise", int(DenoiseAlgorithm::Median3)).toInt();
        const bool valid = saved >= int(DenoiseAlgorithm::Median3)
                           && saved <= int(DenoiseAlgorithm::GrayMedian5);
        denoiseAlgorithm = valid ? static_cast<DenoiseAlgorithm>(saved) : DenoiseAlgorithm::Median3;
    }
}

void MainWindow::ensureMediaViewer()
{
    if (!mediaViewer) {
        mediaViewer = new MediaViewerDialog(this);
        mediaViewer->setProcessing(displayProcessingMode, gammaValue, denoiseAlgorithm);
    }
}

void MainWindow::openImageViewer()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("打开图片"),
        imageDirectory(),
        tr("图片文件 (*.png *.jpg *.jpeg *.bmp *.tif *.tiff);;所有文件 (*.*)"));
    if (filePath.isEmpty()) {
        return;
    }

    ensureMediaViewer();
    if (!mediaViewer->openImage(filePath)) {
        QMessageBox::warning(this, tr("打开失败"), tr("无法读取所选图片。"));
        return;
    }
    mediaViewer->show();
    mediaViewer->raise();
    mediaViewer->activateWindow();
}

void MainWindow::openVideoViewer()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("打开视频"),
        videoDirectory(),
        tr("视频文件 (*.mp4 *.avi *.mov *.mkv *.wmv);;所有文件 (*.*)"));
    if (filePath.isEmpty()) {
        return;
    }

    ensureMediaViewer();
    if (!mediaViewer->openVideo(filePath)) {
        QMessageBox::warning(this, tr("打开失败"), tr("无法打开所选视频。"));
        return;
    }
    mediaViewer->show();
    mediaViewer->raise();
    mediaViewer->activateWindow();
}

void MainWindow::saveToolbarImage()
{
    QImage image;
    if (mediaViewer && mediaViewer->isVisible() && mediaViewer->hasImage()) {
        image = mediaViewer->currentImage();
    } else {
        image = lastDisplayedLeftFrame;
    }

    if (image.isNull()) {
        QMessageBox::information(this, tr("保存图片"), tr("当前没有可保存的图片。"));
        return;
    }

    ensureStorageDirectories();
    const QString suggestedPath = QDir(imageDirectory()).filePath(
        "image_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".png");
    QString filePath = QFileDialog::getSaveFileName(
        this,
        tr("保存图片"),
        suggestedPath,
        tr("PNG 图片 (*.png);;JPEG 图片 (*.jpg *.jpeg);;BMP 图片 (*.bmp);;TIFF 图片 (*.tif *.tiff)"));
    if (filePath.isEmpty()) {
        return;
    }
    if (QFileInfo(filePath).suffix().isEmpty()) {
        filePath += ".png";
    }

    if (!image.save(filePath)) {
        QMessageBox::critical(this, tr("保存失败"),
                              tr("无法保存图片到：\n%1").arg(QDir::toNativeSeparators(filePath)));
        return;
    }
    showStatusMessage(tr("图片已保存到：%1").arg(QDir::toNativeSeparators(filePath)), 5000);
}

void MainWindow::activateProcessingMode(DisplayProcessingMode mode)
{
    DisplayProcessingMode nextMode = displayProcessingMode == mode
        ? DisplayProcessingMode::None : mode;

    if (nextMode == DisplayProcessingMode::Gamma) {
        bool accepted = false;
        const double selectedGamma = QInputDialog::getDouble(
            this, tr("伽马变换"), tr("Gamma 值："), gammaValue, 0.1, 5.0, 2, &accepted);
        if (!accepted) {
            nextMode = displayProcessingMode;
        } else {
            gammaValue = selectedGamma;
            QSettings settings("USST", "InGaAs_Cam");
            settings.setValue("display/gamma", gammaValue);
            settings.sync();
        }
    }

    // 开启“去噪点”时先选算法；取消则保持当前状态不变。
    if (nextMode == DisplayProcessingMode::Denoise && !chooseDenoiseAlgorithm()) {
        nextMode = displayProcessingMode;
    }

    displayProcessingMode = nextMode;
    const QList<QPair<QAction *, DisplayProcessingMode>> actions = {
        {ui->action_H, DisplayProcessingMode::Grayscale},
        {ui->action_J, DisplayProcessingMode::MeanBlur},
        {ui->action_B, DisplayProcessingMode::EdgeDetection},
        {ui->action_Y, DisplayProcessingMode::EdgeOverlay},
        {ui->action_G, DisplayProcessingMode::Gamma},
        {denoiseAction, DisplayProcessingMode::Denoise}
    };
    for (const auto &entry : actions) {
        QSignalBlocker blocker(entry.first);
        entry.first->setChecked(displayProcessingMode == entry.second);
    }

    if (mediaViewer) {
        mediaViewer->setProcessing(displayProcessingMode, gammaValue, denoiseAlgorithm);
    }
    refreshLeftPreview();
}

// 去噪算法选择框。返回 false 表示用户取消。
bool MainWindow::chooseDenoiseAlgorithm()
{
    const QStringList items = {
        tr("中值 3×3（推荐：去孤立噪点/热点）"),
        tr("中值 5×5（更强，细节更软）"),
        tr("高斯 3×3（平滑随机噪声）"),
        tr("高斯 5×5（更平滑）"),
        tr("双边（保边平滑，稍慢）"),
        tr("先转灰度再中值 3×3（顺带去彩色噪点）"),
        tr("先转灰度再中值 5×5（更强）")
    };

    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, tr("去噪点"), tr("算法："), items,
                                                 int(denoiseAlgorithm), false, &accepted);
    if (!accepted) {
        return false;
    }
    const int index = items.indexOf(choice);
    if (index < 0) {
        return false;
    }

    denoiseAlgorithm = static_cast<DenoiseAlgorithm>(index);
    QSettings settings("USST", "InGaAs_Cam");
    settings.setValue("display/denoise", index);
    settings.sync();
    showStatusMessage(tr("去噪算法：%1").arg(items.at(index)));
    return true;
}

void MainWindow::refreshLeftPreview()
{
    if (lastLeftFrame.isNull()) {
        return;
    }
    lastDisplayedLeftFrame = applyDisplayProcessing(lastLeftFrame, displayProcessingMode, gammaValue, denoiseAlgorithm);
    displayLeftPreview(lastDisplayedLeftFrame);
    if (fullScreenPreview && fullScreenPreview->isVisible() && fullScreenShowsLeft) {
        fullScreenPreview->showFrame(lastDisplayedLeftFrame, leftMeasurementFrame());
    }
}

void MainWindow::displayLeftPreview(const QImage &frame)
{
    displayPreview(true, frame);
}

// 把一帧画到指定预览上，并同步该路选择叠加层的状态。
void MainWindow::displayPreview(bool isLeft, const QImage &frame)
{
    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    if (!label || frame.isNull()) {
        return;
    }

    const QSize labelSize = label->size();
    if (labelSize.width() <= 0 || labelSize.height() <= 0) {
        return;
    }

    // 按当前适配方式缩放：原画保持比例（可能留黑边），裁切铺满并裁掉超出，拉伸强制铺满。
    Qt::AspectRatioMode ratioMode = Qt::KeepAspectRatio;
    if (fitMode == FitMode::Crop) {
        ratioMode = Qt::KeepAspectRatioByExpanding;
    } else if (fitMode == FitMode::Stretch) {
        ratioMode = Qt::IgnoreAspectRatio;
    }
    QPixmap pixmap = QPixmap::fromImage(frame).scaled(
        labelSize, ratioMode, Qt::SmoothTransformation);
    label->setPixmap(pixmap);
    updateOverlayFor(isLeft);
}

// 只刷新叠加层（不重画 pixmap）。拖拽时每个鼠标移动事件都会调用，避免反复缩放整帧。
void MainWindow::updateOverlayFor(bool isLeft)
{
    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    PreviewOverlay *overlay = isLeft ? overlayLeft : overlayRight;
    if (!overlay || !label) {
        return;
    }

    const QPixmap *pixmap = label->pixmap();
    const QImage &measureFrame = isLeft ? leftMeasurementFrame() : lastRightFrame;
    if (!pixmap || pixmap->isNull() || measureFrame.isNull()) {
        overlay->setContent(QRect(), QSize(), Selection(), QString());
        overlay->setRubberBand(QRectF(), false);
        overlay->raise();
        return;
    }

    const QRect imageArea = PreviewMarker::imageRect(label->size(), pixmap->size());
    const Selection &selection = isLeft ? selectionLeft : selectionRight;
    overlay->setContent(imageArea, measureFrame.size(), selection, selectionValueText(isLeft));

    const DragState &drag = isLeft ? dragLeft : dragRight;
    if (drag.pressed && drag.moved) {
        overlay->setRubberBand(
            PreviewMarker::normalizedRect(drag.start, drag.current, measureFrame.size()), true);
    } else {
        overlay->setRubberBand(QRectF(), false);
    }
    overlay->raise();
}

// 左键：单击标点、拖拽框选；右键：清除。左右两路各自独立。
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const bool isLeft = (watched == ui->videoLabel_left);
    const bool isRight = (watched == ui->videoLabel_right);
    if (!isLeft && !isRight) {
        return QMainWindow::eventFilter(watched, event);
    }

    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    PreviewOverlay *overlay = isLeft ? overlayLeft : overlayRight;

    switch (event->type()) {
    case QEvent::Resize:
        if (overlay) {
            overlay->setGeometry(label->rect());
        }
        // 适配按钮固定在画面右下角，跟随控件尺寸。
        repositionFitButtons();
        break;
    case QEvent::Enter:
        if (overlay) {
            overlay->setHintVisible(true);
        }
        break;
    case QEvent::Leave:
        if (overlay) {
            overlay->setHintVisible(false);
        }
        break;
    case QEvent::MouseButtonPress: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            beginSelection(isLeft, mouseEvent->pos());
            return true;
        }
        if (mouseEvent->button() == Qt::RightButton) {
            clearMarker(isLeft);
            return true;
        }
        break;
    }
    case QEvent::MouseMove: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->buttons() & Qt::LeftButton) {
            updateSelectionDrag(isLeft, mouseEvent->pos());
            return true;
        }
        break;
    }
    case QEvent::MouseButtonRelease: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            endSelection(isLeft, mouseEvent->pos());
            return true;
        }
        break;
    }
    default:
        break;
    }
    return QMainWindow::eventFilter(watched, event);
}

// 画面右下角的“适应画面比例”菜单：原画 / 裁切 / 拉伸。两个预览共用一个菜单与状态。
void MainWindow::setupFitButtons()
{
    fitMenuLeft = new QMenu(this);
    fitActionOriginal = fitMenuLeft->addAction(tr("原画"));
    fitActionCrop = fitMenuLeft->addAction(tr("裁切"));
    fitActionStretch = fitMenuLeft->addAction(tr("拉伸"));
    for (QAction *action : {fitActionOriginal, fitActionCrop, fitActionStretch}) {
        action->setCheckable(true);
    }
    connect(fitActionOriginal, &QAction::triggered, this, [this]() { applyFitMode(FitMode::Original); });
    connect(fitActionCrop, &QAction::triggered, this, [this]() { applyFitMode(FitMode::Crop); });
    connect(fitActionStretch, &QAction::triggered, this, [this]() { applyFitMode(FitMode::Stretch); });

    auto createButton = [this](QLabel *label) {
        Q_UNUSED(label);
        // 挂在主窗口上而不是 label 上：叠加层（半透明）会盖住 label 的子控件，
        // 窗口级兄弟控件才不会被叠加层重绘时刷掉。
        auto *button = new QToolButton(this);
        button->setText(tr("适应画面比例"));
        button->setToolTip(tr("画面适配方式：原画 / 裁切 / 拉伸"));
        button->setPopupMode(QToolButton::InstantPopup);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setMenu(fitMenuLeft);
        button->setCursor(Qt::ArrowCursor);
        button->setStyleSheet(QStringLiteral(
            "QToolButton { color: white; background: rgba(0, 0, 0, 150);"
            " border: 1px solid rgba(255, 255, 255, 70); border-radius: 4px;"
            " padding: 3px 8px; font-size: 11px; }"
            "QToolButton::menu-indicator { image: none; }"));
        button->adjustSize();
        return button;
    };

    fitButtonLeft = createButton(ui->videoLabel_left);
    fitButtonRight = createButton(ui->videoLabel_right);
    repositionFitButtons();

    // 切换 InGaAs / 可见光 tab 时，只显示当前预览对应的按钮。
    connect(ui->cameraTabWidget, &QTabWidget::currentChanged, this,
            [this]() { repositionFitButtons(); });
}

void MainWindow::repositionFitButtons()
{
    const int margin = 10;
    auto place = [this, margin](QToolButton *button, QLabel *label) {
        if (!button || !label) {
            return;
        }
        // 只在对应预览可见时显示（左右预览在 tab 里，同一时刻只有一个可见）。
        button->setVisible(label->isVisible());
        if (!label->isVisible()) {
            return;
        }
        button->adjustSize();
        const QPoint topLeft = label->mapTo(this, QPoint(0, 0));
        button->move(topLeft.x() + label->width() - button->width() - margin,
                     topLeft.y() + label->height() - button->height() - margin);
        button->raise();
    };
    place(fitButtonLeft, ui->videoLabel_left);
    place(fitButtonRight, ui->videoLabel_right);
}

void MainWindow::updateFitMenuChecks()
{
    if (fitActionOriginal) {
        fitActionOriginal->setChecked(fitMode == FitMode::Original);
    }
    if (fitActionCrop) {
        fitActionCrop->setChecked(fitMode == FitMode::Crop);
    }
    if (fitActionStretch) {
        fitActionStretch->setChecked(fitMode == FitMode::Stretch);
    }
}

void MainWindow::applyFitMode(FitMode mode)
{
    if (fitMode == mode) {
        updateFitMenuChecks();
        return;
    }
    fitMode = mode;
    updateFitMenuChecks();

    QSettings settings("USST", "InGaAs_Cam");
    settings.setValue("display/fit", int(mode));
    settings.sync();

    // 用当前帧立即重画（不等下一帧），左右两路与全屏一起更新。
    if (!lastDisplayedLeftFrame.isNull()) {
        displayLeftPreview(lastDisplayedLeftFrame);
    }
    if (!lastRightFrame.isNull()) {
        displayPreview(false, lastRightFrame);
    }
    if (fullScreenPreview) {
        fullScreenPreview->setFitMode(mode);
    }

    const QString name = mode == FitMode::Original ? tr("原画")
                         : (mode == FitMode::Crop ? tr("裁切") : tr("拉伸"));
    showStatusMessage(tr("画面适配：%1").arg(name));
}

void MainWindow::beginSelection(bool isLeft, const QPoint &labelPos)
{
    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    const QImage &measureFrame = isLeft ? leftMeasurementFrame() : lastRightFrame;
    const QPixmap *pixmap = label ? label->pixmap() : nullptr;
    if (!pixmap || pixmap->isNull() || measureFrame.isNull()) {
        return; // 还没有画面
    }

    QPointF imagePos;
    if (!PreviewMarker::labelToImage(
            labelPos, PreviewMarker::imageRect(label->size(), pixmap->size()),
            measureFrame.size(), &imagePos)) {
        return; // 点在黑边上
    }

    DragState &drag = isLeft ? dragLeft : dragRight;
    drag.pressed = true;
    drag.moved = false;
    drag.pressLabelPos = labelPos;
    drag.start = imagePos;
    drag.current = imagePos;
}

void MainWindow::updateSelectionDrag(bool isLeft, const QPoint &labelPos)
{
    DragState &drag = isLeft ? dragLeft : dragRight;
    if (!drag.pressed) {
        return;
    }

    // 移动超过几个像素才算拖拽，避免手抖把单击变成极小的选区。
    if (!drag.moved) {
        if ((labelPos - drag.pressLabelPos).manhattanLength() < kDragThresholdPx) {
            return;
        }
        drag.moved = true;
    }

    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    const QImage &measureFrame = isLeft ? leftMeasurementFrame() : lastRightFrame;
    const QPixmap *pixmap = label ? label->pixmap() : nullptr;
    if (!pixmap || pixmap->isNull() || measureFrame.isNull()) {
        return;
    }

    QPointF imagePos;
    if (PreviewMarker::labelToImage(
            labelPos, PreviewMarker::imageRect(label->size(), pixmap->size()),
            measureFrame.size(), &imagePos)) {
        drag.current = imagePos;
    }
    updateOverlayFor(isLeft);
}

void MainWindow::endSelection(bool isLeft, const QPoint &labelPos)
{
    DragState &drag = isLeft ? dragLeft : dragRight;
    if (!drag.pressed) {
        return;
    }

    const bool dragged = drag.moved;
    drag.pressed = false;
    drag.moved = false;

    QLabel *label = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
    const QImage &measureFrame = isLeft ? leftMeasurementFrame() : lastRightFrame;
    const QPixmap *pixmap = label ? label->pixmap() : nullptr;
    if (!pixmap || pixmap->isNull() || measureFrame.isNull()) {
        updateOverlayFor(isLeft);
        return;
    }

    QPointF releasePos = drag.current;
    PreviewMarker::labelToImage(labelPos, PreviewMarker::imageRect(label->size(), pixmap->size()),
                                measureFrame.size(), &releasePos);

    Selection &selection = isLeft ? selectionLeft : selectionRight;
    const QRectF region = PreviewMarker::normalizedRect(drag.start, releasePos, measureFrame.size());

    if (dragged && region.width() >= 2 && region.height() >= 2) {
        selection.mode = SelectionMode::Rect;
        selection.rect = region;
        selection.point = QPointF();
        updateOverlayFor(isLeft);

        const int mean = PreviewMarker::brightnessRect(measureFrame, region);
        if (mean >= 0) {
            showStatusMessage(tr("选区平均 L=%1（%2×%3）")
                                  .arg(mean)
                                  .arg(qRound(region.width()))
                                  .arg(qRound(region.height())));
        }
    } else {
        // 没拖动（或拖动距离太小）按单击处理：标记一个点。
        selection.mode = SelectionMode::Point;
        selection.point = drag.start;
        selection.rect = QRectF();
        updateOverlayFor(isLeft);

        const int value = PreviewMarker::brightness(measureFrame, selection.point);
        if (value >= 0) {
            showStatusMessage(tr("标记亮度 L=%1").arg(value));
        }
    }
}

// 读数文本：点取 3×3 均值，框选取区域均值。
QString MainWindow::selectionValueText(bool isLeft) const
{
    const Selection &selection = isLeft ? selectionLeft : selectionRight;
    const QImage &measureFrame = isLeft ? leftMeasurementFrame() : lastRightFrame;
    if (!selection.active() || measureFrame.isNull()) {
        return QString();
    }

    const int value = (selection.mode == SelectionMode::Point)
                          ? PreviewMarker::brightness(measureFrame, selection.point)
                          : PreviewMarker::brightnessRect(measureFrame, selection.rect);
    return value < 0 ? QString() : QStringLiteral("L=%1").arg(value);
}

// 亮度采样用的帧：左侧优先用原始灰度（伪彩/滤波之前），没有时退回当前帧。
const QImage &MainWindow::leftMeasurementFrame() const
{
    return lastLeftGrayFrame.isNull() ? lastLeftFrame : lastLeftGrayFrame;
}

void MainWindow::clearMarker(bool isLeft)
{
    Selection &selection = isLeft ? selectionLeft : selectionRight;
    DragState &drag = isLeft ? dragLeft : dragRight;
    if (!selection.active() && !drag.pressed) {
        return;
    }
    selection.clear();
    drag = DragState();
    updateOverlayFor(isLeft);
    showStatusMessage(tr("已清除标记"));
}

// 相机停止/出错时调用：不提示、直接丢掉该路选择，并让叠加层立刻清空。
void MainWindow::resetMarker(bool isLeft)
{
    (isLeft ? selectionLeft : selectionRight).clear();
    (isLeft ? dragLeft : dragRight) = DragState();

    PreviewOverlay *overlay = isLeft ? overlayLeft : overlayRight;
    if (overlay) {
        overlay->setContent(QRect(), QSize(), Selection(), QString());
        overlay->setRubberBand(QRectF(), false);
        // 画面已关，右下角的操作提示也不该再挂着（下次鼠标重新进入会再出现）。
        overlay->setHintVisible(false);
    }
}

void MainWindow::toggleLanguage()
{
    applyLanguage(!englishUi);
}

void MainWindow::applyLanguage(bool useEnglish)
{
    if (useEnglish) {
        QCoreApplication::installTranslator(appTranslator);
    } else {
        QCoreApplication::removeTranslator(appTranslator);
    }
    englishUi = useEnglish;
    ui->retranslateUi(this);
    retranslateDynamicUi();
    if (mediaViewer) {
        mediaViewer->retranslateUi();
    }
    if (fullScreenPreview) {
        fullScreenPreview->retranslateUi();
    }
    QSettings settings("USST", "InGaAs_Cam");
    settings.setValue("ui/language", englishUi ? "en" : "zh");
    settings.sync();
}

void MainWindow::retranslateDynamicUi()
{
    setWindowTitle(tr("制冷型InGaAs活体荧光成像仪-CRIS-FL-100"));
    ui->mainToolBar->setWindowTitle(tr("工具栏"));
    ui->label->setText("ms");
    if (comboBoxVideoFormat && comboBoxVideoFormat->count() >= 2) {
        comboBoxVideoFormat->setItemText(0, tr("视频格式：AVI (*.avi)"));
        comboBoxVideoFormat->setItemText(1, tr("视频格式：MP4 (*.mp4)"));
    }
    if (overlayLeft) {
        overlayLeft->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    }
    if (overlayRight) {
        overlayRight->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    }
    if (denoiseAction) {
        denoiseAction->setText(tr("去噪点(&D)"));
        denoiseAction->setToolTip(tr("去噪点：点击选择算法并启用"));
    }
    if (fitButtonLeft) {
        fitButtonLeft->setText(tr("适应画面比例"));
        fitButtonLeft->setToolTip(tr("画面适配方式：原画 / 裁切 / 拉伸"));
    }
    if (fitButtonRight) {
        fitButtonRight->setText(tr("适应画面比例"));
        fitButtonRight->setToolTip(tr("画面适配方式：原画 / 裁切 / 拉伸"));
    }
    if (fitActionOriginal) {
        fitActionOriginal->setText(tr("原画"));
    }
    if (fitActionCrop) {
        fitActionCrop->setText(tr("裁切"));
    }
    if (fitActionStretch) {
        fitActionStretch->setText(tr("拉伸"));
    }
    repositionFitButtons();
    // ui->retranslateUi() 会把温度标签恢复成 .ui 里的示例值，这里按当前状态改回来。
    if (!temperatureValid) {
        ui->label_7->setText(serialPort && serialPort->isOpen() ? tr("等待温度数据...")
                                                               : tr("温度未更新"));
    }
    updateSavePathButton();
}

void MainWindow::showAboutDialog()
{
    QMessageBox::about(
        this,
        tr("关于"),
        tr("<b>InGaAs_Cam V2</b><br>"
           "制冷型 InGaAs 活体荧光成像仪 CRIS-FL-100<br><br>"
           "基于 Qt 5.14.2 与 OpenCV 构建。<br>"
           "上海理工大学 / 中国科学院上海技术物理研究所"));
}

QString MainWindow::defaultSaveRootDirectory() const
{
    const QString documentsDirectory =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documentsDirectory.isEmpty()) {
        return QCoreApplication::applicationDirPath();
    }
    return QDir(documentsDirectory).filePath("InGaAs_Cam");
}

void MainWindow::initializeStorageControls()
{
    QSettings settings("USST", "InGaAs_Cam");
    saveRootDir = settings.value("storage/rootDir", defaultSaveRootDirectory()).toString();
    if (saveRootDir.isEmpty()) {
        saveRootDir = defaultSaveRootDirectory();
    }

    ensureStorageDirectories();
    updateSavePathButton();
}

QString MainWindow::imageDirectory() const
{
    return QDir(saveRootDir).filePath("Image");
}

QString MainWindow::videoDirectory() const
{
    return QDir(saveRootDir).filePath("Videos");
}

bool MainWindow::ensureStorageDirectories()
{
    QDir dir;
    bool ok = true;
    if (!dir.exists(imageDirectory())) {
        ok = dir.mkpath(imageDirectory()) && ok;
    }
    if (!dir.exists(videoDirectory())) {
        ok = dir.mkpath(videoDirectory()) && ok;
    }

    if (!ok) {
        showStatusMessage(tr("无法创建保存目录：%1").arg(saveRootDir), 5000);
    }
    return ok;
}

void MainWindow::updateSavePathButton()
{
    if (!selectSavePathButton) {
        return;
    }

    selectSavePathButton->setText(tr("保存路径：选择/查看..."));
    selectSavePathButton->setToolTip(tr("当前保存根目录：\n%1")
                                     .arg(QDir::toNativeSeparators(saveRootDir)));
}

void MainWindow::chooseSaveRootDirectory()
{
    const QString selectedDir = QFileDialog::getExistingDirectory(
        this,
        tr("选择保存根目录"),
        saveRootDir.isEmpty() ? defaultSaveRootDirectory() : saveRootDir);
    if (selectedDir.isEmpty()) {
        return;
    }

    saveRootDir = selectedDir;
    QSettings settings("USST", "InGaAs_Cam");
    settings.setValue("storage/rootDir", saveRootDir);

    if (ensureStorageDirectories()) {
        showStatusMessage(tr("保存路径已设置：%1")
                          .arg(QDir::toNativeSeparators(saveRootDir)), 5000);
    }
    updateSavePathButton();
}

QString MainWindow::formatExposureMilliseconds(int rawValue) const
{
    QString value = QString::number(rawValue / kExposureRawPerMillisecond, 'f', 3);
    while (value.contains('.') && value.endsWith('0')) {
        value.chop(1);
    }
    if (value.endsWith('.')) {
        value.chop(1);
    }
    return value;
}

int MainWindow::exposureMillisecondsToRaw(const QString &text, bool *ok) const
{
    bool parsed = false;
    double milliseconds = QLocale::c().toDouble(text.trimmed(), &parsed);
    if (!parsed) {
        if (ok) {
            *ok = false;
        }
        return ui->exposureTimeSld->value();
    }

    const double minMilliseconds = ui->exposureTimeSld->minimum() / kExposureRawPerMillisecond;
    const double maxMilliseconds = ui->exposureTimeSld->maximum() / kExposureRawPerMillisecond;
    milliseconds = qBound(minMilliseconds, milliseconds, maxMilliseconds);

    if (ok) {
        *ok = true;
    }
    return qBound(ui->exposureTimeSld->minimum(),
                  qRound(milliseconds * kExposureRawPerMillisecond),
                  ui->exposureTimeSld->maximum());
}

void MainWindow::setExposureRawValue(int rawValue, bool sendCommand)
{
    if (updatingExposureUi) {
        return;
    }

    updatingExposureUi = true;
    const int clampedValue = qBound(ui->exposureTimeSld->minimum(), rawValue, ui->exposureTimeSld->maximum());
    {
        QSignalBlocker blocker(ui->exposureTimeSld);
        ui->exposureTimeSld->setValue(clampedValue);
    }
    if (exposureSecondsEdit && !exposureSecondsEdit->hasFocus()) {
        QSignalBlocker blocker(exposureSecondsEdit);
        exposureSecondsEdit->setText(formatExposureMilliseconds(clampedValue));
    }
    ui->expoTimeDisp->setText(formatExposureMilliseconds(clampedValue));
    updatingExposureUi = false;

    if (sendCommand) {
        sendExposureCommand(clampedValue);
    }
}

void MainWindow::applyExposureText()
{
    bool ok = false;
    const int rawValue = exposureMillisecondsToRaw(
        exposureSecondsEdit ? exposureSecondsEdit->text() : QString(), &ok);
    if (!ok) {
        return;
    }

    setExposureRawValue(rawValue, rawValue != ui->exposureTimeSld->value());
}

void MainWindow::finalizeExposureText()
{
    bool ok = false;
    const int rawValue = exposureMillisecondsToRaw(
        exposureSecondsEdit ? exposureSecondsEdit->text() : QString(), &ok);
    if (!ok) {
        showStatusMessage(tr("曝光时间无效，已恢复当前值"), 4000);
        setExposureRawValue(ui->exposureTimeSld->value(), false);
    } else {
        setExposureRawValue(rawValue, rawValue != ui->exposureTimeSld->value());
    }

    if (exposureSecondsEdit) {
        QSignalBlocker blocker(exposureSecondsEdit);
        exposureSecondsEdit->setText(formatExposureMilliseconds(ui->exposureTimeSld->value()));
    }
}

bool MainWindow::sendExposureCommand(int rawValue)
{
    QByteArray data;
    data.append(static_cast<char>(0xCC));
    data.append(static_cast<char>((rawValue >> 24) & 0xFF));
    data.append(static_cast<char>((rawValue >> 16) & 0xFF));
    data.append(static_cast<char>((rawValue >> 8) & 0xFF));
    data.append(static_cast<char>(rawValue & 0xFF));
    data.append(static_cast<char>(0xBB));

    const bool ok = writeSerialCommand(data, tr("设置曝光时间"), false);
    if (ok) {
        showStatusMessage(tr("曝光时间已设置为 %1 ms")
                          .arg(formatExposureMilliseconds(rawValue)));
    }
    return ok;
}

bool MainWindow::writeSerialCommand(const QByteArray &data, const QString &actionName, bool showPopup)
{
    if (!serialPort->isOpen()) {
        const QString message = tr("请先连接相机串口，再执行%1").arg(actionName);
        showStatusMessage(message, 5000);
        if (showPopup) {
            QMessageBox::warning(this, tr("串口未连接"), message);
        }
        return false;
    }

    const qint64 written = serialPort->write(data);
    if (written != data.size()) {
        const QString message = tr("%1命令发送失败：%2").arg(actionName, serialPort->errorString());
        showStatusMessage(message, 5000);
        if (showPopup) {
            QMessageBox::critical(this, tr("串口错误"), message);
        }
        return false;
    }

    serialPort->flush();
    return true;
}

void MainWindow::showStatusMessage(const QString &message, int timeoutMs)
{
    statusBar()->showMessage(message, timeoutMs);
    if (!isRecording && ui && ui->label_8) {
        ui->label_8->setText(message);
    }
    qDebug() << message;
}

void MainWindow::setTecControlsTemporarilyDisabled()
{
    ui->openTEC->setEnabled(false);
    ui->closeTEC->setEnabled(false);
    QTimer::singleShot(kTecButtonDisableMs, this, [this]() {
        ui->openTEC->setEnabled(true);
        ui->closeTEC->setEnabled(true);
    });
}

// 关窗口时相机可能还在打开（worker 阻塞在 cap.open() 里，最长十几秒）。
// 不能在析构里干等：先忽略本次关闭、请求停止，等状态真正回到 Idle 再关。
void MainWindow::closeEvent(QCloseEvent *event)
{
    const bool cameraBusy = cameraStateLeft != CameraState::Idle
                         || cameraStateRight != CameraState::Idle;

    if (!cameraBusy || closingAfterCameraStop) {
        // 全屏窗口是独立顶层窗口，若不关掉，Qt 会认为还有窗口而拒绝退出。
        if (fullScreenPreview) {
            fullScreenPreview->close();
        }
        event->accept();
        return;
    }

    event->ignore();
    closingAfterCameraStop = true;
    closeWaitTimer.start();
    if (statusBar()) {
        statusBar()->showMessage(tr("正在关闭相机，请稍候…"));
    }
    stopCamera(true);
    stopCamera(false);
    QTimer::singleShot(200, this, [this]() { waitForCamerasThenClose(); });
}

void MainWindow::waitForCamerasThenClose()
{
    const bool cameraBusy = cameraStateLeft != CameraState::Idle
                         || cameraStateRight != CameraState::Idle;
    if (!cameraBusy) {
        close();
        return;
    }
    if (closeWaitTimer.elapsed() > 20000) {
        // 驱动卡死等极端情况：不再等，直接关；析构里的 shutdownCamera 会兜底 terminate。
        qWarning() << "camera did not stop within 20s, closing anyway";
        close();
        return;
    }
    QTimer::singleShot(200, this, [this]() { waitForCamerasThenClose(); });
}

MainWindow::~MainWindow()
{
    if (isRecording) {        recordDurationTimer->stop();
        recordFrameTimer->stop();
        stopVideoWriterThread();
    }

    // 关闭窗口时必须真正等线程结束。旧实现先调用停止（其中把 thread_left 置空），
    // 导致下面的 wait() 永远不执行，QThread 子对象可能在运行中被析构 → qFatal/abort。
    stopCamera(true);
    stopCamera(false);
    shutdownCamera(true);
    shutdownCamera(false);
    delete ui;
}

// 启动/停止左侧相机：具体逻辑见 startCamera()/stopCamera()
void MainWindow::on_startButton_left_clicked()
{
    startCamera(true);
}

void MainWindow::on_stopButton_left_clicked()
{
    stopCamera(true);
}

// 启动/停止右侧相机：具体逻辑见 startCamera()/stopCamera()
void MainWindow::on_startButton_right_clicked()
{
    startCamera(false);
}

void MainWindow::on_stopButton_right_clicked()
{
    stopCamera(false);
}

// [修改] 新的槽函数，用于更新左侧UI - 添加裁剪功能，支持动态尺寸
void MainWindow::updateLeftFrame(const QImage &frame)
{
    if (!frame.isNull()) {
        // 新增：保存当前帧用于录制
        lastLeftFrame = frame;

        // Processing is applied only to the display copy. Recording keeps the raw frame above.
        lastDisplayedLeftFrame = applyDisplayProcessing(frame, displayProcessingMode, gammaValue, denoiseAlgorithm);
        displayLeftPreview(lastDisplayedLeftFrame);
        if (fullScreenPreview && fullScreenPreview->isVisible() && fullScreenShowsLeft) {
            fullScreenPreview->showFrame(lastDisplayedLeftFrame, leftMeasurementFrame());
        }
    }
}

// 右侧（可见光）预览：保存原始帧用于亮度采样，然后按与左侧相同的规则显示与叠加。
void MainWindow::updateRightFrame(const QImage &frame)
{
    if (!frame.isNull()) {
        lastRightFrame = frame;
        displayPreview(false, frame);
        // 全屏若正在显示可见光这一路，这里继续推送，避免只停在一帧上。
        if (fullScreenPreview && fullScreenPreview->isVisible() && !fullScreenShowsLeft) {
            fullScreenPreview->showFrame(frame, frame);
        }
    }
}

void MainWindow::handleCameraError(const QString &error)
{
    // 相机打开失败或采集中断。UI 状态由 onCameraWorkerFinished() 统一恢复，
    // 这里只负责告知用户。
    QMessageBox::critical(this, tr("摄像头线程错误"), error);
}

void MainWindow::setCameraState(bool isLeft, CameraState state)
{
    if (isLeft) {
        cameraStateLeft = state;
    } else {
        cameraStateRight = state;
    }
}

// 相机状态 → 界面。状态是唯一依据，不再用"按钮是否禁用""指针是否为空"推断。
void MainWindow::updateCameraUi(bool isLeft)
{
    const CameraState state = isLeft ? cameraStateLeft : cameraStateRight;
    QPushButton *startButton = isLeft ? ui->startButton_left : ui->startButton_right;
    QPushButton *stopButton = isLeft ? ui->stopButton_left : ui->stopButton_right;
    QLabel *videoLabel = isLeft ? ui->videoLabel_left : ui->videoLabel_right;

    // 打开/关闭过程中不允许重复启动；关闭过程中也不允许再点关闭。
    startButton->setEnabled(state == CameraState::Idle || state == CameraState::Running);
    stopButton->setEnabled(state != CameraState::Stopping);

    switch (state) {
    case CameraState::Starting:
        videoLabel->clear();
        videoLabel->setText(tr("正在打开相机…"));
        if (!isRecording) {
            ui->label_8->setText(tr("正在打开相机…"));
        }
        break;
    case CameraState::Stopping:
        videoLabel->clear();
        videoLabel->setText(tr("正在关闭相机…"));
        if (!isRecording) {
            ui->label_8->setText(tr("正在关闭相机…"));
        }
        break;
    case CameraState::Idle:
    case CameraState::Running:
        if (!isRecording) {
            ui->label_8->clear();
        }
        break;
    }
}

void MainWindow::startCamera(bool isLeft)
{
    const CameraState state = isLeft ? cameraStateLeft : cameraStateRight;
    if (state == CameraState::Starting || state == CameraState::Running) {
        QMessageBox::warning(this, tr("警告"),
                             isLeft ? tr("左侧摄像头已经在运行！") : tr("右侧摄像头已经在运行！"));
        return;
    }
    if (state == CameraState::Stopping) {
        QMessageBox::information(this, tr("提示"), tr("相机正在关闭，请稍候再试。"));
        return;
    }

    QComboBox *combo = isLeft ? ui->comboBox_left : ui->comboBox_right;
    const int cameraIndex = combo->currentIndex();
    if (cameraIndex < 0) {
        QMessageBox::critical(this, tr("错误"), tr("没有可用的摄像头设备！"));
        return;
    }

    auto *thread = new QThread(this);
    auto *worker = new CameraWorker(cameraIndex, isLeft);
    worker->moveToThread(thread);

    connect(thread, &QThread::started, worker, &CameraWorker::process);

    const QPointer<CameraWorker> workerGuard(worker);
    const auto frames = worker->frameBuffer();
    connect(worker, &CameraWorker::frameAvailable, this,
            [this, isLeft, workerGuard, frames]() {
        if (!workerGuard) {
            return;
        }
        // 必须先取走，否则 LatestFrameBuffer 会一直处于 pending，后续帧不再通知。
        const QImage frame = frames->take();
        if (frame.isNull()) {
            return;
        }
        if (isLeft) {
            if (cameraStateLeft == CameraState::Starting) {
                setCameraState(true, CameraState::Running); // 首帧到达 = 打开完成
                updateCameraUi(true);
            }
            updateLeftFrame(frame);
        } else {
            if (cameraStateRight == CameraState::Starting) {
                setCameraState(false, CameraState::Running);
                updateCameraUi(false);
            }
            updateRightFrame(frame);
        }
    }, Qt::QueuedConnection);

    // 原始灰度帧单独一路：只用于亮度采样，不参与显示。
    if (isLeft) {
        const auto grayFrames = worker->grayFrameBuffer();
        connect(worker, &CameraWorker::grayFrameAvailable, this,
                [this, workerGuard, grayFrames]() {
            if (!workerGuard) {
                return;
            }
            const QImage gray = grayFrames->take();
            if (!gray.isNull()) {
                lastLeftGrayFrame = gray;
            }
        }, Qt::QueuedConnection);
    }

    connect(worker, &CameraWorker::error, this, &MainWindow::handleCameraError);
    connect(worker, &CameraWorker::finished, thread, &QThread::quit);
    connect(worker, &CameraWorker::finished, worker, &CameraWorker::deleteLater);
    // 收尾只在这里做：等待线程真正结束 → 删除 QThread → 清空指针 → 恢复界面。
    connect(worker, &CameraWorker::finished, this, [this, isLeft]() {
        onCameraWorkerFinished(isLeft);
    });

    if (isLeft) {
        thread_left = thread;
        worker_left = worker;
        worker->setFalseColor(FalseColorSwitch_left); // 初始化伪彩状态
    } else {
        thread_right = thread;
        worker_right = worker;
    }

    setCameraState(isLeft, CameraState::Starting);
    updateCameraUi(isLeft);
    thread->start();
}

void MainWindow::stopCamera(bool isLeft)
{
    const CameraState state = isLeft ? cameraStateLeft : cameraStateRight;
    QLabel *videoLabel = isLeft ? ui->videoLabel_left : ui->videoLabel_right;

    if (state == CameraState::Idle) {
        videoLabel->clear();
        videoLabel->setText(tr("视频已关闭"));
        return;
    }
    if (state == CameraState::Stopping) {
        return; // 已经在关了，重复点击直接忽略
    }

    // 只发停止请求，不在这里置空指针：线程可能还阻塞在 cap.open() 里，
    // 等它真正结束后由 onCameraWorkerFinished() 统一收尾。
    if (isLeft) {
        if (worker_left) {
            worker_left->setRunning(false);
        }
    } else {
        if (worker_right) {
            worker_right->setRunning(false);
        }
    }

    setCameraState(isLeft, CameraState::Stopping);
    updateCameraUi(isLeft);
}

void MainWindow::onCameraWorkerFinished(bool isLeft)
{
    const CameraState previous = isLeft ? cameraStateLeft : cameraStateRight;

    shutdownCamera(isLeft); // 等线程结束、删 QThread、清空指针

    setCameraState(isLeft, CameraState::Idle);
    updateCameraUi(isLeft);

    if (previous == CameraState::Starting || previous == CameraState::Stopping) {
        // 没能正常出图（取消打开或打开失败），恢复到"已关闭"的初始外观。
        QLabel *videoLabel = isLeft ? ui->videoLabel_left : ui->videoLabel_right;
        videoLabel->clear();
        videoLabel->setText(tr("视频已关闭"));
    }

    // 停止/出错时清掉这一路的标记：否则十字和读数会留在"视频已关闭"的画面上。
    resetMarker(isLeft);

    // 同时丢弃该路的缓存帧，避免之后打开全屏时又显示一张冻结的旧画面。
    if (isLeft) {
        lastLeftFrame = QImage();
        lastLeftGrayFrame = QImage();
        lastDisplayedLeftFrame = QImage();
    } else {
        lastRightFrame = QImage();
    }

    // 全屏正在显示这一路时一并关掉，避免停在一张不再更新的画面上。
    if (fullScreenPreview && fullScreenPreview->isVisible()
        && fullScreenShowsLeft == isLeft) {
        fullScreenPreview->close();
    }
}

// 等待并销毁某一路的相机线程。调用后该路回到"没有线程"的状态。
void MainWindow::shutdownCamera(bool isLeft)
{
    QThread *thread = isLeft ? thread_left : thread_right;

    if (thread) {
        // 不能只依赖"finished → quit"那个排队连接：它要等 GUI 事件循环派发，
        // 而我们马上要在同一个线程里 wait()，会把派发挡在后面（曾导致 5s 超时后 terminate）。
        // quit() 是线程安全的，直接调一次即可确保事件循环退出。
        thread->quit();

        // finished 已经发出，正常情况下 wait() 立即返回；真卡死则兜底 terminate，
        // 否则 QThread 对象在运行中被销毁会 qFatal（就是之前那个 0xC0000409）。
        if (thread->isRunning() && !thread->wait(kCameraThreadShutdownWaitMs)) {
            qWarning() << "camera thread did not stop in time, terminating:"
                       << (isLeft ? "left" : "right");
            thread->terminate();
            thread->wait(1000);
        }
        delete thread;
    }

    // 线程已结束。若 worker 的 deleteLater 没来得及执行，这里兜底删除，
    // 确保 cv::VideoCapture 被释放——否则相机设备会一直被占用，下次打不开。
    CameraWorker *worker = isLeft ? worker_left.data() : worker_right.data();
    if (worker) {
        delete worker;
    }

    if (isLeft) {
        thread_left = nullptr;
        worker_left = nullptr;
    } else {
        thread_right = nullptr;
        worker_right = nullptr;
    }
}

void MainWindow::on_color_switch_clicked()
{
    FalseColorSwitch_left = !FalseColorSwitch_left;
    // 如果工作线程已创建，则通知它更新状态
    if (worker_left) {
        worker_left->setFalseColor(FalseColorSwitch_left);
    }
    qDebug() << "伪色彩按钮点击, 左侧伪彩状态: " << (FalseColorSwitch_left ? "开启" : "关闭");
}

void MainWindow::on_Capture_clicked()
{
    const QPixmap* pixmap_left = ui->videoLabel_left->pixmap();
    const QPixmap* pixmap_right = ui->videoLabel_right->pixmap();
    const bool hasLeftImage = pixmap_left && !pixmap_left->isNull();
    const bool hasRightImage = pixmap_right && !pixmap_right->isNull();

    if (!hasLeftImage && !hasRightImage) {
        if (!isRecording) {
            ui->label_8->setText(tr("未找到可拍照的画面"));
            QTimer::singleShot(2000, this, [this]() {
                if (!isRecording) {
                    ui->label_8->clear();
                }
            });
        }
        return;
    }

    ensureStorageDirectories();
    const QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    QString defaultPrefix = "capture_";
    if (hasLeftImage && !hasRightImage) {
        defaultPrefix = "left_";
    } else if (!hasLeftImage && hasRightImage) {
        defaultPrefix = "right_";
    }

    QString selectedFile = QFileDialog::getSaveFileName(
        this,
        tr("选择图片保存位置"),
        QDir(imageDirectory()).filePath(defaultPrefix + timestamp + ".jpg"),
        tr("JPEG 图像 (*.jpg *.jpeg)"));
    if (selectedFile.isEmpty()) {
        return;
    }
    if (QFileInfo(selectedFile).suffix().isEmpty()) {
        selectedFile += ".jpg";
    }

    QString leftFile = selectedFile;
    QString rightFile = selectedFile;
    if (hasLeftImage && hasRightImage) {
        const QFileInfo selectedInfo(selectedFile);
        const QString basePath = QDir(selectedInfo.absolutePath())
                                     .filePath(selectedInfo.completeBaseName());
        const QString extension = "." + selectedInfo.suffix();
        leftFile = basePath + "_left" + extension;
        rightFile = basePath + "_right" + extension;
    }

    bool saved = true;
    if (hasLeftImage) {
        saved = pixmap_left->save(leftFile, "JPG") && saved;
    }
    if (hasRightImage) {
        saved = pixmap_right->save(rightFile, "JPG") && saved;
    }

    if (!saved) {
        QMessageBox::critical(this, tr("错误"),
                              tr("图片保存失败，请检查路径是否可写。"));
    }
    if (!isRecording) {
        if (saved) {
            ui->label_8->setText(tr("拍照成功"));
        }
        QTimer::singleShot(2000, this, [this]() {
            if (!isRecording) {
                ui->label_8->clear();
            }
        });
    }
}

void MainWindow::startVideoWriterThread(const QString &videoPath, int width, int height, double fps, int fourcc)
{
    videoWriterThread = new QThread(this);
    videoWriterWorker = new VideoWriterWorker(videoPath, width, height, fps, fourcc);
    videoWriterWorker->moveToThread(videoWriterThread);

    connect(videoWriterThread, &QThread::started, videoWriterWorker, &VideoWriterWorker::init);
    connect(videoWriterWorker, &VideoWriterWorker::finished, videoWriterThread, &QThread::quit);
    connect(videoWriterWorker, &VideoWriterWorker::finished, videoWriterWorker, &VideoWriterWorker::deleteLater);
    connect(videoWriterThread, &QThread::finished, videoWriterThread, &QThread::deleteLater);
    connect(videoWriterWorker, &VideoWriterWorker::error, this, [this](const QString &err) {
        QMessageBox::critical(this, tr("录制错误"), err);
        isRecording = false;
        recordDurationTimer->stop();
        recordFrameTimer->stop();
        recordedFrameCount = 0;
        ui->label_8->setText(tr("录制出错"));
    });

    videoWriterThread->start();
}

void MainWindow::stopVideoWriterThread()
{
    if (videoWriterWorker) {
        QMetaObject::invokeMethod(videoWriterWorker, "stop", Qt::BlockingQueuedConnection);
    }
    if (videoWriterThread && videoWriterThread->isRunning()) {
        videoWriterThread->quit();
        videoWriterThread->wait(3000);
    }
    videoWriterThread = nullptr;
    videoWriterWorker = nullptr;
}

void MainWindow::enqueueRecordingFrames(int targetFrameCount)
{
    if (!isRecording || !videoWriterWorker || lastLeftFrame.isNull()
            || targetFrameCount <= recordedFrameCount) {
        return;
    }

    const int frameBatchCount = targetFrameCount - recordedFrameCount;
    const bool invoked = QMetaObject::invokeMethod(
        videoWriterWorker,
        "writeFrames",
        Qt::QueuedConnection,
        Q_ARG(QImage, lastLeftFrame.copy()),
        Q_ARG(int, frameBatchCount));
    if (invoked) {
        recordedFrameCount = targetFrameCount;
    }
}

void MainWindow::on_pushButtonRecordVideoStart_clicked()
{
    if (isRecording) {
        QMessageBox::warning(this, tr("警告"), tr("视频录制已在进行中！"));
        return;
    }

    if (cameraStateLeft != CameraState::Running || !worker_left) {
        QMessageBox::critical(this, tr("错误"), tr("请先启动左侧摄像头！"));
        return;
    }

    if (lastLeftFrame.isNull()) {
        QMessageBox::critical(this, tr("错误"), tr("未检测到视频流！"));
        return;
    }

    // 根据下拉框选择决定扩展名和 fourcc
    QString formatKey = comboBoxVideoFormat->currentData().toString();
    QString extension;
    int fourcc;
    if (formatKey == "avi_mjpg") {
        extension = ".avi";
        fourcc = cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
    } else {
        extension = ".mp4";
        fourcc = cv::VideoWriter::fourcc('m', 'p', '4', 'v');
    }

    ensureStorageDirectories();
    QString videoDir = videoDirectory();
    if (!QDir(videoDir).exists()) {
        QMessageBox::critical(this, tr("错误"), tr("无法创建视频保存目录：\n%1").arg(videoDir));
        return;
    }

    // 生成文件名（带时间戳）
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss");
    pendingVideoSavePath = QDir(videoDir).filePath("video_" + timestamp + extension);
    currentVideoPath = QDir(videoDir).filePath(".recording_" + timestamp + extension);

    // 获取视频尺寸（使用原始帧尺寸）
    int frameWidth = lastLeftFrame.width();
    int frameHeight = lastLeftFrame.height();

    // Keep a stable 30 fps output timeline; frames are sampled by elapsed wall-clock time.
    double outputFps = kVideoOutputFps;

    startVideoWriterThread(currentVideoPath, frameWidth, frameHeight, outputFps, fourcc);

    isRecording = true;
    recordedFrameCount = 0;
    recordElapsedTimer.start();
    enqueueRecordingFrames(1);
    recordFrameTimer->start();
    recordDurationTimer->start(1000);
    ui->label_8->setText(tr("录制中 00:00:00"));
    qDebug() << "开始录制视频: " << currentVideoPath;
}

void MainWindow::on_pushButtonRecordVideoEnd_clicked()
{
    if (!isRecording) {
        QMessageBox::warning(this, tr("警告"), tr("当前没有正在录制的视频！"));
        return;
    }

    // Complete the output timeline before closing the writer. At 30 fps, the
    // resulting media duration follows the actual recording time within one frame.
    recordFrameTimer->stop();
    const qint64 elapsedMs = recordElapsedTimer.elapsed();
    enqueueRecordingFrames(qMax(1, qRound(elapsedMs * kVideoOutputFps / 1000.0)));
    recordDurationTimer->stop();

    // 计算最终时长
    qint64 elapsed = elapsedMs / 1000;
    int h = elapsed / 3600;
    int m = (elapsed % 3600) / 60;
    int s = elapsed % 60;
    QString durationStr = QString("%1:%2:%3")
                          .arg(h, 2, 10, QChar('0'))
                          .arg(m, 2, 10, QChar('0'))
                          .arg(s, 2, 10, QChar('0'));

    // 停止视频写入线程
    stopVideoWriterThread();
    isRecording = false;
    recordedFrameCount = 0;

    QString extension = QFileInfo(pendingVideoSavePath).suffix().toLower();
    QString filter = tr("MP4 Video (*.mp4)");
    if (extension == "avi") {
        filter = tr("AVI Video (*.avi)");
    }

    QString finalVideoPath = QFileDialog::getSaveFileName(
        this,
        tr("保存录制视频"),
        pendingVideoSavePath,
        filter);
    if (finalVideoPath.isEmpty()) {
        finalVideoPath = pendingVideoSavePath;
    }
    if (!extension.isEmpty()
            && QFileInfo(finalVideoPath).suffix().compare(extension, Qt::CaseInsensitive) != 0) {
        const QFileInfo selectedInfo(finalVideoPath);
        QString baseName = selectedInfo.completeBaseName();
        if (baseName.isEmpty()) {
            baseName = selectedInfo.fileName();
        }
        finalVideoPath = QDir(selectedInfo.absolutePath())
                             .filePath(baseName + "." + extension);
    }

    if (finalVideoPath != currentVideoPath && QFileInfo::exists(finalVideoPath)) {
        QFile::remove(finalVideoPath);
    }
    if (finalVideoPath != currentVideoPath) {
        if (!QFile::rename(currentVideoPath, finalVideoPath)) {
            if (!QFile::copy(currentVideoPath, finalVideoPath)) {
                QMessageBox::critical(this, tr("保存失败"),
                                      tr("无法保存视频到：\n%1").arg(finalVideoPath));
                finalVideoPath = currentVideoPath;
            } else {
                QFile::remove(currentVideoPath);
            }
        }
    }
    currentVideoPath = finalVideoPath;

    ui->label_8->setText(tr("录制完成 %1").arg(durationStr));
    qDebug() << "视频录制完成: " << currentVideoPath << " 时长: " << durationStr;

    // 3秒后清除提示信息
    QTimer::singleShot(3000, this, [=]() {
        if (!isRecording) {
            ui->label_8->clear();
        }
    });

    QMessageBox::information(this, tr("提示"),
                            tr("视频已保存至：\n%1\n录制时长：%2")
                                .arg(currentVideoPath, durationStr));
}

// 已删除原来的 writeFrameToVideo 函数，改用线程方式

void MainWindow::updateDevices()
{
    QStringList serialNamePort;
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        serialNamePort << info.portName();
    }
    if (serialNamePort != currentSerialPorts) {
        currentSerialPorts = serialNamePort;
        ui->camSerialCb->clear();
        ui->camSerialCb->addItems(serialNamePort);
    }
    QStringList cameraNamePort;
    QList<QCameraInfo> cameraInfos = QCameraInfo::availableCameras();
    cameraNameToDeviceMap.clear();
    for (int i = 0; i < cameraInfos.size(); ++i) {
        QString cameraName = tr("USB摄像头 %1").arg(i);
        cameraNamePort << cameraName;
        cameraNameToDeviceMap[cameraName] = cameraInfos[i].deviceName();
    }
    if (cameraNamePort != currentCameraDevices) {
        currentCameraDevices = cameraNamePort;
        ui->comboBox_left->clear();
        ui->comboBox_left->addItems(cameraNamePort);
        ui->comboBox_right->clear();
        ui->comboBox_right->addItems(cameraNamePort);
    }
}

void MainWindow::on_pushButton_BlindDetection_clicked()
{
    QMessageBox::information(this, tr("提示"),
                             tr("请在单线程模式下使用此功能，或等待多线程版本适配。"));
}

void MainWindow::on_pushButton_BlindElementCorrection_clicked() {
    if (mask.empty()) {
        QMessageBox::critical(this, tr("通知"), tr("请先采集盲元位置"));
        return;
    }
    CompensatedSwitch = !CompensatedSwitch;
    // 多线程模式下通知worker（暂未实现）
}

void MainWindow::detectDeadPixels(const cv::Mat &frame, cv::Mat &mask, double threshold)
{
    for (int i = 0; i < frame.rows; ++i) {
        for (int j = 0; j < frame.cols; ++j) {
            if (frame.at<uchar>(i, j) > threshold) {
                mask.at<uchar>(i, j) = 255;
            }
        }
    }
}

void MainWindow::ValueChanged(int val)
{
    setExposureRawValue(val, true);
}

void MainWindow::on_wrtConfigBt_clicked()
{
    QByteArray data;
    unsigned char a = 0;
    data.append(static_cast<char>(0xAA));
    if (ui->LowGainRb->isChecked()) { a = 0x0c; }
    else if (ui->MedGainRb->isChecked()) { a = 0x04; }
    else if (ui->HignGainRb->isChecked()) { a = 0x00; }
    else { a = 0xdc; }
    if (ui->horiFilp->isChecked()) { }
    else if (ui->vertlFilp->isChecked()){ a = a | 0x03; }
    if(ui->SW_CDS->checkState()) {
      a = a | 0x10;
      qDebug() <<"open CDS" ;
    }
    data.append(a);
    data.append(static_cast<char>(0xC0));
    data.append(static_cast<char>(0x4E));
    data.append(static_cast<char>(0xBB));
    data.append(static_cast<char>(0xBB));
    if (writeSerialCommand(data, tr("写入相机配置"), true)) {
        showStatusMessage(tr("相机配置命令已发送"));
    }
}

void MainWindow::on_openCOMBt_clicked()
{
    if (ui->camSerialCb->currentText().isEmpty()) {
        QMessageBox::warning(this, tr("通知"), tr("未检测到可用串口"));
        return;
    }

    if (serialPort->isOpen()) {
        serialPort->close();
        temperatureValid = false;
        temperatureLastUpdate.invalidate();
        ui->label_7->setText(tr("温度未更新"));
    }

    serialPort->setPortName(ui->camSerialCb->currentText());
    serialPort->setBaudRate(QSerialPort::Baud115200);
    serialPort->setDataBits(QSerialPort::Data8);
    serialPort->setStopBits(QSerialPort::OneStop);
    serialPort->setParity(QSerialPort::NoParity);
    if(serialPort->open(QIODevice::ReadWrite)) {
        serialPort->setDataTerminalReady(true);
        serialPort->setRequestToSend(true);
        serialPort->setReadBufferSize(1024);
        serialRxBuffer.clear();
        temperatureValid = false;
        temperatureLastUpdate.invalidate();
        ui->label_7->setText(tr("等待温度数据..."));
        showStatusMessage(tr("已连接相机串口：%1").arg(serialPort->portName()));
        QMessageBox::information(this, tr("通知"), tr("已连接相机"));
    } else {
        const QString message = tr("连接失败：%1").arg(serialPort->errorString());
        showStatusMessage(message, 5000);
        QMessageBox::critical(this, tr("通知"), message);
    }
}

void MainWindow::handleSerialError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError || !serialPort) {
        return;
    }

    const QString message = tr("串口错误：%1").arg(serialPort->errorString());
    showStatusMessage(message, 5000);
    qWarning() << message << error;
}

void MainWindow::readSerialData()
{
    const QByteArray data = serialPort->readAll();
    if (data.isEmpty()) {
        return;
    }

    serialRxBuffer.append(data);
    if (serialRxBuffer.size() > 512) {
        serialRxBuffer = serialRxBuffer.right(512);
    }

    // 结尾若是"半个数字"（例如先到 "23"、下一包才补 ".6"），先留到下次，
    // 免得把半截当成读数；已经解析过的数据会从缓冲区移除，同一个数字不会被重复使用。
    int cut = serialRxBuffer.size();
    while (cut > 0) {
        const char c = serialRxBuffer.at(cut - 1);
        if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
            --cut;
        } else {
            break;
        }
    }
    if (cut == 0) {
        return; // 整段都还没结束，等后续字节
    }

    const QByteArray complete = serialRxBuffer.left(cut);
    serialRxBuffer = serialRxBuffer.mid(cut);
    if (serialRxBuffer.size() > 64) {
        serialRxBuffer = serialRxBuffer.right(64);
    }

    QString text = QString::fromUtf8(complete);
    if (text.trimmed().isEmpty()) {
        text = QString::fromLocal8Bit(complete);
    }

    static const QRegularExpression temperaturePattern("(-?\\d+(?:\\.\\d+)?)");
    const QRegularExpressionMatch match = temperaturePattern.match(text);
    if (match.hasMatch()) {
        ui->label_7->setText(QString("%1 °C").arg(match.captured(1)));
        temperatureLastUpdate.restart();
        temperatureValid = true;
    }
    // 没有数字时不再把十六进制串写进温度标签，避免和真实读数混淆，只留在日志里。

    qDebug() << "Serial RX:" << data.toHex(' ') << text;
}

// 串口一段时间没有新数据时，把"当前温度"改成未更新，避免一直挂着旧值。
void MainWindow::checkTemperatureFreshness()
{
    if (!temperatureValid || !temperatureLastUpdate.isValid()) {
        return;
    }
    if (temperatureLastUpdate.elapsed() <= kTemperatureStaleMs) {
        return;
    }
    temperatureValid = false;
    ui->label_7->setText(tr("温度未更新"));
}

void MainWindow::on_openTEC_clicked()
{
    QByteArray data;
    data.append(static_cast<char>(0xDD));
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0xEE));
    if (writeSerialCommand(data, tr("开启TEC制冷"), true)) {
        showStatusMessage(tr("开启TEC制冷命令已发送"));
        setTecControlsTemporarilyDisabled();
    }
}

void MainWindow::on_closeTEC_clicked()
{
    QByteArray data;
    data.append(static_cast<char>(0xDD));
    data.append(static_cast<char>(0x11));
    data.append(static_cast<char>(0x11));
    data.append(static_cast<char>(0x11));
    data.append(static_cast<char>(0x11));
    data.append(static_cast<char>(0xEE));
    if (writeSerialCommand(data, tr("关闭TEC制冷"), true)) {
        showStatusMessage(tr("关闭TEC制冷命令已发送"));
        setTecControlsTemporarilyDisabled();
    }
}

// “全屏显示”：把当前正在看的那一路（InGaAs / 可见光）放大到整屏。
void MainWindow::on_showFullScreenImage_clicked()
{
    const bool showLeft = (ui->cameraTabWidget->currentIndex() == 0);
    const QImage &displayFrame = showLeft ? lastDisplayedLeftFrame : lastRightFrame;
    const QImage &rawFrame = showLeft ? leftMeasurementFrame() : lastRightFrame;
    if (displayFrame.isNull()) {
        QMessageBox::information(this, tr("提示"), tr("请先打开相机，再使用全屏显示。"));
        return;
    }

    fullScreenShowsLeft = showLeft;
    if (!fullScreenPreview) {
        fullScreenPreview = new FullScreenPreviewDialog(this);
    }
    fullScreenPreview->setFitMode(fitMode);
    fullScreenPreview->showFrame(displayFrame, rawFrame);
    fullScreenPreview->showFullScreen();
    fullScreenPreview->raise();
    fullScreenPreview->activateWindow();
}

void MainWindow::on_pushButton_clicked() {}

void MainWindow::on_startDataTransBt_clicked() {}

void MainWindow::on_endDataTransBt_clicked() {}
