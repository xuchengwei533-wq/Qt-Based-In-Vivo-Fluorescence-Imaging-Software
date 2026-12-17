#include "previewmarker.h"

#include <QColor>
#include <QFontMetrics>
#include <QPainter>
#include <QPen>

PreviewOverlay::PreviewOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
}

void PreviewOverlay::setContent(const QRect &imageRect, const QSize &imageSize,
                                const Selection &selection, const QString &valueText)
{
    m_imageRect = imageRect;
    m_imageSize = imageSize;
    m_selection = selection;
    m_valueText = valueText;
    update();
}

void PreviewOverlay::setRubberBand(const QRectF &rectInImage, bool active)
{
    m_rubberBand = rectInImage;
    m_rubberActive = active;
    update();
}

void PreviewOverlay::setHintVisible(bool visible)
{
    if (m_hintVisible == visible) {
        return;
    }
    m_hintVisible = visible;
    update();
}

void PreviewOverlay::setHintText(const QString &text)
{
    m_hintText = text;
    if (m_hintVisible) {
        update();
    }
}

QPointF PreviewOverlay::imageToWidget(const QPointF &imagePos) const
{
    if (m_imageSize.isEmpty() || m_imageRect.isEmpty()) {
        return QPointF();
    }
    const double sx = double(m_imageRect.width()) / m_imageSize.width();
    const double sy = double(m_imageRect.height()) / m_imageSize.height();
    return QPointF(m_imageRect.x() + imagePos.x() * sx,
                   m_imageRect.y() + imagePos.y() * sy);
}

QRectF PreviewOverlay::imageToWidget(const QRectF &imageRectInImage) const
{
    const QRectF r(imageToWidget(imageRectInImage.topLeft()),
                   imageToWidget(imageRectInImage.bottomRight()));
    return r.normalized();
}

void PreviewOverlay::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    drawSelection(painter);
    drawRubberBand(painter);
    if (m_hintVisible) {
        drawHint(painter);
    }
}

void PreviewOverlay::drawSelection(QPainter &painter)
{
    if (!m_selection.active() || m_imageSize.isEmpty() || m_imageRect.isEmpty()) {
        return;
    }
    if (m_selection.mode == SelectionMode::Point) {
        drawPoint(painter);
    } else if (m_selection.mode == SelectionMode::Rect) {
        drawRect(painter);
    }
}

void PreviewOverlay::drawPoint(QPainter &painter)
{
    const QPointF center = imageToWidget(m_selection.point);

    // 深色粗线打底 + 亮色细线，明暗画面上都看得清。
    const int arm = 18;
    painter.setPen(QPen(QColor(0, 0, 0, 170), 3));
    painter.drawLine(QPointF(center.x() - arm, center.y()), QPointF(center.x() + arm, center.y()));
    painter.drawLine(QPointF(center.x(), center.y() - arm), QPointF(center.x(), center.y() + arm));
    painter.setPen(QPen(QColor(255, 220, 0), 1));
    painter.drawLine(QPointF(center.x() - arm, center.y()), QPointF(center.x() + arm, center.y()));
    painter.drawLine(QPointF(center.x(), center.y() - arm), QPointF(center.x(), center.y() + arm));

    drawValueText(painter, QPointF(center.x() + 14, center.y() - 14), m_valueText);
}

void PreviewOverlay::drawRect(QPainter &painter)
{
    const QRectF box = imageToWidget(m_selection.rect).adjusted(0.5, 0.5, -0.5, -0.5);

    // 淡黄色填充，避免选区在暗画面上看不见边界。
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 220, 0, 38));
    painter.drawRect(box);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, 170), 3));
    painter.drawRect(box);
    painter.setPen(QPen(QColor(255, 220, 0), 1));
    painter.drawRect(box);

    // 读数放在选框右上方；贴边时翻到内部。
    QPointF anchor(box.right() - 4, box.top() - 14);
    if (anchor.y() < 0) {
        anchor.setY(box.top() + 16);
    }
    drawValueText(painter, anchor, m_valueText);
}

void PreviewOverlay::drawRubberBand(QPainter &painter)
{
    if (!m_rubberActive || m_imageSize.isEmpty() || m_imageRect.isEmpty()) {
        return;
    }
    const QRectF box = imageToWidget(m_rubberBand);
    if (box.width() < 1 || box.height() < 1) {
        return;
    }
    // 拖拽中的框用虚线，和最终选区区分开。
    painter.setBrush(QColor(255, 255, 255, 30));
    painter.setPen(QPen(QColor(255, 255, 255, 220), 1, Qt::DashLine));
    painter.drawRect(box);
}

void PreviewOverlay::drawValueText(QPainter &painter, const QPointF &anchor, const QString &text)
{
    if (text.isEmpty()) {
        return;
    }
    QFont font = painter.font();
    font.setPointSize(9);
    font.setBold(true);
    painter.setFont(font);

    const QFontMetrics metrics(font);
    QRect box = metrics.boundingRect(text).adjusted(-4, -2, 4, 2);
    QPoint topLeft(qRound(anchor.x()), qRound(anchor.y()) - box.height());
    if (topLeft.x() + box.width() > width() - 2) {
        topLeft.setX(width() - 2 - box.width());
    }
    if (topLeft.x() < 2) {
        topLeft.setX(2);
    }
    if (topLeft.y() < 2) {
        topLeft.setY(qRound(anchor.y()) + 4);
    }
    box.moveTo(topLeft);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 150));
    painter.drawRoundedRect(box, 3, 3);
    painter.setPen(Qt::white);
    painter.drawText(box, Qt::AlignCenter, text);
}

