#include "sequence.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio {
namespace {
void require(bool ok, const QString &message)
{
    if (!ok) throw std::runtime_error(message.toStdString());
}

void checkAxis(MotionDriver &driver, int i, const AxisSettings &axis, int direction)
{
    const QString name = axisName(i);
    require(driver.enabled(i), name + " 轴未使能");
    require(std::abs(driver.units(i) - axis.units) < 0.01,
            name + " 轴脉冲当量与设置不一致，请检查并应用轴参数");
    if (direction != 0) {
        const int pin = direction > 0 ? axis.positivePin : axis.negativePin;
        require(!driver.input(pin), name + " 轴已触发运动方向限位");
    }
}
}

void Sequence::start(Program steps, const MotionSettings &settings, MotionDriver &driver,
                     qint64 now, const std::function<bool()> &cancelled)
{
    require(!active(), "已有动作正在运行");
    const auto error = validateProgram(steps);
    require(error.isEmpty(), error);
    const auto settingsError = validateSettings(settings);
    require(settingsError.isEmpty(), settingsError);
    Axes<double> planned{};
    Axes<bool> checked{};
    for (const Step &step : steps) {
        require(step.speed >= settings.profile.startSpeed, "动作速度低于起始速度");
        for (int i = 0; i < axisCount; ++i) {
            if (!step.selected[i]) continue;
            if (!checked[i]) {
                checkAxis(driver, i, settings.axis[i], 0);
                planned[i] = driver.position(i);
                checked[i] = true;
            }
            planned[i] = (step.absolute ? 0 : planned[i]) + step.mm[i];
            require(std::isfinite(planned[i]) && std::abs(planned[i]) <= maxMillimeters,
                    axisName(i) + " 轴累计目标超出范围");
        }
    }
    settings_ = settings;
    steps_ = std::move(steps);
    current_ = 0;
    dispatch(driver, now, cancelled);
}

void Sequence::dispatch(MotionDriver &driver, qint64 now, const std::function<bool()> &cancelled)
{
    const Step &step = steps_.at(current_);
    double longest = 0;
    seenMoving_.fill(false);
    // Check the entire group before issuing its first instruction.
    for (int i = 0; i < axisCount; ++i) {
        require(driver.idle(i), axisName(i) + " 轴仍在运动");
        if (!step.selected[i]) continue;
        const double origin = driver.position(i);
        const double target = (step.absolute ? 0 : origin) + step.mm[i];
        require(std::isfinite(origin) && std::abs(target) <= maxMillimeters, "目标位置无效");
        const double distance = target - origin;
        directions_[i] = (distance > 0) - (distance < 0);
        targets_[i] = target;
        longest = std::max(longest, std::abs(distance));
        checkAxis(driver, i, settings_.axis[i], directions_[i]);
    }
    phaseStart_ = now;
    deadline_ = now + qint64(std::max(15000.0, longest / step.speed * 2000.0 + 10000.0));
    phase_ = Activity::Move;
    saved_ = false;
    auto params = settings_.profile;
    params.speed = float(step.speed);
    for (int i = 0; i < axisCount; ++i) {
        if (!step.selected[i] || !directions_[i]) continue;
        require(!cancelled(), "动作已取消");
        require(driver.estopNormal(), "急停输入异常");
        checkAxis(driver, i, settings_.axis[i], directions_[i]);
        require(!cancelled(), "动作已取消");
        driver.move(i, step.absolute, float(step.mm[i]), params);
    }
}

bool Sequence::arrived(MotionDriver &driver, qint64 now)
{
    bool reached = true;
    for (int i = 0; i < axisCount; ++i) {
        if (!steps_.at(current_).selected[i]) continue;
        const auto &cfg = settings_.axis[i];
        const int sign = directions_[i];
        require(driver.enabled(i), axisName(i) + " 轴使能丢失");
        if (sign != 0)
            require(!driver.input(sign > 0 ? cfg.positivePin : cfg.negativePin),
                    axisName(i) + " 轴运动方向触发限位");
        if (!driver.idle(i)) {
            seenMoving_[i] = true;
            reached = false;
            continue;
        }
        const double position = driver.position(i);
        require(std::isfinite(position), axisName(i) + " 轴位置读取异常");
        if (std::abs(position - targets_[i]) > settings_.tolerance) {
            // The first sample can precede the controller accepting a move.
            require(phase_ == Activity::Move && !seenMoving_[i] && now - phaseStart_ < 600,
                    axisName(i) + " 轴停止位置超出到位误差");
            reached = false;
        }
    }
    return reached;
}

void Sequence::poll(MotionDriver &driver, qint64 now, const std::function<bool()> &cancelled)
{
    if (!active()) return;
    require(!cancelled(), "动作已取消");
    require(driver.estopNormal(), "急停输入异常");
    const bool reached = arrived(driver, now);
    if (phase_ == Activity::Move) {
        require(now <= deadline_, "等待电机到位超时");
        if (!reached) return;
        phase_ = Activity::Settle;
        phaseStart_ = now;
    } else {
        require(reached, "等待期间轴状态发生变化");
    }
    const Step &step = steps_.at(current_);
    if (phase_ == Activity::Settle) {
        if (now - phaseStart_ < step.settleMs) return;
        if (step.capture != Capture::None) {
            phase_ = Activity::Capture;
            ++ticket_;
            phaseStart_ = now;
            return;
        }
    } else if (phase_ == Activity::Capture) {
        require(now - phaseStart_ <= 10000, "等待拍照结果超时");
        if (!saved_) return;
    }
    if (++current_ == steps_.size()) {
        cancel();
        return;
    }
    dispatch(driver, now, cancelled);
}

void Sequence::acknowledge(quint64 ticket, const QString &error)
{
    if (phase_ != Activity::Capture || ticket != ticket_ || saved_) return;
    require(error.isEmpty(), error);
    saved_ = true;
}

void Sequence::cancel()
{
    steps_.clear();
    phase_ = Activity::Ready;
    current_ = -1;
    saved_ = false;
}
} // namespace studio
