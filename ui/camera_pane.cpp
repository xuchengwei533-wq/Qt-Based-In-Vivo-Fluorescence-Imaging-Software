#include "camera_pane.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>

namespace studio::ui {
namespace {
QList<QRgb> heatmap()
{
    const QColor colors[] = {"#12112f","#342273","#862578","#cb414d","#f58b39","#f8d151","#fffade"};
    QList<QRgb> result;
    result.reserve(256);
    for (int i = 0; i < 256; ++i) {
        const double scaled = i * 6.0 / 255;
        const int a = qMin(5,int(scaled));
        const double f = scaled - a;
        auto blend = [&](int x, int y) { return qRound(x*(1-f) + y*f); };
        result.append(qRgb(blend(colors[a].red(),colors[a+1].red()),
                           blend(colors[a].green(),colors[a+1].green()),
                           blend(colors[a].blue(),colors[a+1].blue())));
    }
    return result;
}
} // namespace

Viewfinder::Viewfinder(VideoSource &source, bool infrared)
    : source_(source), infrared_(infrared), overlay_(new PreviewOverlay(this)), palette_(heatmap())
{
    setMinimumSize(160,136);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAccessibleName(infrared ? "红外预览" : "可见光预览");
    setToolTip("单击测亮度 · 拖动测区域均值 · 右击清除 · 双击切换单画面");
    connect(&processor_, &PreviewProcessor::ready,this,[this] { update(); });
    connect(&source, &VideoSource::frameReady, this, [this] {
        if (isVisible() && infrared_) processor_.submit(source_.frame());
        if (isVisible() && selection_.active() && (!sample_.isValid() || sample_.elapsed() >= 120))
            updateOverlay();
        update();
    });
    connect(&source, &VideoSource::stateChanged, this, [this] {
        processor_.reset();
        clearSelection();
        setCursor(source_.active() ? Qt::CrossCursor : Qt::ArrowCursor);
        update();
    });
}

void Viewfinder::setFit(int index)
{
    fit_ = index == 1 ? FitMode::Crop : index == 2 ? FitMode::Stretch : FitMode::Original;
    updateOverlay();
    update();
}

void Viewfinder::setColor(int index)
{
    color_ = index;
    update();
}

void Viewfinder::process(Filter mode, double gamma)
{
    processor_.configure(mode,gamma);
    processor_.submit(source_.frame());
    update();
}

QRect Viewfinder::target() const
{
    const auto &frame = source_.frame();
    if (frame.isNull()) return {};
    if (fit_ == FitMode::Stretch) return rect();
    const auto size = frame.size().scaled(this->size(),
                          fit_ == FitMode::Crop ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
    return QRect(QPoint((width()-size.width())/2,(height()-size.height())/2),size);
}

void Viewfinder::drawIdle(QPainter &p)
{
    QLinearGradient bg(0,0,width(),height());
    bg.setColorAt(0,QColor("#1a2230"));
    bg.setColorAt(1,QColor("#101622"));
    p.fillRect(rect(),bg);
    const int cx = width()/2, cy = height()/2;
    p.setPen(QPen(QColor("#425165"),1.4));
    const int d = qMin(width(),height()) / 13;
    for (int i : {-1,1}) {
        for (int j : {-1,1}) {
            QPoint point(cx + i * (width()/2-20), cy + j * (height()/2-20));
            p.drawLine(point,point-QPoint(i*d,0));
            p.drawLine(point,point-QPoint(0,j*d));
        }
    }
    const auto icon = symbol(infrared_ ? Glyph::Aperture : Glyph::Camera,QColor("#94a4bb"));
    icon.paint(&p,QRect(cx-21,cy-41,42,42));
    auto textFont = font();
    textFont.setPixelSize(14);
    p.setFont(textFont);
    p.setPen(QColor("#c1cbda"));
    const auto text = source_.active() ? "等待相机画面…" : (infrared_ ? "红外相机未开启" : "可见光相机未开启");
    p.drawText(QRect(0,cy+10,width(),25),Qt::AlignCenter,text);
}

void Viewfinder::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(rect()),11,11);
    p.setClipPath(clip);
    const auto &frame = source_.frame();
    if (frame.isNull()) {
        drawIdle(p);
        return;
    }
    p.fillRect(rect(),QColor("#111620"));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto &processed = processor_.processed();
    const auto &view = processed.isNull() || processed.size() != frame.size() ? frame : processed;
    if (color_ == 0 || (infrared_ && view.format() != QImage::Format_Grayscale8)) {
        p.drawImage(target(),view);
    } else if (infrared_) {
        QImage mapped(view.constBits(),view.width(),view.height(),view.bytesPerLine(),QImage::Format_Indexed8);
        mapped.setColorTable(palette_);
        p.drawImage(target(),mapped);
    } else {
        p.drawImage(target(),frame.convertToFormat(QImage::Format_Grayscale8));
    }
}

