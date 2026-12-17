#pragma once
#include "handwheel_controller.h"
#include "motion_card.h"
#include <QWidget>
#include <QTimer>
#include <functional>
#include <memory>

namespace Ui { class MainForm; }
class QLabel;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
class QRadioButton;
class QCheckBox;

class MainForm final : public QWidget {
public:
    MainForm();
    ~MainForm() override;
protected:
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
private:
    struct AxisView {
        QLabel *position, *speed, *state, *actual, *demand, *velocity, *enabled, *homeState;
        QSpinBox *units, *homePin, *posLimit, *negLimit;
        QDoubleSpinBox *homeSpeed;
        QPushButton *apply, *home, *minus, *plus;
        QRadioButton *radio;
    };
    enum class HomePhase { Negative, SettleReverse, Positive, SettleZero };
    void log(const QString &message);
    void guarded(const std::function<void()> &operation, bool dialog = false);
    void wireControls();
    void search(bool silent);
    void openCard();
    void disconnectCard();
    void stopMotion(bool disable);
    void resetAlarm();
    void toggleWheel();
    void setServo(bool enable);
    void zeroPosition();
    void applyUnits(int axis, bool verbose);
    void checkMotion(int axis);
    void jog(int axis, bool positive);
    void stopJog();
    void moveAxis(bool absolute);
    void stopAxis();
    void startHome(int axis);
    void tickMotion();
    void tickHome();
    void finishHome(const QString &message, bool success);
    void refresh();
    void refreshIO();
    void updateButtons();
    void updateWheelDisplay();
    int selected() const;
    bool running() const;
    std::unique_ptr<Ui::MainForm> ui;
    MotionCard card;
    std::unique_ptr<HandwheelController> wheel;
    std::array<AxisView,3> axes{};
    std::array<QLabel*,24> inputLabels{};
    std::array<QCheckBox*,24> invertChecks{};
    std::array<QLabel*,16> outputLabels{};
    std::array<QPushButton*,16> outputButtons{};
    QTimer refreshTimer, motionTimer;
    QElapsedTimer clock, phaseTime;
    MotionParams homeParams;
    HomePhase phase = HomePhase::Negative;
    int jogAxis = -1, homeAxis = -1, ioTicks = 0;
    bool jogPositive = false, emergency = false, shown = false;
    bool homeAbortPending = false;
    bool emergencyStopPending = false;
    qint64 previousCountTime = -1;
    double previousCount = 0;
};
