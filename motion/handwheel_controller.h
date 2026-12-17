#pragma once
#include "motion_driver.h"
#include <QThread>
#include <QElapsedTimer>
#include <array>
#include <atomic>

struct WheelSettings {
    double mmPerCount = 0.00025;
    MotionParams motion{1000, 2000, 2000, 0, 0.05f};
    std::array<int, 3> positive{8,10,12}, negative{9,11,13};
    int encoderType = 3;
};

class HandwheelController final : public QThread {
    Q_OBJECT
public:
    explicit HandwheelController(MotionDriver &card);
    ~HandwheelController() override;
    void enable(const WheelSettings &settings);
    void stop();
    void resetEmergency();
    bool latched() const { return latched_.load(); }
    int axis() const { return axis_.load(); }
    int multiplier() const { return gear_.load(); }
    double ratio() const { return ratio_.load(); }
    static constexpr int Source = 3;
    static constexpr double MaxRate = 5000;
signals:
    void stateChanged(QString message);
    void fault(QString message);
protected:
    void run() override;
private:
    void tick();
    int selection(int first);
    void link(int target, int gear);
    void unlink(int mode);
    void raiseFault(const QString &why);
    void notify(const QString &message);
    MotionDriver &card_;
    WheelSettings config_;
    QElapsedTimer clock_;
    std::atomic<bool> latched_{false};
    std::atomic<int> axis_{-1}, gear_{0};
    std::atomic<double> ratio_{0};
    int settling_ = -1, limitAxis_ = -1, limitDirection_ = 0;
    double lastPosition_ = 0, ratePosition_ = 0, rate_ = 0;
    qint64 stableSince_ = 0, rateTime_ = 0;
    QString lastMessage_;
};
