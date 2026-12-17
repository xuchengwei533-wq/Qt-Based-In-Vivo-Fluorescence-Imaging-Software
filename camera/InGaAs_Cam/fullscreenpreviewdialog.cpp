#include "fullscreenpreviewdialog.h"

#include <QCloseEvent>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace {
// 鼠标移动超过这个距离才算拖拽框选，否则按单击处理。
constexpr int kDragThresholdPx = 4;
}

FullScreenPreviewDialog::FullScreenPreviewDialog(QWidget *parent)
    : QDialog(parent)
    , imageLabel(new QLabel(this))
    , hintLabel(new QLabel(this))
    , overlay(new PreviewOverlay(nullptr))
{
    setWindowTitle(tr("全屏显示"));
    // 无边框 + 独立窗口：全屏时不受主界面布局影响，也不会挡住相机预览的刷新。
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_DeleteOnClose, false); // 由主窗口复用，避免反复创建
    setFocusPolicy(Qt::StrongFocus);
    setStyleSheet(QStringLiteral("QDialog { background: black; }"));

    imageLabel->setAlignment(Qt::AlignCenter);
    imageLabel->setStyleSheet(QStringLiteral("background: black;"));
    imageLabel->setMinimumSize(320, 240);

    hintLabel->setAlignment(Qt::AlignCenter);
    hintLabel->setFixedHeight(28);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(imageLabel, 1);
    layout->addWidget(hintLabel);

    // 选择层挂在图像 label 上，与主界面用同一套叠加/换算逻辑。
    overlay->setParent(imageLabel);
    overlay->setGeometry(imageLabel->rect());
    overlay->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    overlay->show();
    imageLabel->installEventFilter(this);
    imageLabel->setCursor(Qt::CrossCursor);

    updateHint();
}

void FullScreenPreviewDialog::showFrame(const QImage &displayFrame, const QImage &raw)
{
    currentFrame = displayFrame;
    rawFrame = raw;
    if (isVisible()) {
        updateDisplay();
    }
}

void FullScreenPreviewDialog::retranslateUi()
{
    setWindowTitle(tr("全屏显示"));
    updateHint();
    if (overlay) {
        overlay->setHintText(tr("左键：点击标记，拖拽框选；右键：清除标记"));
    }
}

void FullScreenPreviewDialog::updateHint()
{
    hintLabel->setText(tr("按 Esc 或双击退出全屏"));
    hintLabel->setStyleSheet(QStringLiteral(
        "color: rgba(255, 255, 255, 150); font-size: 11pt; background: transparent;"));
}

void FullScreenPreviewDialog::updateDisplay()
{
    if (currentFrame.isNull()) {
        imageLabel->clear();
        return;
    }
    const QSize target = imageLabel->size();
    if (target.isEmpty()) {
        return;
    }
    const QPixmap pixmap = QPixmap::fromImage(currentFrame).scaled(
        target,
        fitMode == FitMode::Crop ? Qt::KeepAspectRatioByExpanding
        : (fitMode == FitMode::Stretch ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio),
        Qt::SmoothTransformation);
    imageLabel->setPixmap(pixmap);
    updateOverlay();
}

void FullScreenPreviewDialog::setFitMode(FitMode mode)
{
    fitMode = mode;
    if (isVisible()) {
        updateDisplay();
    }
}

void FullScreenPreviewDialog::updateOverlay()
{
    if (!overlay) {
        return;
    }
    const QPixmap *pixmap = imageLabel->pixmap();
    if (!pixmap || pixmap->isNull() || currentFrame.isNull()) {
        overlay->setContent(QRect(), QSize(), Selection(), QString());
        overlay->setRubberBand(QRectF(), false);
        return;
    }

    const QRect imageArea = PreviewMarker::imageRect(imageLabel->size(), pixmap->size());
    overlay->setContent(imageArea, currentFrame.size(), selection, selectionValueText());

    if (drag.pressed && drag.moved) {
        overlay->setRubberBand(
            PreviewMarker::normalizedRect(drag.start, drag.current, currentFrame.size()), true);
    } else {
        overlay->setRubberBand(QRectF(), false);
    }
    overlay->setGeometry(imageLabel->rect());
    overlay->raise();
}

