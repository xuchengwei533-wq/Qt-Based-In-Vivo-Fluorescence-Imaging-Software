#pragma once

#include "handwheel_controller.h"
#include "workflow/sequence.h"
#include <QElapsedTimer>
#include <QTimer>
#include <functional>
#include <memory>

namespace studio {

// All hardware access except handwheel tracking runs on one worker thread.
class MotionService final : public QObject {
    Q_OBJECT
public:
    using DriverFactory = std::function<std::unique_ptr<MotionDriver>()>;
    explicit MotionService(QObject *parent = nullptr, DriverFactory factory = {});
    ~MotionService() override;
    using Command = std::function<void(MotionService &)>;
    quint64 submit(Command command);
    void requestStop(bool disconnect = false);

    // The commands below are dispatched through submit().
    void search();
    void open(const QString &address, bool simulate, const MotionSettings &settings,
              bool enableSimulatedAxes = false);
    void apply(const MotionSettings &settings);
    void enable(int axis, bool enabled);
    void zero(int axis);
    void resetFault();
    void startJog(int axis, bool positive, double speed);
    void endJog();
    void home(int axis);
    void execute(const Program &program);
    void photoSaved(quint64 ticket, const QString &error);
    void setWheel(bool on);
    void zeroEncoder();
    void watchIO(bool on);
    void invertInput(int pin, bool on);
    void setOutput(int pin, bool on);
    void simulateEmergency(bool active);
    void simulateWheel(int axis, int gearIndex, int counts);

signals:
    void stateChanged(studio::MotionState state);
    void ioChanged(studio::DigitalIO io);
    void logMessage(QString text);
    void addressesFound(QStringList addresses);
    void settingsApplied(studio::MotionSettings settings);
    void captureRequested(quint64 ticket, studio::Capture channels);
    void captureCancelled(quint64 ticket);
    void disconnected(bool success);
    void commandFinished(quint64 commandId);

private:
    void poll();
    void readState();
    void publish();
    void requireReady();
    void checkAxis(int axis);
    void updateSequence();
    void tickHome(qint64 now);
    void beginStop(const QString &reason, bool disable, bool latch, bool disconnect);
    void confirmStop();
    void stopOutputs();
    void invalidate(const QString &error);
    void setActivity(Activity phase, const QString &message);
    bool cancelled() const;
    enum class Homing { Negative, ReverseWait, Positive, ZeroWait };

    DriverFactory makeDriver_;
    std::unique_ptr<MotionDriver> driver_;
    std::unique_ptr<HandwheelController> wheel_;
    MotionSettings config_;
    MotionState state_;
    Sequence sequence_;
    QElapsedTimer clock_;
    QTimer *timer_;
    std::atomic<quint64> epoch_{0};
    std::atomic<quint64> commandId_{0};
    quint64 commandEpoch_ = 0;
    qint64 lastRead_ = -1;
    qint64 lastIO_ = -1;
    qint64 homeStart_ = 0;
    qint64 reverseStart_ = 0;
    qint64 stopStart_ = 0;
    qint64 lastStopAttempt_ = 0;
    double lastCount_ = 0;
    bool readIO_ = false;
    bool positiveJog_ = false;
    int movingAxis_ = -1;
    Homing homePhase_ = Homing::Negative;
    bool stopFailed_ = false;
    bool disablePending_ = false;
    bool faultPending_ = false;
    bool closePending_ = false;
    QString stopReason_;
};
} // namespace studio

Q_DECLARE_METATYPE(studio::MotionSettings)