void PreviewOverlay::drawHint(QPainter &painter)
{
    if (m_hintText.isEmpty()) {
        return;
    }
    // 贴在画面左下角（右下角留给“适应画面比例”按钮）；还没有画面时退回控件左下角。
    const QRect area = !m_imageRect.isEmpty() ? m_imageRect : rect();
    QFont font = painter.font();
    font.setPointSize(9);
    painter.setFont(font);
    const QFontMetrics metrics(font);
    QRect box = metrics.boundingRect(m_hintText).adjusted(-9, -4, 9, 4);
    box.moveBottomLeft(area.bottomLeft() + QPoint(10, -10));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 150));
    painter.drawRoundedRect(box, 4, 4);
    painter.setPen(QColor(255, 255, 255, 235));
    painter.drawText(box, Qt::AlignCenter, m_hintText);
}

namespace PreviewMarker {

QRect imageRect(const QSize &labelSize, const QSize &pixmapSize)
{
    if (labelSize.isEmpty() || pixmapSize.isEmpty()) {
        return QRect();
    }
    return QRect((labelSize.width() - pixmapSize.width()) / 2,
                 (labelSize.height() - pixmapSize.height()) / 2,
                 pixmapSize.width(), pixmapSize.height());
}

bool labelToImage(const QPoint &labelPos, const QRect &imageRect,
                  const QSize &imageSize, QPointF *imagePos)
{
    if (!imagePos || imageRect.isEmpty() || imageSize.isEmpty()) {
        return false;
    }
    const QPoint inImage = labelPos - imageRect.topLeft();
    if (inImage.x() < 0 || inImage.y() < 0
        || inImage.x() >= imageRect.width() || inImage.y() >= imageRect.height()) {
        return false; // 点在黑边上
    }
    imagePos->setX(double(inImage.x()) * imageSize.width() / imageRect.width());
    imagePos->setY(double(inImage.y()) * imageSize.height() / imageRect.height());
    return true;
}

QRectF normalizedRect(const QPointF &a, const QPointF &b, const QSize &imageSize)
{
    if (imageSize.isEmpty()) {
        return QRectF();
    }
    QRectF r(a, b);
    r = r.normalized();
    const QRectF bounds(0, 0, imageSize.width(), imageSize.height());
    return r.intersected(bounds);
}

int brightness(const QImage &frame, const QPointF &imagePos)
{
    if (frame.isNull()) {
        return -1;
    }
    const int centerX = qBound(0, qRound(imagePos.x()), frame.width() - 1);
    const int centerY = qBound(0, qRound(imagePos.y()), frame.height() - 1);

    double sum = 0.0;
    int samples = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        const int y = centerY + dy;
        if (y < 0 || y >= frame.height()) {
            continue;
        }
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = centerX + dx;
            if (x < 0 || x >= frame.width()) {
                continue;
            }
            const QColor color = frame.pixelColor(x, y);
            sum += 0.299 * color.red() + 0.587 * color.green() + 0.114 * color.blue();
            ++samples;
        }
    }
    return samples > 0 ? qRound(sum / samples) : -1;
}

int brightnessRect(const QImage &frame, const QRectF &imageRectInImage)
{
    if (frame.isNull() || imageRectInImage.isEmpty()) {
        return -1;
    }
    const QRect area = imageRectInImage.toAlignedRect()
                           .intersected(QRect(0, 0, frame.width(), frame.height()));
    if (area.width() <= 0 || area.height() <= 0) {
        return -1;
    }

    // 灰度帧是测量通路的主力，直接按行累加，速度与区域大小近似线性。
    if (frame.format() == QImage::Format_Grayscale8) {
        qint64 sum = 0;
        for (int y = area.top(); y <= area.bottom(); ++y) {
            const uchar *line = frame.constScanLine(y);
            const uchar *p = line + area.left();
            for (int x = 0; x < area.width(); ++x) {
                sum += p[x];
            }
        }
        return int(sum / (qint64(area.width()) * area.height()));
    }

    // 其它格式（右路彩色帧）：按通道加权累加；区域很大时按步长抽样控制耗时。
    const QImage::Format format = frame.format();
    const int pixels = area.width() * area.height();
    const int step = pixels > 400000 ? 2 : 1;
    double sum = 0.0;
    qint64 samples = 0;
    for (int y = area.top(); y <= area.bottom(); y += step) {
        const uchar *line = frame.constScanLine(y);
        for (int x = area.left(); x <= area.right(); x += step) {
            const uchar *p = line + qint64(x) * 3;
            int r = 0, g = 0, b = 0;
            if (format == QImage::Format_RGB888) {
                r = p[0];
                g = p[1];
                b = p[2];
            } else { // BGR888（以及默认按 BGR 处理的情况）
                b = p[0];
                g = p[1];
                r = p[2];
            }
            sum += 0.299 * r + 0.587 * g + 0.114 * b;
            ++samples;
        }
    }
    if (samples == 0) {
        return -1;
    }
    return qRound(sum / samples);
}

} // namespace PreviewMarker
