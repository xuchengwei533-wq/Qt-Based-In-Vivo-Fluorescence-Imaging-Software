#include "capture_panel.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QSerialPortInfo>
#include <QUrl>

namespace studio::ui {

CapturePanel::CapturePanel(const QString &folder) : folder_(folder)
{
    setProperty("role","card");
    setObjectName("capturePanel");
    auto *content = stack(this,14,10);
    auto *title = line();
    tabs_ = new Segments({"采集设置","红外参数","图像处理","最近文件","运行日志"});
    tabs_->setObjectName("captureTabs");
    tabs_->setFixedWidth(414);
    title->addWidget(tabs_);
    title->addStretch();
    serialStatus_ = new Status("串口未连接");
    title->addWidget(serialStatus_);
    temperature_ = label("— °C","strong");
    title->addWidget(temperature_);
    content->addLayout(title);
    pages_ = new QStackedWidget;
    pages_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    pages_->addWidget(fileSettings());
    pages_->addWidget(cameraSettings());
    pages_->addWidget(processingSettings());
    files_ = new QListWidget;
    files_->setObjectName("recentFiles");
    files_->setAlternatingRowColors(false);
    files_->setToolTip("双击查看文件");
    pages_->addWidget(files_);
    log_ = new QPlainTextEdit;
    log_->setObjectName("activityLog");
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(1000);
    log_->setMinimumHeight(74);
    pages_->addWidget(log_);
    content->addWidget(pages_,1);
    connect(tabs_, &Segments::changed, pages_, &QStackedWidget::setCurrentIndex);
    connect(files_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const QString path = item->data(Qt::UserRole).toString();
        if (!QFileInfo::exists(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            emit message("无法打开文件，请检查 " + path);
    });
    connect(&serial_, &CameraSerial::message, this, &CapturePanel::message);
    connect(&serial_, &CameraSerial::temperatureChanged, temperature_, &QLabel::setText);
    connect(&serial_, &CameraSerial::connectionChanged, this, [this] {
        updatePort();
        emit changed();
    });
    connect(&serial_, &CameraSerial::coolerReady, this, [this](bool ready) {
        coolerReady_ = ready;
        updatePort();
    });
    updatePort();
}

QWidget *CapturePanel::fileSettings()
{
    auto *page = new QWidget;
    auto *content = stack(page,0,8);
    auto *options = line(15);
    photo_ = new Segments({"红外","可见光","双路"},2);
    photo_->setObjectName("photoChannels");
    video_ = choice({"InGaAs 红外","可见光"});
    video_->setObjectName("videoChannel");
    format_ = choice({"MP4","AVI"});
    format_->setObjectName("videoFormat");
    options->addWidget(field("拍照通道",photo_),19);
    options->addWidget(field("录像通道",video_),13);
    options->addWidget(field("录像格式",format_),10);
    content->addLayout(options);
    auto *folder = line(8);
    folder->addWidget(label("保存目录","muted"));
    path_ = label({});
    path_->setObjectName("storagePath");
    path_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    path_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    folder->addWidget(path_,1);
    choose_ = button("更改","link");
    open_ = button("打开文件夹","tint",Glyph::Folder);
    folder->addWidget(choose_);
    folder->addWidget(open_);
    content->addLayout(folder);
    content->addStretch();
    connect(photo_, &Segments::changed, this, &CapturePanel::changed);
    connect(video_, &QComboBox::currentIndexChanged, this, &CapturePanel::changed);
    connect(choose_, &QPushButton::clicked, this, &CapturePanel::chooseDirectory);
    connect(open_, &QPushButton::clicked, this, [this] {
        if (folder_.isEmpty() || !QDir().mkpath(folder_) ||
            !QDesktopServices::openUrl(QUrl::fromLocalFile(folder_))) emit message("无法打开保存目录");
    });
    updateFolder();
    return page;
}

QWidget *CapturePanel::cameraSettings()
{
    auto *page = new QWidget;
    auto *content = stack(page,0,8);
    auto *transport = line(6);
    port_ = choice({});
    port_->setObjectName("serialPort");
    port_->setAccessibleName("相机串口");
    connect_ = button("连接串口","tint");
    connect_->setObjectName("serialConnect");
    exposure_ = number(10,0.020,300,3,0.1," ms");
    exposure_->setObjectName("exposure");
    expose_ = button("写入曝光");
    transport->addWidget(port_,10);
    transport->addWidget(connect_);
    transport->addSpacing(6);
    transport->addWidget(label("曝光","muted"));
    transport->addWidget(exposure_,10);
    transport->addWidget(expose_);
    content->addLayout(transport);
    auto *params = line(7);
    gain_ = choice({"低增益","中增益","高增益"});
    gain_->setMinimumWidth(82);
    gain_->setAccessibleName("相机增益");
    flip_ = new QCheckBox("垂直翻转");
    cds_ = new QCheckBox("CDS");
    write_ = button("写入配置");
    coolOn_ = button("制冷","tint");
    coolOff_ = button("关闭制冷");
    params->addWidget(gain_,1);
    params->addWidget(flip_);
    params->addWidget(cds_);
    params->addWidget(write_);
    params->addSpacing(7);
    params->addWidget(coolOn_);
    params->addWidget(coolOff_);
    content->addLayout(params);
    content->addWidget(label("曝光范围 0.020 – 300 ms。红外参数通过相机串口单独发送。","muted"));
    content->addStretch();
    connect(connect_, &QPushButton::clicked, this, [this] {
        if (demo_) return;
        if (serial_.connected()) serial_.close();
        else serial_.open(port_->currentData().toString());
    });
    connect(expose_, &QPushButton::clicked, this, [this] { serial_.setExposure(exposure_->value()); });
    connect(write_, &QPushButton::clicked, this, [this] {
        serial_.configure(gain_->currentIndex(),flip_->isChecked(),cds_->isChecked());
    });
    connect(coolOn_, &QPushButton::clicked, this, [this] { serial_.cool(true); });
    connect(coolOff_, &QPushButton::clicked, this, [this] { serial_.cool(false); });
    return page;
}

QWidget *CapturePanel::processingSettings()
{
    auto *page = new QWidget;
    auto *content = stack(page,0,9);
    auto *lineup = line(12);
    auto *mode = choice({"原始灰度","伽马校正","均值 5 × 5","中值 3 × 3","中值 5 × 5",
                         "高斯 3 × 3","高斯 5 × 5","双边滤波","边缘检测","边缘叠加"});
    mode->setObjectName("irFilter");
    auto *gamma = number(1,0.1,5,2,0.05);
    gamma->setObjectName("irGamma");
    gamma->setEnabled(false);
    auto *restore = button("恢复原图","tint");
    lineup->addWidget(field("红外预览处理",mode),2);
    lineup->addWidget(field("伽马值",gamma),1);
    lineup->addWidget(restore,0,Qt::AlignBottom);
    content->addLayout(lineup);
    content->addWidget(label("处理效果仅用于红外预览。亮度测量、拍照和录像使用采集画面。","muted"));
    content->addStretch();
    auto changed = [this,mode,gamma] {
        const auto filter = static_cast<Filter>(mode->currentIndex());
        gamma->setEnabled(filter == Filter::Gamma);
        emit processingChanged(filter,gamma->value());
    };
    connect(mode,&QComboBox::currentIndexChanged,this,changed);
    connect(gamma,&QDoubleSpinBox::valueChanged,this,changed);
    connect(restore,&QPushButton::clicked,this,[mode,gamma] {
        mode->setCurrentIndex(0);
        gamma->setValue(1);
    });
    return page;
}

void CapturePanel::listPorts(bool demo)
{
    demo_ = demo;
    if (serial_.connected()) return;
    const auto previous = port_->currentData();
    port_->clear();
    if (demo) port_->addItem("演示模式");
    else {
        for (const auto &port : QSerialPortInfo::availablePorts()) port_->addItem(port.portName(),port.portName());
        const int selected = port_->findData(previous);
        if (selected >= 0) port_->setCurrentIndex(selected);
        if (port_->count() == 0) port_->addItem("未检测到串口");
    }
    updatePort();
}

void CapturePanel::updatePort()
{
    const bool connected = serial_.connected();
    const bool available = connected && !locked_;
    serialStatus_->showState(connected ? "串口已连接" : demo_ ? "模拟数据" : "串口未连接",
                             connected ? "#27b766" : demo_ ? "#eb951a" : "#959daa");
    connect_->setText(connected ? "断开串口" : "连接串口");
    connect_->setEnabled(!demo_ && !locked_ && (connected || !port_->currentData().isNull()));
    port_->setEnabled(!demo_ && !locked_ && !connected && !port_->currentData().isNull());
    write_->setEnabled(available);
    expose_->setEnabled(available);
    coolOn_->setEnabled(available && coolerReady_);
    coolOff_->setEnabled(available && coolerReady_);
}

void CapturePanel::setLocked(bool workflow, bool recording, bool saving)
{
    if (locked_ != workflow) {
        locked_ = workflow;
        updatePort();
    }
    video_->setEnabled(!recording);
    format_->setEnabled(!recording);
    choose_->setEnabled(!workflow && !recording && !saving);
    photo_->setEnabled(!workflow && !saving);
}

void CapturePanel::chooseDirectory()
{
    if (!choose_->isEnabled()) return;
    const QString path = QFileDialog::getExistingDirectory(this,"选择照片与录像的保存目录",folder_);
    if (!path.isEmpty()) {
        folder_ = path;
        updateFolder();
        emit folderChanged(path);
        emit message("保存目录已更新：" + QDir::toNativeSeparators(path));
    }
}

void CapturePanel::updateFolder()
{
    const auto display = QDir::toNativeSeparators(folder_);
    path_->setText(display);
    path_->setToolTip(display);
}

Capture CapturePanel::channels() const
{
    return static_cast<Capture>(photo_->index()+1);
}

void CapturePanel::log(const QString &text)
{
    log_->appendPlainText(QTime::currentTime().toString("HH:mm:ss") + "    " + text);
}

void CapturePanel::addFiles(const QStringList &paths)
{
    for (const auto &path : paths) {
        auto *item = new QListWidgetItem(QFileInfo(path).fileName());
        item->setData(Qt::UserRole,path);
        item->setToolTip(QDir::toNativeSeparators(path));
        files_->insertItem(0,item);
    }
    while (files_->count() > 200) delete files_->takeItem(files_->count()-1);
}
} // namespace studio::ui