bool FullScreenPreviewDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == imageLabel) {
        switch (event->type()) {
        case QEvent::Resize:
            if (overlay) {
                overlay->setGeometry(imageLabel->rect());
            }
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
                beginSelection(mouseEvent->pos());
                return true;
            }
            if (mouseEvent->button() == Qt::RightButton) {
                clearMarker();
                return true;
            }
            break;
        }
        case QEvent::MouseMove: {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->buttons() & Qt::LeftButton) {
                updateSelectionDrag(mouseEvent->pos());
                return true;
            }
            break;
        }
        case QEvent::MouseButtonRelease: {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                endSelection(mouseEvent->pos());
                return true;
            }
            break;
        }
        case QEvent::MouseButtonDblClick:
            close();
            return true;
        default:
            break;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void FullScreenPreviewDialog::beginSelection(const QPoint &labelPos)
{
    const QPixmap *pixmap = imageLabel->pixmap();
    if (!pixmap || pixmap->isNull() || currentFrame.isNull()) {
        return;
    }
    QPointF imagePos;
    if (!PreviewMarker::labelToImage(
            labelPos, PreviewMarker::imageRect(imageLabel->size(), pixmap->size()),
            currentFrame.size(), &imagePos)) {
        return; // 点在黑边上
    }
    drag.pressed = true;
    drag.moved = false;
    drag.pressLabelPos = labelPos;
    drag.start = imagePos;
    drag.current = imagePos;
}

void FullScreenPreviewDialog::updateSelectionDrag(const QPoint &labelPos)
{
    if (!drag.pressed) {
        return;
    }
    if (!drag.moved) {
        if ((labelPos - drag.pressLabelPos).manhattanLength() < kDragThresholdPx) {
            return;
        }
        drag.moved = true;
    }

    const QPixmap *pixmap = imageLabel->pixmap();
    if (!pixmap || pixmap->isNull() || currentFrame.isNull()) {
        return;
    }
    QPointF imagePos;
    if (PreviewMarker::labelToImage(
            labelPos, PreviewMarker::imageRect(imageLabel->size(), pixmap->size()),
            currentFrame.size(), &imagePos)) {
        drag.current = imagePos;
    }
    updateOverlay();
}

void FullScreenPreviewDialog::endSelection(const QPoint &labelPos)
{
    if (!drag.pressed) {
        return;
    }
    const bool dragged = drag.moved;
    drag.pressed = false;
    drag.moved = false;

    const QPixmap *pixmap = imageLabel->pixmap();
    if (!pixmap || pixmap->isNull() || currentFrame.isNull()) {
        updateOverlay();
        return;
    }

    QPointF releasePos = drag.current;
    PreviewMarker::labelToImage(labelPos, PreviewMarker::imageRect(imageLabel->size(), pixmap->size()),
                                currentFrame.size(), &releasePos);

    const QRectF region = PreviewMarker::normalizedRect(drag.start, releasePos, currentFrame.size());
    if (dragged && region.width() >= 2 && region.height() >= 2) {
        selection.mode = SelectionMode::Rect;
        selection.rect = region;
        selection.point = QPointF();
    } else {
        selection.mode = SelectionMode::Point;
        selection.point = drag.start;
        selection.rect = QRectF();
    }
    updateOverlay();
}

void FullScreenPreviewDialog::clearMarker()
{
    if (!selection.active() && !drag.pressed) {
        return;
    }
    selection.clear();
    drag = DragState();
    updateOverlay();
}

QString FullScreenPreviewDialog::selectionValueText() const
{
    if (!selection.active() || rawFrame.isNull()) {
        return QString();
    }
    const int value = (selection.mode == SelectionMode::Point)
                          ? PreviewMarker::brightness(rawFrame, selection.point)
                          : PreviewMarker::brightnessRect(rawFrame, selection.rect);
    return value < 0 ? QString() : QStringLiteral("L=%1").arg(value);
}

void FullScreenPreviewDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    updateDisplay();
}

void FullScreenPreviewDialog::closeEvent(QCloseEvent *event)
{
    selection.clear(); // 下次打开从干净状态开始
    drag = DragState();
    QDialog::closeEvent(event);
}

void FullScreenPreviewDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    QDialog::keyPressEvent(event);
}

void FullScreenPreviewDialog::mouseDoubleClickEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    close();
}
