#ifndef PREVIEWMARKER_H
#define PREVIEWMARKER_H

#include <QImage>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QWidget>

class QPainter;

// 画面适配显示区域的方式（去掉黑边）。
enum class FitMode {
    Original, // 原画：保持比例完整显示，可能留黑边
    Crop,     // 裁切：保持比例铺满，超出的部分被裁掉
    Stretch   // 拉伸：强制铺满，比例会变形
};

// 画面上的选择：单击 = 一个点，拖拽 = 一块矩形区域。
enum class SelectionMode {
    None,
    Point,
    Rect
};

struct Selection {
    SelectionMode mode = SelectionMode::None;
    QPointF point; // Point 模式：图像坐标
    QRectF rect;   // Rect 模式：图像坐标，已归一化

    bool active() const { return mode != SelectionMode::None; }

    void clear()
    {
        mode = SelectionMode::None;
        point = QPointF();
        rect = QRectF();
    }
};

// 叠加在预览画面上的选择层：十字/选框 + 读数，以及鼠标进入时右下角的操作提示。
// 不画进 QLabel 的 pixmap —— "拍照"保存的正是那张 pixmap，画进去会让照片带上标记。
class PreviewOverlay final : public QWidget
{
public:
    explicit PreviewOverlay(QWidget *parent);

    // imageRect: 画面在控件里的显示区域（去掉黑边）；imageSize: 原始图像尺寸
    void setContent(const QRect &imageRect, const QSize &imageSize,
                    const Selection &selection, const QString &valueText);
    // 拖拽过程中的临时选框（图像坐标），active=false 时隐藏
    void setRubberBand(const QRectF &rectInImage, bool active);

    void setHintVisible(bool visible);
    void setHintText(const QString &text);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void drawSelection(QPainter &painter);
    void drawPoint(QPainter &painter);
    void drawRect(QPainter &painter);
    void drawRubberBand(QPainter &painter);
    void drawValueText(QPainter &painter, const QPointF &anchor, const QString &text);
    void drawHint(QPainter &painter);

    QPointF imageToWidget(const QPointF &imagePos) const;
    QRectF imageToWidget(const QRectF &imageRectInImage) const;

    QRect m_imageRect;
    QSize m_imageSize;
    Selection m_selection;
    QString m_valueText;
    QRectF m_rubberBand;
    bool m_rubberActive = false;
    QString m_hintText;
    bool m_hintVisible = false;
};

namespace PreviewMarker {

// 画面按 KeepAspectRatio 居中显示后，相对控件左上角的显示区域
QRect imageRect(const QSize &labelSize, const QSize &pixmapSize);

// 控件内坐标 → 图像像素坐标；点在黑边（画面之外）时返回 false
bool labelToImage(const QPoint &labelPos, const QRect &imageRect,
                  const QSize &imageSize, QPointF *imagePos);

// 两个角点 → 归一化并夹到画面范围内的矩形
QRectF normalizedRect(const QPointF &a, const QPointF &b, const QSize &imageSize);

// 点亮度：3×3 邻域 Rec.601 均值（0–255），-1 表示无有效像素
int brightness(const QImage &frame, const QPointF &imagePos);

// 区域亮度：矩形内平均 Rec.601 亮度（0–255），-1 表示区域为空
int brightnessRect(const QImage &frame, const QRectF &imageRect);

} // namespace PreviewMarker

#endif // PREVIEWMARKER_H
