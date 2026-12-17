#pragma once

#include "controls.h"
#include "camera/InGaAs_Cam/previewmarker.h"
#include "camera/studio/video_source.h"
#include "camera/studio/preview_processor.h"

namespace studio::ui {

class Viewfinder final : public QWidget {
    Q_OBJECT
public:
    Viewfinder(VideoSource &source, bool infrared);
    void setFit(int index);
    void setColor(int index);
    void process(Filter mode, double gamma);
    void clearSelection();
    Selection selection() const { return selection_; }
signals:
    void expand();
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
private:
    QRect target() const;
    bool coordinate(const QPoint &screen, QPointF &image) const;
    void updateOverlay();
    void drawIdle(QPainter &painter);
    VideoSource &source_;
    bool infrared_;
    PreviewOverlay *overlay_;
    FitMode fit_ = FitMode::Original;
    int color_ = 0;
    QList<QRgb> palette_;
    PreviewProcessor processor_;
    Selection selection_;
    QPoint start_;
    bool dragging_ = false;
    QElapsedTimer sample_;
};

class CameraPane final : public QFrame {
    Q_OBJECT
public:
    CameraPane(int channel, VideoSource &source);
    void listDevices(const QList<QCameraDevice> &devices, bool demo);
    void setExpanded(bool single);
    void setProcessing(Filter mode, double gamma);
    void setLocked(bool locked);
    QByteArray selectedId() const;
    void updateStatus();
signals:
    void activate(int channel);
    void expand(int channel);
private:
    int channel_;
    VideoSource &source_;
    Viewfinder *preview_;
    Status *status_;
    QComboBox *device_, *fit_, *color_;
    QPushButton *start_, *expand_;
    QLabel *metrics_;
    bool demo_ = false;
    bool locked_ = false;
    QByteArray rememberedId_;
};
} // namespace studio::ui