void Viewfinder::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    overlay_->setGeometry(rect());
    updateOverlay();
}

bool Viewfinder::coordinate(const QPoint &screen, QPointF &image) const
{
    return PreviewMarker::labelToImage(screen,target(),source_.frame().size(),&image);
}

void Viewfinder::clearSelection()
{
    selection_.clear();
    dragging_ = false;
    overlay_->setRubberBand({},false);
    updateOverlay();
}

void Viewfinder::updateOverlay()
{
    const auto &frame = source_.frame();
    QString text;
    if (!frame.isNull() && selection_.active()) {
        if (selection_.mode == SelectionMode::Point) {
            auto v = PreviewMarker::brightness(frame,selection_.point);
            text = QString("(%1, %2)   亮度 %3").arg(int(selection_.point.x()))
                   .arg(int(selection_.point.y())).arg(v);
        } else {
            const auto input = frame.format() == QImage::Format_Grayscale8
                             ? frame : frame.convertToFormat(QImage::Format_RGB888);
            auto v = PreviewMarker::brightnessRect(input,selection_.rect);
            text = QString("%1 × %2   均值 %3").arg(qRound(selection_.rect.width()))
                   .arg(qRound(selection_.rect.height())).arg(v);
        }
        sample_.start();
    }
    overlay_->setContent(target(),frame.size(),selection_,text);
}

void Viewfinder::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        clearSelection();
        return;
    }
    QPointF pos;
    if (event->button() != Qt::LeftButton || !coordinate(event->pos(),pos)) return;
    start_ = event->pos();
    dragging_ = true;
}

void Viewfinder::mouseMoveEvent(QMouseEvent *event)
{
    if (!dragging_) return;
    QPointF a,b;
    if (!coordinate(start_,a) || !coordinate(event->pos(),b)) return;
    overlay_->setRubberBand(PreviewMarker::normalizedRect(a,b,source_.frame().size()),true);
}

void Viewfinder::mouseReleaseEvent(QMouseEvent *event)
{
    if (!dragging_ || event->button() != Qt::LeftButton) return;
    dragging_ = false;
    overlay_->setRubberBand({},false);
    QPointF a,b;
    if (!coordinate(start_,a) || !coordinate(event->pos(),b)) return;
    const auto region = PreviewMarker::normalizedRect(a,b,source_.frame().size());
    if ((start_-event->pos()).manhattanLength() < 5 || region.width() < 1 || region.height() < 1) {
        selection_.mode = SelectionMode::Point;
        selection_.point = a;
    } else {
        selection_.mode = SelectionMode::Rect;
        selection_.rect = region;
    }
    updateOverlay();
}

void Viewfinder::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    clearSelection();
    emit expand();
}

