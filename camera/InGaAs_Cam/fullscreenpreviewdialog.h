#ifndef FULLSCREENPREVIEWDIALOG_H
#define FULLSCREENPREVIEWDIALOG_H

#include <QDialog>
#include <QImage>
#include <QPointF>

#include "previewmarker.h"

class QLabel;
class QCloseEvent;
class QKeyEvent;
class QMouseEvent;
class QResizeEvent;

// 全屏查看左侧（InGaAs）预览。
// 主窗口在收到新帧时调用 showFrame() 推送，窗口只负责显示，不碰相机线程。
// 支持与主界面一致的交互：单击标记点、拖拽框选区域（显示区域内平均亮度）、右键清除。
// 退出方式：Esc、双击、或 Alt+F4（走正常 closeEvent）。
class FullScreenPreviewDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FullScreenPreviewDialog(QWidget *parent = nullptr);

    // displayFrame：已包含界面显示处理的帧；rawFrame：原始帧，用于亮度采样
    void showFrame(const QImage &displayFrame, const QImage &rawFrame);
    // 与主界面一致的画面适配方式（原画/裁切/拉伸）
    void setFitMode(FitMode mode);
    void retranslateUi();

protected:
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateDisplay();
    void updateHint();
    void updateOverlay();
    void beginSelection(const QPoint &labelPos);
    void updateSelectionDrag(const QPoint &labelPos);
    void endSelection(const QPoint &labelPos);
    void clearMarker();
    QString selectionValueText() const;

    QLabel *imageLabel;
    QLabel *hintLabel;
    PreviewOverlay *overlay;
    QImage currentFrame;
    QImage rawFrame;
    FitMode fitMode = FitMode::Original;

    Selection selection;
    struct DragState {
        bool pressed = false;
        bool moved = false;
        QPoint pressLabelPos;
        QPointF start;
        QPointF current;
    };
    DragState drag;
};

#endif // FULLSCREENPREVIEWDIALOG_H
