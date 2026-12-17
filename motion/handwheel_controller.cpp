#include "handwheel_controller.h"
#include <cmath>
#include <limits>
#include <stdexcept>

HandwheelController::HandwheelController(MotionDriver &card) : card_(card) {}
HandwheelController::~HandwheelController() { requestInterruption(); wait(); }

void HandwheelController::enable(const WheelSettings &settings)
{
    if (isRunning() || axis() >= 0) throw std::runtime_error("请先停止现有手轮随动");
    if (latched()) throw std::runtime_error("请先复位手轮急停");
    if (!(settings.mmPerCount > 0) || (settings.encoderType != 3 && settings.encoderType != 6))
        throw std::runtime_error("手轮编码器配置无效");
    if (!card_.estopNormal()) {
        latched_ = true;
        throw std::runtime_error("IN0/IN1 处于急停或断线状态");
    }
    for (int a = 0; a < 3; ++a)
        if (!card_.idle(a)) throw std::runtime_error("请先停止所有目标轴");
    for (int pin : {0,1,16,17,18,19,20,21}) card_.invert(pin, false);
    card_.setAxisType(Source, settings.encoderType);
    card_.setUnits(Source, 1);
    if (card_.axisType(Source) != settings.encoderType || std::abs(card_.units(Source)-1) > 0.0001)
        throw std::runtime_error("AXIS3 编码器配置读回不一致");
    config_ = settings;
    settling_ = limitAxis_ = -1;
    limitDirection_ = 0;
    lastPosition_ = ratePosition_ = card_.position(Source);
    clock_.start();
    stableSince_ = rateTime_ = 0;
    rate_ = 0;
    lastMessage_.clear();
    card_.setOutput(1, true);
    start();
    emit stateChanged("手轮已启用，请选择轴和倍率");
}

void HandwheelController::stop()
{
    requestInterruption();
    if (!wait(3000)) throw std::runtime_error("手轮监测线程未退出，请保留板卡连接");
    for (int attempt = 0; axis() >= 0; ++attempt) {
        try { unlink(2); }
        catch (...) {
            if (attempt == 2) throw;
            QThread::msleep(50);
        }
    }
    if (card_.connected()) card_.setOutput(1, false);
    settling_ = -1;
    emit stateChanged("手轮已停用");
}

void HandwheelController::resetEmergency()
{
    if (isRunning() || !card_.estopNormal()) throw std::runtime_error("先停用手轮并释放两路急停");
    latched_ = false;
    emit stateChanged("手轮急停已复位");
}

int HandwheelController::selection(int first)
{
    int selected = -1;
    for (int i = 0; i < 3; ++i) {
        if (card_.input(first+i) != 1) continue;
        if (selected >= 0) return -1;
        selected = i;
    }
    return selected;
}

void HandwheelController::run()
{
    try {
        while (!isInterruptionRequested()) {
            tick();
            QThread::msleep(20);
        }
    } catch (const std::exception &e) {
        raiseFault(QString::fromUtf8(e.what()));
    }
}

void HandwheelController::tick()
{
    if (!card_.estopNormal()) throw std::runtime_error("IN0/IN1 急停按下或断线");
    const int target = selection(16), setting = selection(19);
    constexpr int gears[]{1,10,100};
    const int gear = setting < 0 ? 0 : gears[setting];
    const double source = card_.position(Source), delta = source-lastPosition_;
    const qint64 now = clock_.elapsed();
    if (std::abs(delta) > 0.0001) {
        lastPosition_ = source;
        stableSince_ = now;
    }
    if (now-rateTime_ >= 200) {
        rate_ = (source-ratePosition_)*1000.0/(now-rateTime_);
        ratePosition_ = source;
        rateTime_ = now;
    }
    if (axis() >= 0 && (axis() != target || multiplier() != gear)) {
        unlink(2);
        notify("轴或倍率已切换，等待停稳");
    }
    if (settling_ >= 0 && card_.idle(settling_)) settling_ = -1;
    if (axis() >= 0 && !card_.enabled(axis())) {
        unlink(2);
        notify("目标轴未使能，随动停止");
    }
    if (limitAxis_ >= 0) {
        const int pin = limitDirection_ > 0 ? config_.positive[limitAxis_] : config_.negative[limitAxis_];
        if (card_.input(pin) != 1 || delta*limitDirection_ < -0.0001) limitAxis_ = -1;
    }
    if (axis() >= 0 && std::abs(delta) > 0.0001) {
        const int pin = delta > 0 ? config_.positive[axis()] : config_.negative[axis()];
        if (card_.input(pin) == 1) {
            limitAxis_ = axis();
            limitDirection_ = delta > 0 ? 1 : -1;
            unlink(2);
            notify("目标轴已到限位，随动停止");
        }
    }
    if (axis() >= 0 || target < 0 || gear == 0 || settling_ >= 0 || limitAxis_ == target) return;
    if (std::abs(rate_) > MaxRate) { notify("手轮计数异常，请检查编码器"); return; }
    if (now-stableSince_ >= 200 && !isInterruptionRequested()) link(target, gear);
}

void HandwheelController::link(int target, int gear)
{
    if (!card_.idle(target)) { notify("等待目标轴停稳"); return; }
    if (!card_.enabled(target)) { notify("请先使能目标轴"); return; }
    const double ratio = config_.mmPerCount * gear * card_.units(target);
    if (!std::isfinite(ratio) || ratio <= 0 || ratio > std::numeric_limits<float>::max()) {
        notify("随动比率无效"); return;
    }
    card_.configure(target, config_.motion);
    card_.follow(static_cast<float>(ratio), Source, target);
    ratio_ = ratio;
    gear_ = gear;
    axis_ = target;
    notify(QString("手轮随动 %1 轴 ×%2，随动比率 %3").arg(QString("XYZ").at(target)).arg(gear).arg(ratio));
}

void HandwheelController::unlink(int mode)
{
    const int target = axis();
    if (target < 0) return;
    card_.cancel(target, mode);
    settling_ = target;
    axis_ = -1;
    gear_ = 0;
    ratio_ = 0;
}

void HandwheelController::notify(const QString &message)
{
    if (message == lastMessage_) return;
    lastMessage_ = message;
    emit stateChanged(message);
}

void HandwheelController::raiseFault(const QString &why)
{
    latched_ = true;
    QStringList errors;
    auto attempt = [&](auto action) {
        try { action(); } catch (const std::exception &e) { errors << QString::fromUtf8(e.what()); }
    };
    attempt([&] { unlink(3); });
    attempt([&] { card_.rapidStop(); });
    attempt([&] { card_.disableAll(); });
    attempt([&] { card_.setOutput(1, false); });
    emit fault("手轮已锁定：" + why + (errors.isEmpty() ? QString() : "；停机未确认：" + errors.join("，")));
}
