#pragma once

#include "camera/studio/capture_service.h"
#include "motion/motion_service.h"
#include "controls.h"
#include <QMainWindow>
#include <QMediaDevices>
#include <QThread>

namespace studio::ui {

class CameraPane;
class MotionPanel;
class CapturePanel;

struct LaunchOptions {
    QString storage;
    bool demo = false;
    bool discover = true;
};

class StudioWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit StudioWindow(LaunchOptions options = {});
    ~StudioWindow() override;
    const MotionState &motionState() const { return state_; }
    bool isDemo() const { return demo_; }
    bool acquisitionReady() const { return capture_.available(Capture::Both); }
signals:
    void filesSaved(QStringList paths);
    void messageLogged(QString message);
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    QWidget *toolbar();
    QWidget *imaging(const QString &storage);
    void bind();
    void tick();
    void refreshDevices();
    void toggleDemo();
    void activate(int channel);
    void chooseView(int mode);
    void showMotion(const MotionState &state);
    void startProgram(const Program &steps);
    void stopSequence();
    void savePhoto(quint64 ticket, const QStringList &paths, const QString &error);
    void saveVideo(const QString &path);
    void toggleRecording();
    void updateControls();
    void log(const QString &text);
    void showNotification();
    void disconnected(bool success);
    void finishClose();
    bool inSequence() const;

    const bool discover_;
    bool demo_ = false;
    bool leavingDemo_ = false;
    bool closing_ = false;
    bool shutDown_ = false;
    bool motionClosed_ = false;
    quint64 awaitingProgram_ = 0;
    bool cancelling_ = false;
    bool workflowActive_ = false;
    Capture required_ = Capture::None;
    QString sequenceFolder_;
    QThread controller_;
    MotionService *worker_;
    MotionState state_;
    CaptureService capture_;
    QMediaDevices media_;
    QList<QCameraDevice> devices_;
    QTimer clock_;
    QElapsedTimer recordingTime_;
    MotionPanel *motor_;
    CapturePanel *settings_;
    std::array<CameraPane *,2> panes_{};
    QPushButton *demoButton_, *record_, *photo_, *refresh_;
    Segments *view_;
    QLabel *demoTag_, *notification_, *clockText_;
    QString lastMessage_;
};

} // namespace studio::ui