CameraPane::CameraPane(int channel, VideoSource &source)
    : channel_(channel), source_(source)
{
    setProperty("role","card");
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    const QString tag = channel ? "Visible" : "Infrared";
    setObjectName("pane" + tag);
    auto *content = stack(this,14,10);
    auto *title = line(7);
    title->addWidget(label(channel ? "可见光" : "InGaAs 红外","heading"));
    title->addStretch();
    status_ = new Status("未开启");
    title->addWidget(status_);
    expand_ = button({},"icon",Glyph::Expand,"切换为单画面");
    expand_->setObjectName("expand" + tag);
    title->addWidget(expand_);
    content->addLayout(title);
    auto *optics = line();
    device_ = choice({});
    device_->setObjectName("device" + tag);
    device_->setAccessibleName("选择采集设备");
    start_ = button("开启","tint");
    start_->setObjectName("start" + tag);
    start_->setMinimumWidth(46);
    optics->addWidget(device_,1);
    optics->addWidget(start_);
    content->addLayout(optics);
    preview_ = new Viewfinder(source,!channel);
    preview_->setObjectName("preview" + tag);
    content->addWidget(preview_,1);
    auto *tools = line(6);
    metrics_ = label("—","muted");
    metrics_->setObjectName("metrics" + tag);
    metrics_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    tools->addWidget(metrics_,1);
    color_ = channel ? choice({"彩色","灰度"}) : choice({"灰度","伪彩"});
    color_->setObjectName("color" + tag);
    fit_ = choice({"适应","裁切","拉伸"});
    fit_->setObjectName("fit" + tag);
    for (auto *box : {color_,fit_}) {
        box->setFixedWidth(69);
        tools->addWidget(box);
    }
    color_->setToolTip("仅改变预览色彩，保留原始采集画面");
    fit_->setToolTip("选择预览画面的缩放方式");
    content->addLayout(tools);
    connect(fit_, &QComboBox::currentIndexChanged, preview_, &Viewfinder::setFit);
    connect(color_, &QComboBox::currentIndexChanged, preview_, &Viewfinder::setColor);
    connect(expand_, &QPushButton::clicked, this, [this] { emit expand(channel_); });
    connect(preview_, &Viewfinder::expand, this, [this] { emit expand(channel_); });
    connect(start_, &QPushButton::clicked, this, [this] { emit activate(channel_); });
    connect(&source, &VideoSource::stateChanged, this, &CameraPane::updateStatus);
    connect(device_, &QComboBox::activated, this, [this] {
        if (!demo_) rememberedId_ = selectedId();
    });
}

QByteArray CameraPane::selectedId() const
{
    return device_->currentData().toByteArray();
}

void CameraPane::listDevices(const QList<QCameraDevice> &devices, bool demo)
{
    const auto old = !demo_ && !selectedId().isEmpty() ? selectedId() : rememberedId_;
    demo_ = demo;
    device_->clear();
    if (demo) {
        device_->addItem(channel_ ? "模拟可见光相机" : "模拟红外相机");
    } else {
        for (const auto &device : devices) device_->addItem(device.description(),device.id());
        if (!devices.isEmpty()) {
            const int previous = device_->findData(source_.active() ? source_.deviceId() : old);
            const int fallback = qMin(channel_,int(devices.size())-1);
            device_->setCurrentIndex(previous >= 0 ? previous : fallback);
            rememberedId_ = selectedId();
        } else {
            device_->addItem("未检测到相机");
        }
    }
    updateStatus();
}

void CameraPane::setExpanded(bool single)
{
    expand_->setIcon(symbol(single ? Glyph::Collapse : Glyph::Expand));
    expand_->setToolTip(single ? "恢复双画面" : "切换为单画面");
    expand_->setAccessibleName(expand_->toolTip());
}

void CameraPane::setProcessing(Filter mode, double gamma)
{
    if (channel_ != 0) return;
    if (mode == Filter::Overlay) color_->setCurrentIndex(0);
    color_->setEnabled(mode != Filter::Overlay);
    preview_->process(mode,gamma);
}

void CameraPane::setLocked(bool locked)
{
    locked_ = locked;
    updateStatus();
}

void CameraPane::updateStatus()
{
    const bool active = source_.active();
    const bool available = !selectedId().isEmpty();
    device_->setEnabled(!demo_ && !active && available && !locked_);
    start_->setEnabled(!locked_ && (active || demo_ || available));
    start_->setText(active ? "关闭" : "开启");
    if (source_.ready()) {
        status_->showState(demo_ ? "模拟预览" : "采集中",demo_ ? "#eb951a" : "#27b766");
        const auto size = source_.frame().size();
        const QString rate = source_.fps() > 0 ? QString::number(source_.fps(),'f',1) : "—";
        const QString text = QString("%1 × %2   ·   %3 fps").arg(size.width()).arg(size.height()).arg(rate);
        metrics_->setToolTip("预览 " + text);
        setText(metrics_,metrics_->fontMetrics().elidedText(text,Qt::ElideRight,metrics_->width()));
    } else {
        status_->showState(active ? "启动中" : "未开启",active ? "#1674db" : "#989fae");
        setText(metrics_,"— × —   ·   — fps");
    }
}
} // namespace studio::ui
