#include "simulated_driver.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio {
namespace {
constexpr double travel = 100.0;
}

void SimulatedDriver::open(const QString &)
{
    std::lock_guard lock(mutex_);
    axes_ = {};
    io_ = {};
    io_.inputs[0] = io_.inputs[1] = true;
    io_.inputs[16] = io_.inputs[19] = true;
    clock_.start();
    connected_ = true;
}

void SimulatedDriver::close()
{
    std::lock_guard lock(mutex_);
    connected_ = false;
}

bool SimulatedDriver::connected() const
{
    std::lock_guard lock(mutex_);
    return connected_;
}

SimulatedDriver::Axis &SimulatedDriver::update(int index)
{
    if (!connected_) throw std::runtime_error("模拟板卡已断开");
    Axis &axis = axes_.at(index);
    const double now = clock_.nsecsElapsed() * 1e-9;
    const double delta = axis.velocity * (now - axis.lastUpdate);
    axis.lastUpdate = now;
    if (axis.velocity == 0) return axis;
    if (!axis.jogging && std::abs(delta) >= std::abs(axis.target - axis.position)) {
        axis.position = axis.target;
        axis.velocity = 0;
    } else {
        const double next = axis.position + delta;
        if (axis.jogging && axis.position * next < 0) axis.crossedOrigin = true;
        axis.position = std::clamp(next, -travel, travel);
        if (axis.jogging) axis.target = axis.position;
    }
    return axis;
}

int SimulatedDriver::axisType(int index)
{
    std::lock_guard lock(mutex_);
    return update(index).type;
}

void SimulatedDriver::setAxisType(int index, int type)
{
    std::lock_guard lock(mutex_);
    update(index).type = type;
}

float SimulatedDriver::units(int index)
{
    std::lock_guard lock(mutex_);
    return update(index).units;
}

void SimulatedDriver::setUnits(int index, float value)
{
    std::lock_guard lock(mutex_);
    update(index).units = value;
}

float SimulatedDriver::position(int index)
{
    std::lock_guard lock(mutex_);
    return static_cast<float>(update(index).position);
}

float SimulatedDriver::demandPosition(int index)
{
    std::lock_guard lock(mutex_);
    return static_cast<float>(update(index).target);
}

float SimulatedDriver::speed(int index)
{
    std::lock_guard lock(mutex_);
    return static_cast<float>(update(index).velocity);
}

void SimulatedDriver::setPosition(int index, float value)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    axis.target = axis.position = value;
}

bool SimulatedDriver::idle(int index)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    return axis.velocity == 0 && axis.followScale == 0;
}

bool SimulatedDriver::enabled(int index)
{
    std::lock_guard lock(mutex_);
    return update(index).enabled;
}

unsigned SimulatedDriver::input(int pin)
{
    std::lock_guard lock(mutex_);
    bool value = io_.inputs.at(pin);
    for (int i = 0; i < axisCount; ++i) {
        const auto &wiring = settings_.axis[i];
        if (pin == wiring.homePin) {
            auto &axis = update(i);
            value = !axis.crossedOrigin && std::abs(axis.position) > 0.01;
            axis.crossedOrigin = false;
        }
        if (pin == wiring.positivePin) value = update(i).position >= travel;
        if (pin == wiring.negativePin) value = update(i).position <= -travel;
    }
    return value != io_.inverted.at(pin);
}

unsigned SimulatedDriver::output(int pin)
{
    std::lock_guard lock(mutex_);
    return io_.outputs.at(pin);
}

void SimulatedDriver::setOutput(int pin, bool on)
{
    std::lock_guard lock(mutex_);
    io_.outputs.at(pin) = on;
}

void SimulatedDriver::invert(int pin, bool on)
{
    std::lock_guard lock(mutex_);
    io_.inverted.at(pin) = on;
}

bool SimulatedDriver::inverted(int pin)
{
    std::lock_guard lock(mutex_);
    return io_.inverted.at(pin);
}

void SimulatedDriver::jog(int index, bool positive, const MotionParams &params)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    axis.jogging = true;
    axis.velocity = positive ? params.speed : -params.speed;
}

void SimulatedDriver::move(int index, bool absolute, float target, const MotionParams &params)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    axis.jogging = false;
    axis.target = absolute ? target : axis.position + target;
    axis.velocity = std::copysign(params.speed, axis.target - axis.position);
}

void SimulatedDriver::follow(float ratio, int, int index)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    axis.followScale = ratio / axis.units;
}

void SimulatedDriver::cancel(int index, int)
{
    std::lock_guard lock(mutex_);
    auto &axis = update(index);
    axis.velocity = axis.followScale = 0;
    axis.jogging = false;
    axis.crossedOrigin = false;
    axis.target = axis.position;
}

void SimulatedDriver::rapidStop(int)
{
    std::lock_guard lock(mutex_);
    for (int i = 0; i < axisCount; ++i) cancel(i);
}

void SimulatedDriver::servo(int index, bool on)
{
    std::lock_guard lock(mutex_);
    if (!on) cancel(index);
    update(index).enabled = on;
    setOutput(12 + index, on);
}

void SimulatedDriver::disableAll()
{
    std::lock_guard lock(mutex_);
    for (int i = 0; i < axisCount; ++i) servo(i, false);
}

void SimulatedDriver::setWiring(const MotionSettings &settings)
{
    std::lock_guard lock(mutex_);
    settings_ = settings;
}

void SimulatedDriver::setEmergency(bool active)
{
    std::lock_guard lock(mutex_);
    io_.inputs[0] = !active;
}

void SimulatedDriver::turnWheel(int index, int gearIndex, int counts)
{
    std::lock_guard lock(mutex_);
    for (int i = 0; i < axisCount; ++i) {
        io_.inputs[16 + i] = i == index;
        io_.inputs[19 + i] = i == gearIndex;
    }
    auto &axis = update(index);
    update(3).position += counts;
    axis.position = std::clamp(axis.position + counts * axis.followScale, -travel, travel);
    axis.target = axis.position;
}
} // namespace studio
