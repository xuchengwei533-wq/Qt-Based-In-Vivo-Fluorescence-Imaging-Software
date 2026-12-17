#include "studio_window.h"
#include "camera_pane.h"
#include "capture_panel.h"
#include "motion_panel.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QKeyEvent>
#include <QScreen>
#include <QStandardPaths>

namespace studio::ui {

StudioWindow::StudioWindow(LaunchOptions options)
    : discover_(options.discover), worker_(new MotionService)
{
    setObjectName("studioWindow");
    setWindowTitle("InGaAs Studio  ·  上海理工大学");
    setMinimumSize(1056,660);
    if (options.storage.isEmpty())
        options.storage = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
                              .filePath("InGaAs Studio");
    auto *root = new QWidget;
    root->setObjectName("workspace");
    auto *layout = stack(root,0,0);
    layout->addWidget(toolbar());
    auto *workspace = line(0);
    motor_ = new MotionPanel(worker_);
    workspace->addWidget(motor_);
    workspace->addWidget(imaging(options.storage),1);
    layout->addLayout(workspace,1);
    setCentralWidget(root);
    qRegisterMetaType<MotionState>();
    qRegisterMetaType<MotionSettings>();
    qRegisterMetaType<DigitalIO>();
    qRegisterMetaType<Capture>();
    controller_.setObjectName("ZMC404");
    worker_->moveToThread(&controller_);
    connect(&controller_, &QThread::finished, worker_, &QObject::deleteLater);
    controller_.start();
    bind();
    qApp->installEventFilter(this);
    const auto available = screen()->availableGeometry().size();
    resize(qBound(1056,available.width()-72,1550),qBound(660,available.height()-76,960));
    chooseView(0);
    clock_.start(400);
    if (options.demo) toggleDemo();
    else {
        refreshDevices();
        log("已就绪。连接设备，或选择离线演示。");
    }
}

StudioWindow::~StudioWindow()
{
    qApp->removeEventFilter(this);
    clock_.stop();
    if (!shutDown_) worker_->requestStop(true);
    controller_.quit();
    controller_.wait();
}

QWidget *StudioWindow::toolbar()
{
    auto *bar = panel("bar");
    bar->setObjectName("toolbar");
    bar->setFixedHeight(76);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(12,0,22,0);
    layout->setSpacing(10);
    auto *logo = label({});
    logo->setObjectName("universityLogo");
    logo->setAccessibleName("上海理工大学");
    logo->setToolTip("上海理工大学 · University of Shanghai for Science and Technology");
    const QPixmap original(":/studio/usst.png");
    logo->setFixedSize(original.size().scaled(195,66,Qt::KeepAspectRatio));
    logo->setScaledContents(true);
    logo->setPixmap(original);
    layout->addWidget(logo,0,Qt::AlignVCenter);
    auto *rule = divider(Qt::Vertical);
    rule->setFixedHeight(33);
    layout->addWidget(rule);
    layout->addSpacing(5);
    layout->addWidget(label("InGaAs Studio","brand"));
    demoTag_ = label("离线演示","demo");
    demoTag_->setObjectName("demoIndicator");
    layout->addWidget(demoTag_,0,Qt::AlignVCenter);
    layout->addStretch();
    demoButton_ = button("离线演示","plain",Glyph::Demo);
    demoButton_->setObjectName("demoToggle");
    refresh_ = button("刷新设备","plain",Glyph::Refresh,"刷新相机和串口列表");
    refresh_->setObjectName("refreshDevices");
    record_ = button("录像","plain",Glyph::Record);
    record_->setObjectName("recordVideo");
    photo_ = button("拍照","primary",Glyph::Camera);
    photo_->setObjectName("takePhoto");
    for (auto *item : {demoButton_,refresh_,record_,photo_}) {
        item->setProperty("toolbar",true);
        item->setMinimumWidth(item == photo_ ? 85 : 74);
        layout->addWidget(item);
    }
    return bar;
}

QWidget *StudioWindow::imaging(const QString &storage)
{
    auto *container = new QWidget;
    auto *content = stack(container,0,14);
    content->setContentsMargins(20,14,20,12);
    auto *heading = line();
    heading->addWidget(label("实时预览","title"));
    clockText_ = label({},"warning");
    heading->addWidget(clockText_);
    heading->addStretch();
    view_ = new Segments({"双画面","红外","可见光"});
    view_->setObjectName("viewMode");
    view_->setFixedWidth(234);
    heading->addWidget(view_);
    content->addLayout(heading);

    auto *sources = line(14);
    for (int i : {0,1}) {
        panes_[i] = new CameraPane(i,capture_.source(i));
        sources->addWidget(panes_[i],1);
    }
    content->addLayout(sources,1);
    settings_ = new CapturePanel(storage);
    settings_->setFixedHeight(178);
    content->addWidget(settings_);
    auto *footer = line(10);
    notification_ = label({},"muted");
    notification_->setObjectName("notification");
    notification_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    footer->addWidget(notification_,1);
    footer->addWidget(label("单击测点   ·   拖动框选   ·   右击清除","footnote"));
    content->addLayout(footer);
    return container;
}

void StudioWindow::bind()
{
    connect(&clock_, &QTimer::timeout, this, &StudioWindow::tick);
    connect(&media_, &QMediaDevices::videoInputsChanged, this, [this] {
        if (!demo_ && !closing_ && discover_) refreshDevices();
    });
    connect(demoButton_, &QPushButton::clicked, this, &StudioWindow::toggleDemo);
    connect(photo_, &QPushButton::clicked, this, [this] {
        if (inSequence() || closing_ || leavingDemo_) return;
        capture_.capture(0,settings_->channels(),settings_->folder());
        updateControls();
    });
    connect(record_, &QPushButton::clicked, this, &StudioWindow::toggleRecording);
    connect(view_, &Segments::changed, this, &StudioWindow::chooseView);
    connect(refresh_, &QPushButton::clicked, this, [this] {
        refreshDevices();
        log(QString("已刷新设备，检测到 %1 路视频输入").arg(devices_.size()));
    });
    connect(settings_, &CapturePanel::message, this, &StudioWindow::log);
    connect(settings_, &CapturePanel::changed, this, &StudioWindow::updateControls);
    connect(settings_, &CapturePanel::processingChanged, panes_[0], &CameraPane::setProcessing);
    connect(motor_, &MotionPanel::connectionBusy, this, &StudioWindow::updateControls);
    connect(motor_, &MotionPanel::message, this, &StudioWindow::log);
    connect(motor_, &MotionPanel::programRequested, this, &StudioWindow::startProgram);
    connect(motor_, &MotionPanel::stopRequested, this, &StudioWindow::stopSequence);
    connect(worker_, &MotionService::stateChanged, this, &StudioWindow::showMotion);
    connect(worker_, &MotionService::commandFinished, this, [this](quint64 id) {
        if (id != awaitingProgram_) return;
        awaitingProgram_ = 0;
        showMotion(state_);
    });
    connect(worker_, &MotionService::disconnected, this, &StudioWindow::disconnected);
    connect(worker_, &MotionService::captureRequested, this, [this](quint64 ticket, Capture mode) {
        if (closing_ || leavingDemo_ || cancelling_ || !workflowActive_) return;
        capture_.capture(ticket,mode,sequenceFolder_);
        updateControls();
    });
    connect(worker_, &MotionService::captureCancelled, &capture_, &CaptureService::cancel);
    connect(&capture_, &CaptureService::message, this, &StudioWindow::log);
    connect(&capture_, &CaptureService::captureFinished, this, &StudioWindow::savePhoto);
    connect(&capture_, &CaptureService::videoReady, this, &StudioWindow::saveVideo);
    connect(&capture_, &CaptureService::recordingChanged, this, [this](bool on) {
        if (on) {
            recordingTime_.start();
            log(capture_.recordingChannel() == 0 ? "正在录制红外视频" : "正在录制可见光视频");
        }
        record_->setIcon(symbol(on ? Glyph::Stop : Glyph::Record,QColor("#e33d3b")));
        record_->setText(on ? "结束录像" : "录像");
        clockText_->setVisible(on);
        tick();
        finishClose();
    });
    for (int channel : {0,1}) {
        auto &video = capture_.source(channel);
        connect(panes_[channel], &CameraPane::activate, this, &StudioWindow::activate);
        connect(panes_[channel], &CameraPane::expand, this, [this](int selected) {
            view_->select(view_->index() == selected+1 ? 0 : selected+1);
        });
        connect(&video, &VideoSource::stateChanged, this, [this,channel] {
            if (!capture_.source(channel).active() && workflowActive_
                && includesChannel(required_,channel) && !closing_ && !cancelling_) {
                motor_->stop();
                log("任务所需相机已关闭，组合动作已中止");
            }
            updateControls();
        });
        connect(&video, &VideoSource::error, this, [this,channel](const QString &error) {
            log((channel ? "可见光相机：" : "红外相机：") + error);
        });
    }
}

void StudioWindow::refreshDevices()
{
    if (!demo_ && discover_) devices_ = QMediaDevices::videoInputs();
    else devices_.clear();
    for (int i : {0,1}) {
        auto &source = capture_.source(i);
        if (!demo_ && source.active()) {
            bool present = false;
            for (const auto &device : devices_) present |= source.deviceId() == device.id();
            if (!present) {
                source.stop();
                log(i ? "可见光相机已移除" : "红外相机已移除");
            }
        }
        panes_[i]->listDevices(devices_,demo_);
    }
    settings_->listPorts(demo_);
    updateControls();
}

void StudioWindow::toggleDemo()
{
    if (closing_ || leavingDemo_ || motor_->busyConnecting() || capture_.recording()
        || capture_.capturing() || inSequence()) return;
    if (demo_) {
        leavingDemo_ = true;
        cancelling_ = true;
        updateControls();
        worker_->requestStop(true);
        return;
    }
    if (state_.online || settings_->serialConnected() ||
        capture_.source(0).active() || capture_.source(1).active()) {
        log("请先断开真实控制卡、相机与串口");
        return;
    }
    demo_ = true;
    refreshDevices();
    motor_->setDemo(true);
    for (int i : {0,1}) capture_.source(i).startSimulation();
    log("离线演示使用模拟控制卡与测试图，文件带 DEMO 标记。");
    updateControls();
}

void StudioWindow::activate(int channel)
{
    if (closing_ || leavingDemo_ || inSequence()) return;
    auto &source = capture_.source(channel);
    if (source.active()) {
        source.stop();
        log(channel ? "可见光预览已关闭" : "红外预览已关闭");
    } else if (demo_) {
        source.startSimulation();
    } else {
        const auto id = panes_[channel]->selectedId();
        if (!id.isEmpty() && id == capture_.source(1-channel).deviceId()) {
            log("这台相机已在另一路使用，请选择其他设备");
            return;
        }
        for (const auto &device : devices_) {
            if (id != device.id()) continue;
            log("正在打开 " + device.description());
            source.start(device);
            return;
        }
        log("未找到该相机，请刷新设备");
    }
    updateControls();
}

void StudioWindow::chooseView(int mode)
{
    for (int channel : {0,1}) {
        panes_[channel]->setVisible(mode == 0 || mode == channel+1);
        panes_[channel]->setExpanded(mode != 0);
    }
}

bool StudioWindow::inSequence() const
{
    return workflowActive_ || awaitingProgram_;
}

void StudioWindow::showMotion(const MotionState &state)
{
    state_ = state;
    motor_->present(state_);
    if (state.simulated && state.feedbackValid) {
        for (int i : {0,1})
            capture_.source(i).setStagePosition(state.axes[0].mm,state.axes[1].mm);
    }
    const bool active = state.activity == Activity::Move || state.activity == Activity::Settle
                     || state.activity == Activity::Capture;
    if (!active && !awaitingProgram_) {
        workflowActive_ = false;
        required_ = Capture::None;
    }
    updateControls();
}

void StudioWindow::startProgram(const Program &steps)
{
    if (closing_ || leavingDemo_ || inSequence() || !state_.ready()) return;
    const auto problem = validateProgram(steps);
    if (!problem.isEmpty()) { log(problem); return; }
    int mask = 0;
    for (const auto &step : steps) {
        mask |= static_cast<int>(step.capture);
        for (int i = 0; i < axisCount; ++i) {
            if (step.selected[i] && !state_.axes[i].enabled) {
                log("请先使能 " + axisName(i) + " 轴");
                return;
            }
        }
    }
    const auto required = static_cast<Capture>(mask);
    if (!capture_.available(required)) {
        log("请先开启组合所需的" + captureName(required) + "相机，等待画面出现");
        return;
    }
    if (capture_.capturing()) {
        log("图像正在保存，请稍后执行组合");
        return;
    }
    sequenceFolder_ = settings_->folder();
    if (mask && (sequenceFolder_.isEmpty()
        || !QDir().mkpath(QDir(sequenceFolder_).filePath("Image")))) {
        log("保存目录不可用，组合未启动");
        return;
    }
    required_ = required;
    workflowActive_ = true;
    cancelling_ = false;
    updateControls();
    awaitingProgram_ = worker_->submit([steps](auto &worker) { worker.execute(steps); });
}

void StudioWindow::stopSequence()
{
    cancelling_ = true;
    if (!state_.online) log("控制卡未连接，当前没有电机运动任务");
}

void StudioWindow::savePhoto(quint64 ticket, const QStringList &paths, const QString &error)
{
    if (!error.isEmpty()) log(error);
    else {
        settings_->addFiles(paths);
        emit filesSaved(paths);
        log(QString("已保存 %1 张照片  ·  %2").arg(paths.size()).arg(QFileInfo(paths.value(0)).fileName()));
    }
    if (ticket && !cancelling_ && !closing_ && !leavingDemo_) {
        worker_->submit([ticket,error](auto &worker) { worker.photoSaved(ticket,error); });
    }
    updateControls();
    finishClose();
}

void StudioWindow::saveVideo(const QString &path)
{
    settings_->addFiles({path});
    emit filesSaved({path});
    log("录像已保存  ·  " + QFileInfo(path).fileName());
}

void StudioWindow::toggleRecording()
{
    if (capture_.recording()) capture_.stopRecording();
    else if (!closing_ && !leavingDemo_ && !inSequence())
        capture_.startRecording(settings_->recordingChannel(),settings_->folder(),settings_->avi());
}

void StudioWindow::tick()
{
    if (capture_.recording() && recordingTime_.isValid()) {
        const auto seconds = recordingTime_.elapsed()/1000;
        clockText_->setText(QString("REC   %1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')));
    }
    updateControls();
}

void StudioWindow::updateControls()
{
    const bool locked = inSequence() || leavingDemo_ || closing_;
    const bool saving = capture_.capturing();
    const bool recording = capture_.recording();
    const bool devicesFree = !state_.online && !capture_.source(0).active()
                          && !capture_.source(1).active() && !settings_->serialConnected();
    demoTag_->setVisible(demo_);
    demoButton_->setText(demo_ ? "退出演示" : "离线演示");
    demoButton_->setEnabled((demo_ || devicesFree) && !locked && !saving && !recording
                            && !motor_->busyConnecting());
    demoButton_->setToolTip(demo_ ? "断开模拟设备，恢复真实设备选择"
                                 : "断开真实设备后，可运行模拟三轴与双路测试图");
    refresh_->setEnabled(!demo_ && !locked);
    photo_->setEnabled(!locked && !saving && capture_.available(settings_->channels()));
    photo_->setToolTip("保存" + captureName(settings_->channels()) + "新帧 (PNG)");
    record_->setEnabled(recording || (!locked && capture_.source(settings_->recordingChannel()).ready()));
    settings_->setLocked(locked,recording,saving);
    for (int i : {0,1}) panes_[i]->setLocked(locked || saving || capture_.recordingChannel() == i);
}

void StudioWindow::log(const QString &text)
{
    if (text.isEmpty()) return;
    lastMessage_ = text;
    settings_->log(text);
    showNotification();
    emit messageLogged(text);
}

void StudioWindow::showNotification()
{
    notification_->setToolTip(lastMessage_);
    setText(notification_,notification_->fontMetrics().elidedText(lastMessage_,Qt::ElideMiddle,
                                                              qMax(80,notification_->width())));
}

void StudioWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    showNotification();
}

bool StudioWindow::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && !key->isAutoRepeat()) {
            motor_->stop();
            return !QApplication::activeModalWidget();
        }
        if (key->key() == Qt::Key_F11 && !QApplication::activeModalWidget()) {
            isFullScreen() ? showNormal() : showFullScreen();
            return true;
        }
    } else if (event->type() == QEvent::WindowDeactivate && object == this) {
        motor_->releaseJog();
    } else if (event->type() == QEvent::ApplicationDeactivate
               || event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::UngrabMouse) {
        motor_->releaseJog();
    }
    return QMainWindow::eventFilter(object,event);
}

