#pragma once

#include "interfaces/instrument.h"
#include <QElapsedTimer>
#include <mutex>

namespace studio {

// No DLL or network traffic. Positions are integrated from a monotonic clock.
class SimulatedDriver : public MotionDriver {
public:
    QStringList search(unsigned) override { return {"离线模拟"}; }
    void open(const QString &) override;
    void close() override;
    bool connected() const override;
    int axisType(int axis) override;
    void setAxisType(int axis, int type) override;
    float units(int axis) override;
    void setUnits(int axis, float value) override;
    float position(int axis) override;
    float demandPosition(int axis) override;
    float speed(int axis) override;
    void setPosition(int axis, float value) override;
    bool idle(int axis) override;
    bool enabled(int axis) override;
    int axisStatus(int) override { return 0; }
    bool clearAxisStatus(int) override { return true; }

    unsigned input(int pin) override;
    unsigned output(int pin) override;
    void setOutput(int pin, bool on) override;
    void invert(int pin, bool on) override;
    bool inverted(int pin) override;
    void configure(int, const MotionParams &) override {}
    void jog(int axis, bool positive, const MotionParams &params) override;
    void move(int axis, bool absolute, float target, const MotionParams &params) override;
    void follow(float ratio, int source, int target) override;
    void cancel(int axis, int mode = 2) override;
    void rapidStop(int mode = 2) override;
    void servo(int axis, bool on) override;
    void disableAll() override;

    void setWiring(const MotionSettings &settings);
    void setEmergency(bool active);
    void turnWheel(int axis, int gearIndex, int counts);

private:
    struct Axis {
        double position = 0;
        double target = 0;
        double velocity = 0;
        double lastUpdate = 0;
        bool jogging = false;
        bool crossedOrigin = false;
        bool enabled = false;
        int type = 0;
        float units = 1000;
        double followScale = 0;
    };
    Axis &update(int index);
    mutable std::recursive_mutex mutex_;
    QElapsedTimer clock_;
    std::array<Axis, 4> axes_{};
    MotionSettings settings_;
    DigitalIO io_;
    bool connected_ = false;
};

} // namespace studio
