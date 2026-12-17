#include "mediaviewerdialog.h"

#include <QCloseEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaContent>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QResizeEvent>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

#include <limits>

MediaViewerDialog::MediaViewerDialog(QWidget *parent)
    : QDialog(parent)
    , contentStack(new QStackedWidget(this))
    , imageLabel(new QLabel(this))
    , videoWidget(new QVideoWidget(this))
    , videoControls(new QWidget(this))
    , playPauseButton(new QToolButton(this))
    , stopButton(new QToolButton(this))
    , positionSlider(new QSlider(Qt::Horizontal, this))
    , timeLabel(new QLabel(this))
    , mediaPlayer(new QMediaPlayer(this))
    , processingMode(DisplayProcessingMode::None)
    , gamma(0.7)
    , sliderIsPressed(false)
    , imageMode(true)
{
    setAttribute(Qt::WA_DeleteOnClose, false);
    setWindowIcon(QIcon(":/myImage/icon/cam.png"));
    resize(960, 640);
    setMinimumSize(640, 420);

    imageLabel->setAlignment(Qt::AlignCenter);
    imageLabel->setMinimumSize(320, 240);
    imageLabel->setStyleSheet("QLabel { background: #111111; color: white; }");
    videoWidget->setMinimumSize(320, 240);
    videoWidget->setStyleSheet("background: #111111;");
    contentStack->addWidget(imageLabel);
    contentStack->addWidget(videoWidget);

    playPauseButton->setAutoRaise(true);
    stopButton->setAutoRaise(true);
    stopButton->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    positionSlider->setRange(0, 0);
    timeLabel->setMinimumWidth(110);
    timeLabel->setAlignment(Qt::AlignCenter);

    auto *controlsLayout = new QHBoxLayout(videoControls);
    controlsLayout->setContentsMargins(0, 4, 0, 0);
    controlsLayout->addWidget(playPauseButton);
    controlsLayout->addWidget(stopButton);
    controlsLayout->addWidget(positionSlider, 1);
    controlsLayout->addWidget(timeLabel);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(8, 8, 8, 8);
    mainLayout->addWidget(contentStack, 1);
    mainLayout->addWidget(videoControls);

    mediaPlayer->setVideoOutput(videoWidget);
    connect(playPauseButton, &QToolButton::clicked, this, [this]() {
        if (mediaPlayer->state() == QMediaPlayer::PlayingState) {
            mediaPlayer->pause();
        } else {
            mediaPlayer->play();
        }
    });
    connect(stopButton, &QToolButton::clicked, mediaPlayer, &QMediaPlayer::stop);
    connect(positionSlider, &QSlider::sliderPressed, this, [this]() {
        sliderIsPressed = true;
    });
    connect(positionSlider, &QSlider::sliderReleased, this, [this]() {
        sliderIsPressed = false;
        mediaPlayer->setPosition(positionSlider->value());
    });
    connect(mediaPlayer, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        positionSlider->setRange(0, static_cast<int>(qMin(
            duration, static_cast<qint64>(std::numeric_limits<int>::max()))));
        updateTimeLabel();
    });
    connect(mediaPlayer, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        if (!sliderIsPressed) {
            positionSlider->setValue(static_cast<int>(qMin(
                position, static_cast<qint64>(std::numeric_limits<int>::max()))));
        }
        updateTimeLabel();
    });
    connect(mediaPlayer, &QMediaPlayer::stateChanged,
            this, [this](QMediaPlayer::State) { updatePlaybackButton(); });
    connect(mediaPlayer,
            QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error),
            this,
            [this](QMediaPlayer::Error error) {
                if (error != QMediaPlayer::NoError) {
                    QMessageBox::warning(this, tr("播放错误"), mediaPlayer->errorString());
                }
            });

    updatePlaybackButton();
    updateTimeLabel();
    retranslateUi();
}