void StudioWindow::closeEvent(QCloseEvent *event)
{
    if (shutDown_) { event->accept(); return; }
    event->ignore();
    if (closing_) return;
    closing_ = true;
    cancelling_ = true;
    updateControls();
    motor_->setEnabled(false);
    worker_->requestStop(true);
    settings_->closePort();
    capture_.shutdown();
    log("正在确认电机停止和文件保存状态…");
}

void StudioWindow::disconnected(bool success)
{
    if (closing_) {
        if (!success) {
            closing_ = false;
            motor_->setEnabled(true);
            updateControls();
            log("控制卡尚未确认停止，窗口保持打开");
            return;
        }
        motionClosed_ = true;
        finishClose();
    } else if (leavingDemo_) {
        leavingDemo_ = false;
        if (success) {
            capture_.shutdown();
            demo_ = false;
            motor_->setDemo(false);
            refreshDevices();
            log("模拟设备已退出，真实设备需手动连接");
        } else log("模拟控制卡未断开");
        updateControls();
    }
}

void StudioWindow::finishClose()
{
    if (!closing_ || !motionClosed_ || capture_.capturing() || capture_.recording() || shutDown_) return;
    shutDown_ = true;
    QTimer::singleShot(0,this,[this] { close(); });
}
} // namespace studio::ui
