#pragma once

#include "motion/motion_driver.h"
#include "capture.h"
#include <QMetaType>
#include <QVector>
#include <array>

namespace studio {

constexpr int axisCount = 3;
template<class T> using Axes = std::array<T, axisCount>;

inline QString axisName(int axis)
{
    return QStringLiteral("XYZ").mid(axis, 1);
}

struct Step {
    Axes<bool> selected{true, false, false};
    Axes<double> mm{};
    bool absolute = false;
    double speed = 5;
    int settleMs = 200;
    Capture capture = Capture::None;
};
using Program = QVector<Step>;

struct AxisSettings {
    int units = 1000;
    int homePin;
    int positivePin;
    int negativePin;
    float homeSpeed = 5;
};

struct MotionSettings {
    Axes<AxisSettings> axis{{{1000,5,8,9}, {1000,6,10,11}, {1000,7,12,13}}};
    MotionParams profile;
    double tolerance = 0.01;
    double mmPerCount = 0.00025;
    float wheelAccel = 2000;
    float wheelStart = 0;
    float wheelRamp = 0.05f;
};

enum class Activity { Offline, Ready, Jog, Home, Move, Settle, Capture, Wheel, Stopping, Fault };

struct AxisReading {
    double mm = 0;
    double demand = 0;
    double velocity = 0;
    bool enabled = false;
    bool idle = true;
    bool positive = false;
    bool negative = false;
    bool origin = false;
};

struct MotionState {
    Activity activity = Activity::Offline;
    Axes<AxisReading> axes{};
    bool online = false;
    bool emergency = false;
    bool feedbackValid = false;
    bool simulated = false;
    QString message;
    int step = 0;
    int total = 0;
    int wheelAxis = -1;
    int wheelGear = 0;
    double wheelRatio = 0;
    double encoder = 0;
    double encoderRate = 0;
    bool ready() const { return online && feedbackValid && activity == Activity::Ready; }
};

struct DigitalIO {
    std::array<bool,24> inputs{};
    std::array<bool,24> inverted{};
    std::array<bool,16> outputs{};
};

inline bool fixedInput(int pin)
{
    return pin < 2 || (pin >= 16 && pin <= 21);
}
} // namespace studio

Q_DECLARE_METATYPE(studio::MotionState)
Q_DECLARE_METATYPE(studio::DigitalIO)
