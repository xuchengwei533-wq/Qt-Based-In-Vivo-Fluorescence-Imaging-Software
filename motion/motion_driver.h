#pragma once

#include <QStringList>

struct MotionParams {
    float speed = 20, accel = 200, decel = 200, startSpeed = 0, sRamp = 0;
};

// Axis numbers, encoder counts and pin levels have the same meaning on both backends.
class MotionDriver {
public:
    virtual ~MotionDriver() = default;
    virtual QStringList search(unsigned timeoutMs = 300) = 0;
    virtual void open(const QString &ip) = 0;
    virtual void close() = 0;
    virtual bool connected() const = 0;
    bool estopNormal() { return input(0) == 1 && input(1) == 1; }

    virtual int axisType(int axis) = 0;
    virtual void setAxisType(int axis, int type) = 0;
    virtual float units(int axis) = 0;
    virtual void setUnits(int axis, float value) = 0;
    virtual float position(int axis) = 0;
    virtual float demandPosition(int axis) = 0;
    virtual float speed(int axis) = 0;
    virtual void setPosition(int axis, float value) = 0;
    virtual bool idle(int axis) = 0;
    virtual bool enabled(int axis) = 0;
    virtual int axisStatus(int axis) = 0;
    virtual bool clearAxisStatus(int axis) = 0;

    virtual unsigned input(int pin) = 0;
    virtual unsigned output(int pin) = 0;
    virtual void setOutput(int pin, bool on) = 0;
    virtual void invert(int pin, bool on) = 0;
    virtual bool inverted(int pin) = 0;

    virtual void configure(int axis, const MotionParams &params) = 0;
    virtual void jog(int axis, bool positive, const MotionParams &params) = 0;
    virtual void move(int axis, bool absolute, float target, const MotionParams &params) = 0;
    virtual void follow(float ratio, int source, int target) = 0;
    virtual void cancel(int axis, int mode = 2) = 0;
    virtual void rapidStop(int mode = 2) = 0;
    virtual void servo(int axis, bool on) = 0;
    virtual void disableAll() = 0;
};
