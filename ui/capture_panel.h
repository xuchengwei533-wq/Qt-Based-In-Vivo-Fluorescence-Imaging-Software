#pragma once

#include "controls.h"
#include "camera/studio/camera_serial.h"
#include "camera/studio/preview_processor.h"
#include "interfaces/capture.h"
#include <QCheckBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QStackedWidget>

namespace studio::ui {

class CapturePanel final : public QFrame {
    Q_OBJECT
public:
    explicit CapturePanel(const QString &folder);
    void listPorts(bool demo);
    void setLocked(bool workflow, bool recording, bool saving);
    void log(const QString &text);
    void addFiles(const QStringList &paths);
    void chooseDirectory();
    QString folder() const { return folder_; }
    Capture channels() const;
    int recordingChannel() const { return video_->currentIndex(); }
    bool avi() const { return format_->currentIndex() == 1; }
    bool serialConnected() const { return serial_.connected(); }
    void closePort() { serial_.close(); }
signals:
    void message(QString text);
    void changed();
    void folderChanged(QString folder);
    void processingChanged(studio::Filter mode, double gamma);
private:
    QWidget *fileSettings();
    QWidget *cameraSettings();
    QWidget *processingSettings();
    void updatePort();
    void updateFolder();
    QString folder_;
    CameraSerial serial_;
    bool demo_ = false;
    bool locked_ = false;
    bool coolerReady_ = false;
    Segments *tabs_, *photo_;
    QStackedWidget *pages_;
    QComboBox *video_, *format_, *port_, *gain_;
    QPushButton *choose_, *open_, *connect_, *write_, *coolOn_, *coolOff_, *expose_;
    QLabel *path_, *temperature_;
    QDoubleSpinBox *exposure_;
    QCheckBox *flip_, *cds_;
    QPlainTextEdit *log_;
    QListWidget *files_;
    Status *serialStatus_;
};

} // namespace studio::ui
