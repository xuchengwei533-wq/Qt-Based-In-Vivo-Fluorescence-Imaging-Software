#ifndef MEDIAVIEWERDIALOG_H
#define MEDIAVIEWERDIALOG_H

#include <QDialog>
#include <QImage>
#include <QString>

#include "imageprocessing.h"

class QLabel;
class QMediaPlayer;
class QSlider;
class QStackedWidget;
class QToolButton;
class QVideoWidget;
class QWidget;

class MediaViewerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MediaViewerDialog(QWidget *parent = nullptr);

    bool openImage(const QString &filePath);
    bool openVideo(const QString &filePath);
    bool hasImage() const;
    QImage currentImage() const;
    void setProcessing(DisplayProcessingMode mode, double gammaValue,
                       DenoiseAlgorithm denoiseAlgorithm = DenoiseAlgorithm::Median3);
    void retranslateUi();

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateImageDisplay();
    void updatePlaybackButton();
    void updateTimeLabel();
    static QString formatDuration(qint64 milliseconds);

    QStackedWidget *contentStack;
    QLabel *imageLabel;
    QVideoWidget *videoWidget;
    QWidget *videoControls;
    QToolButton *playPauseButton;
    QToolButton *stopButton;
    QSlider *positionSlider;
    QLabel *timeLabel;
    QMediaPlayer *mediaPlayer;
    QImage originalImage;
    QImage processedImage;
    DisplayProcessingMode processingMode;
    double gamma;
    DenoiseAlgorithm denoise = DenoiseAlgorithm::Median3;
    bool sliderIsPressed;
    bool imageMode;
    QString currentFilePath;
};

#endif // MEDIAVIEWERDIALOG_H