bool MediaViewerDialog::openImage(const QString &filePath)
{
    QImage image(filePath);
    if (image.isNull()) {
        return false;
    }

    mediaPlayer->stop();
    originalImage = image;
    processedImage = applyDisplayProcessing(originalImage, processingMode, gamma, denoise);
    imageMode = true;
    currentFilePath = filePath;
    contentStack->setCurrentWidget(imageLabel);
    videoControls->setVisible(false);
    setWindowTitle(tr("图片查看 - %1").arg(QFileInfo(filePath).fileName()));
    updateImageDisplay();
    return true;
}

bool MediaViewerDialog::openVideo(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        return false;
    }

    originalImage = QImage();
    processedImage = QImage();
    imageMode = false;
    currentFilePath = filePath;
    imageLabel->clear();
    contentStack->setCurrentWidget(videoWidget);
    videoControls->setVisible(true);
    setWindowTitle(tr("视频播放 - %1").arg(QFileInfo(filePath).fileName()));
    mediaPlayer->setMedia(QMediaContent(QUrl::fromLocalFile(filePath)));
    mediaPlayer->play();
    return true;
}

bool MediaViewerDialog::hasImage() const
{
    return imageMode && !processedImage.isNull();
}

QImage MediaViewerDialog::currentImage() const
{
    return processedImage;
}

void MediaViewerDialog::setProcessing(DisplayProcessingMode mode, double gammaValue,
                                      DenoiseAlgorithm denoiseAlgorithm)
{
    processingMode = mode;
    gamma = gammaValue;
    denoise = denoiseAlgorithm;
    if (!originalImage.isNull()) {
        processedImage = applyDisplayProcessing(originalImage, processingMode, gamma, denoise);
        updateImageDisplay();
    }
}

void MediaViewerDialog::retranslateUi()
{
    playPauseButton->setToolTip(mediaPlayer->state() == QMediaPlayer::PlayingState
                                ? tr("暂停") : tr("播放"));
    stopButton->setToolTip(tr("停止"));
    if (!currentFilePath.isEmpty()) {
        setWindowTitle(imageMode
                       ? tr("图片查看 - %1").arg(QFileInfo(currentFilePath).fileName())
                       : tr("视频播放 - %1").arg(QFileInfo(currentFilePath).fileName()));
    } else {
        setWindowTitle(tr("媒体查看器"));
    }
}

void MediaViewerDialog::closeEvent(QCloseEvent *event)
{
    mediaPlayer->stop();
    QDialog::closeEvent(event);
}

void MediaViewerDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (imageMode) {
        updateImageDisplay();
    }
}

void MediaViewerDialog::updateImageDisplay()
{
    if (processedImage.isNull()) {
        imageLabel->clear();
        return;
    }

    const QSize targetSize = imageLabel->size();
    imageLabel->setPixmap(QPixmap::fromImage(processedImage).scaled(
        targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MediaViewerDialog::updatePlaybackButton()
{
    const bool playing = mediaPlayer->state() == QMediaPlayer::PlayingState;
    playPauseButton->setIcon(style()->standardIcon(
        playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    playPauseButton->setToolTip(playing ? tr("暂停") : tr("播放"));
}

void MediaViewerDialog::updateTimeLabel()
{
    timeLabel->setText(QString("%1 / %2")
                       .arg(formatDuration(mediaPlayer->position()),
                            formatDuration(mediaPlayer->duration())));
}

QString MediaViewerDialog::formatDuration(qint64 milliseconds)
{
    const qint64 totalSeconds = qMax<qint64>(0, milliseconds / 1000);
    const qint64 hours = totalSeconds / 3600;
    const qint64 minutes = (totalSeconds % 3600) / 60;
    const qint64 seconds = totalSeconds % 60;
    if (hours > 0) {
        return QString("%1:%2:%3")
            .arg(hours, 2, 10, QChar('0'))
            .arg(minutes, 2, 10, QChar('0'))
            .arg(seconds, 2, 10, QChar('0'));
    }
    return QString("%1:%2")
        .arg(minutes, 2, 10, QChar('0'))
        .arg(seconds, 2, 10, QChar('0'));
}
