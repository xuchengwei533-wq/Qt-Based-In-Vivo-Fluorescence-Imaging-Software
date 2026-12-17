#include "motion_service.h"
#include "motion_card.h"
#include "simulated_driver.h"
#include <QHostAddress>
#include <cmath>
#include <stdexcept>

namespace studio {
namespace {
class Rejected : public std::runtime_error {
public:
    explicit Rejected(const QString &message) : std::runtime_error(message.toStdString()) {}
};

void check(bool ok, const QString &message)
{
    if (!ok) throw Rejected(message);
}

QString errorText(const std::exception &e)
{
    return QString::fromUtf8(e.what());
}

void validAxis(int axis)
{
    check(axis >= 0 && axis < axisCount, "请选择 X、Y 或 Z 轴");
}
}

MotionService::MotionService(QObject *parent, DriverFactory factory)
    : QObject(parent), makeDriver_(std::move(factory)), timer_(new QTimer(this))
{
    if (!makeDriver_) makeDriver_ = [] { return std::make_unique<MotionCard>(); };
    clock_.start();
    timer_->setTimerType(Qt::PreciseTimer);
    connect(timer_, &QTimer::timeout, this, &MotionService::poll);
}

MotionService::~MotionService()
{
    if (driver_ && driver_->connected()) {
        disablePending_ = true;
        stopOutputs();
    }
}

quint64 MotionService::submit(Command command)
{
    const auto epoch = epoch_.load();
    const auto id = ++commandId_;
    QMetaObject::invokeMethod(this, [this, epoch, id, command = std::move(command)] {
        if (epoch == epoch_.load()) {
            commandEpoch_ = epoch;
            try {
                command(*this);
                if (state_.online && state_.activity != Activity::Stopping) readState();
            } catch (const Rejected &error) {
                emit logMessage(errorText(error));
            } catch (const std::exception &error) {
                invalidate(errorText(error));
            }
            publish();
        }
        emit commandFinished(id);
    }, Qt::QueuedConnection);
    return id;
}

bool MotionService::cancelled() const
{
    return commandEpoch_ != epoch_.load();
}

void MotionService::requestStop(bool disconnect)
{
    // Invalidate previously queued move requests even when an SDK call is in progress.
    ++epoch_;
    QMetaObject::invokeMethod(this, [this, disconnect] {
        commandEpoch_ = epoch_.load();
        beginStop(disconnect ? "断开控制卡" : "已停止全部运动", disconnect, false, disconnect);
        publish();
    }, Qt::QueuedConnection);
}

void MotionService::setActivity(Activity phase, const QString &text)
{
    if (state_.message != text || state_.activity != phase) emit logMessage(text);
    state_.message = text;
    state_.activity = phase;
}

void MotionService::publish()
{
    state_.step = sequence_.number();
    state_.total = sequence_.size();
    state_.wheelAxis = wheel_ ? wheel_->axis() : -1;
    state_.wheelGear = wheel_ ? wheel_->multiplier() : 0;
    state_.wheelRatio = wheel_ ? wheel_->ratio() : 0;
    emit stateChanged(state_);
}

void MotionService::search()
{
    check(!state_.online, "请先断开控制卡");
    auto probe = makeDriver_();
    check(bool(probe),"控制卡驱动不可用");
    const auto addresses = probe->search();
    emit addressesFound(addresses);
    emit logMessage(addresses.isEmpty() ? "未发现控制卡，请检查网络或手动输入 IP"
                                        : "已发现 " + addresses.join("、"));
}

void MotionService::open(const QString &address, bool simulate, const MotionSettings &settings,
                         bool enableSimulatedAxes)
{
    check(!state_.online, "控制卡已连接");
    const auto error = validateSettings(settings);
    check(error.isEmpty(), error);
    if (!simulate)
        check(QHostAddress(address).protocol() == QAbstractSocket::IPv4Protocol, "请输入有效的 IPv4 地址");
    wheel_.reset();
    if (simulate) {
        auto mock = std::make_unique<SimulatedDriver>();
        mock->setWiring(settings);
        driver_ = std::move(mock);
    } else {
        driver_ = makeDriver_();
        check(bool(driver_),"控制卡驱动不可用");
    }
    driver_->open(address);
    config_ = settings;
    state_ = {};
    state_.online = true;
    disablePending_ = stopFailed_ = closePending_ = faultPending_ = false;
    state_.simulated = simulate;
    lastRead_ = lastIO_ = -1;
    wheel_ = std::make_unique<HandwheelController>(*driver_);
    connect(wheel_.get(), &HandwheelController::stateChanged, this, [this](const QString &message) {
        if (sender() == wheel_.get() && state_.activity == Activity::Wheel) {
            state_.message = message;
            emit logMessage(message);
            publish();
        }
    }, Qt::QueuedConnection);
    connect(wheel_.get(), &HandwheelController::fault, this, [this](const QString &reason) {
        if (wheel_ && sender() == wheel_.get() && state_.online) invalidate(reason);
    }, Qt::QueuedConnection);
    timer_->start(20);
    setActivity(Activity::Ready, simulate ? "模拟控制卡已连接" : "已连接 " + address);
    if (!driver_->estopNormal()) {
        state_.emergency = true;
        beginStop("急停输入异常，请检查 IN0 / IN1", true, true, false);
        return;
    }
    for (int i = 0; i < axisCount; ++i) {
        if (simulate && enableSimulatedAxes && !cancelled()) {
            driver_->setUnits(i,float(settings.axis[i].units));
            driver_->servo(i,true);
        }
        const float actual = driver_->units(i);
        if (!std::isfinite(actual) || std::abs(actual - settings.axis[i].units) >= 0.01)
            emit logMessage(QString("%1 轴板卡当量 %2，请核对后应用参数").arg(axisName(i)).arg(actual));
    }
}

void MotionService::requireReady()
{
    check(driver_ && driver_->connected() && state_.ready(), "请连接控制卡，等待当前操作结束或复位故障");
    if (!driver_->estopNormal()) throw std::runtime_error("急停输入异常");
    for (int i = 0; i < axisCount; ++i)
        check(driver_->idle(i), axisName(i) + " 轴仍在运动");
    check(!cancelled(), "操作已取消");
}

void MotionService::checkAxis(int index)
{
    validAxis(index);
    requireReady();
    check(driver_->enabled(index), "请先使能 " + axisName(index) + " 轴");
    const auto units = driver_->units(index);
    check(std::abs(units - config_.axis[index].units) < 0.01,
          QString("%1 轴当前当量 %2，请在设置中核对并应用").arg(axisName(index)).arg(units));
}

void MotionService::apply(const MotionSettings &settings)
{
    requireReady();
    const QString error = validateSettings(settings);
    check(error.isEmpty(), error);
    for (int i = 0; i < axisCount; ++i) {
        check(!cancelled(), "已取消参数写入，请核对板卡当量");
        const float desired = float(settings.axis[i].units);
        if (std::abs(driver_->units(i) - desired) < 0.01) continue;
        driver_->setUnits(i, desired);
        const float confirmed = driver_->units(i);
        if (!std::isfinite(confirmed) || std::abs(confirmed - desired) >= 0.01)
            throw std::runtime_error("脉冲当量读回不一致，请核对三个轴的参数");
    }
    config_ = settings;
    if (auto *device = dynamic_cast<SimulatedDriver *>(driver_.get())) device->setWiring(settings);
    emit settingsApplied(config_);
    emit logMessage("已应用运动参数并核对三轴脉冲当量");
}

void MotionService::enable(int index, bool on)
{
    validAxis(index);
    requireReady();
    driver_->servo(index, on);
    if (driver_->enabled(index) != on || bool(driver_->output(12+index)) != on)
        throw std::runtime_error("轴使能状态读回不一致");
    emit logMessage(axisName(index) + (on ? " 轴已使能" : " 轴已取消使能"));
}

void MotionService::zero(int index)
{
    validAxis(index);
    requireReady();
    driver_->setPosition(index, 0);
    emit logMessage(axisName(index) + " 轴位置已清零");
}

void MotionService::resetFault()
{
    check(state_.online && (state_.activity == Activity::Fault || state_.ready()), "请先停止当前操作");
    check(driver_->estopNormal(), "请释放两路急停后再复位");
    for (int i = 0; i < axisCount; ++i) check(driver_->idle(i), "等待所有轴停止");
    if (wheel_->latched()) wheel_->resetEmergency();
    for (int i = 0; i < axisCount; ++i) {
        if (driver_->axisStatus(i) && !driver_->clearAxisStatus(i))
            emit logMessage(axisName(i) + " 轴状态位未确认清除");
    }
    state_.emergency = false;
    faultPending_ = false;
    setActivity(Activity::Ready, "已复位，请核对各轴状态");
}

void MotionService::startJog(int index, bool positive, double speed)
{
    checkAxis(index);
    const auto &axis = config_.axis[index];
    check(std::isfinite(speed) && speed >= 0.001 && speed <= 100000, "点动速度无效");
    check(!driver_->input(positive ? axis.positivePin : axis.negativePin), "该方向已触发限位");
    auto params = config_.profile;
    params.speed = float(speed);
    params.startSpeed = 0;
    movingAxis_ = index;
    positiveJog_ = positive;
    setActivity(Activity::Jog, axisName(index) + (positive ? " 正向点动" : " 负向点动"));
    if (!cancelled()) driver_->jog(index, positive, params);
}

void MotionService::endJog()
{
    if (state_.activity != Activity::Jog) return;
    driver_->cancel(movingAxis_);
    movingAxis_ = -1;
    stopStart_ = clock_.elapsed();
    stopReason_ = "已结束点动";
    setActivity(Activity::Stopping, "点动结束，正在确认停机");
}

void MotionService::home(int index)
{
    checkAxis(index);
    const auto &axis = config_.axis[index];
    if (driver_->input(axis.homePin) == 0) {
        driver_->setPosition(index, 0);
        emit logMessage(axisName(index) + " 轴已在原点，位置已清零");
        return;
    }
    check(!driver_->input(axis.positivePin), "正限位已触发，无法回零");
    movingAxis_ = index;
    homeStart_ = clock_.elapsed();
    setActivity(Activity::Home, axisName(index) + " 轴正在回零");
    if (driver_->input(axis.negativePin)) {
        homePhase_ = Homing::ReverseWait;
        reverseStart_ = homeStart_;
    } else {
        homePhase_ = Homing::Negative;
        if (!cancelled()) driver_->jog(index, false,
            {axis.homeSpeed, config_.profile.accel, config_.profile.decel});
    }
}

void MotionService::tickHome(qint64 now)
{
    if (now - homeStart_ > 120000) throw std::runtime_error("回零超时");
    const int i = movingAxis_;
    const auto &axis = config_.axis[i];
    if (!driver_->enabled(i)) throw std::runtime_error("回零期间轴使能丢失");
    if (homePhase_ == Homing::ZeroWait) {
        if (!driver_->idle(i)) return;
        driver_->setPosition(i, 0);
        movingAxis_ = -1;
        setActivity(Activity::Ready, axisName(i) + " 轴回零完成");
    } else if (!driver_->input(axis.homePin)) {
        driver_->cancel(i);
        homePhase_ = Homing::ZeroWait;
    } else if (driver_->input(axis.positivePin)) {
        throw std::runtime_error("回零到达正限位，未找到原点");
    } else if (homePhase_ == Homing::Negative && driver_->input(axis.negativePin)) {
        driver_->cancel(i);
        homePhase_ = Homing::ReverseWait;
        reverseStart_ = now;
    } else if (homePhase_ == Homing::ReverseWait && now - reverseStart_ >= 200 && driver_->idle(i)) {
        if (cancelled()) return;
        driver_->jog(i, true, {axis.homeSpeed, config_.profile.accel, config_.profile.decel});
        homePhase_ = Homing::Positive;
    }
}

void MotionService::execute(const Program &program)
{
    requireReady();
    const QString error = validateProgram(program);
    check(error.isEmpty(), error);
    sequence_.start(program, config_, *driver_, clock_.elapsed(), [this] { return cancelled(); });
    updateSequence();
}

void MotionService::updateSequence()
{
    if (!sequence_.active()) {
        setActivity(Activity::Ready, "全部动作已完成");
        return;
    }
    const auto phase = sequence_.phase();
    if (phase == state_.activity && state_.step == sequence_.number()) return;
    QString text;
    switch (phase) {
    case Activity::Move: text = "运动中"; break;
    case Activity::Settle: text = "已到位，等待稳定"; break;
    case Activity::Capture: text = "正在采集新帧"; break;
    default: return;
    }
    setActivity(phase, QString("第 %1 / %2 步 · %3").arg(sequence_.number()).arg(sequence_.size()).arg(text));
    if (phase == Activity::Capture && !cancelled())
        emit captureRequested(sequence_.ticket(), sequence_.requestedChannels());
}

void MotionService::photoSaved(quint64 ticket, const QString &error)
{
    sequence_.acknowledge(ticket, error);
}

void MotionService::setWheel(bool on)
{
    if (!on) {
        check(state_.activity == Activity::Wheel, "手轮尚未启用");
        wheel_->stop();
        setActivity(Activity::Ready, "手轮已停用");
        return;
    }
    requireReady();
    WheelSettings settings;
    settings.mmPerCount = config_.mmPerCount;
    settings.motion.accel = settings.motion.decel = config_.wheelAccel;
    settings.motion.startSpeed = config_.wheelStart;
    settings.motion.sRamp = config_.wheelRamp;
    for (int i = 0; i < axisCount; ++i) {
        settings.positive[i] = config_.axis[i].positivePin;
        settings.negative[i] = config_.axis[i].negativePin;
        check(std::abs(driver_->units(i) - config_.axis[i].units) < 0.01,
              "请核对三轴脉冲当量并应用参数");
    }
    wheel_->enable(settings);
    setActivity(Activity::Wheel, "手轮监测已启用");
}

void MotionService::zeroEncoder()
{
    requireReady();
    driver_->setPosition(HandwheelController::Source, 0);
    lastCount_ = 0;
    emit logMessage("手轮编码器计数已清零");
}

void MotionService::watchIO(bool on)
{
    readIO_ = on;
    lastIO_ = -1;
}

void MotionService::invertInput(int pin, bool on)
{
    requireReady();
    check(pin >= 0 && pin < 24 && !fixedInput(pin), "该输入为只读");
    driver_->invert(pin, on);
    if (driver_->inverted(pin) != on) throw std::runtime_error("输入极性读回不一致");
    lastIO_ = -1;
    emit logMessage(QString("IN%1 极性%2").arg(pin).arg(on ? "已反转" : "已恢复"));
}

void MotionService::setOutput(int pin, bool on)
{
    requireReady();
    check(pin >= 0 && pin < 12 && pin != 1, "该输出由手轮或轴使能管理");
    driver_->setOutput(pin, on);
    if (bool(driver_->output(pin)) != on) throw std::runtime_error("输出电平读回不一致");
    lastIO_ = -1;
    emit logMessage(QString("OUT%1 %2").arg(pin).arg(on ? "已打开" : "已关闭"));
}

void MotionService::simulateEmergency(bool active)
{
    auto *device = dynamic_cast<SimulatedDriver *>(driver_.get());
    check(state_.online && device, "请先进入模拟模式");
    device->setEmergency(active);
    if (active) {
        state_.emergency = true;
        beginStop("模拟急停已触发", true, true, false);
    }
}

void MotionService::simulateWheel(int axis, int gearIndex, int counts)
{
    auto *device = dynamic_cast<SimulatedDriver *>(driver_.get());
    check(device && state_.activity == Activity::Wheel, "请先启用模拟手轮");
    validAxis(axis);
    check(gearIndex >= 0 && gearIndex < 3, "倍率无效");
    constexpr int gears[]{1,10,100};
    if (counts != 0) {
        check(wheel_->axis() == axis && wheel_->multiplier() == gears[gearIndex],
              "等待模拟手轮切换轴与倍率");
    }
    device->turnWheel(axis, gearIndex, counts);
}

void MotionService::invalidate(const QString &error)
{
    state_.feedbackValid = false;
    if (state_.online) {
        beginStop(error, true, true, false);
    } else {
        setActivity(Activity::Offline, error);
    }
    publish();
}

void MotionService::stopOutputs()
{
    QStringList failures;
    auto attempt = [&](auto operation) {
        try { operation(); }
        catch (const std::exception &e) { failures << errorText(e); }
    };
    const bool tracking = wheel_ && (wheel_->isRunning() || wheel_->axis() >= 0);
    if (tracking) {
        wheel_->requestInterruption();
        // Issue a stop before joining the tracking thread, then confirm again
        // after any in-flight follow command has finished.
        attempt([&] { driver_->rapidStop(); });
        attempt([&] { wheel_->stop(); });
    }
    attempt([&] { driver_->rapidStop(); });
    attempt([&] { driver_->setOutput(1, false); });
    if (disablePending_) attempt([&] { driver_->disableAll(); });
    if (!failures.isEmpty() && !stopFailed_)
        emit logMessage("停止指令未确认，将重试：" + failures.join("；"));
    stopFailed_ = !failures.isEmpty();
}

void MotionService::beginStop(const QString &reason, bool disable, bool latch, bool disconnect)
{
    if (!state_.online) {
        if (disconnect) emit disconnected(true);
        return;
    }
    if (sequence_.phase() == Activity::Capture) emit captureCancelled(sequence_.ticket());
    sequence_.cancel();
    movingAxis_ = -1;
    disablePending_ = disablePending_ || disable;
    faultPending_ = faultPending_ || latch || state_.activity == Activity::Fault;
    closePending_ = closePending_ || disconnect;
    stopReason_ = reason;
    stopStart_ = clock_.elapsed();
    setActivity(Activity::Stopping, reason + " · 正在确认停机");
    stopOutputs();
}

void MotionService::confirmStop()
{
    const qint64 elapsed = clock_.elapsed() - stopStart_;
    if (elapsed > 3000 && closePending_) {
        closePending_ = false;
        emit disconnected(false);
        emit logMessage("停机尚未确认，保留连接以重试");
    }
    if (stopFailed_) {
        if (clock_.elapsed() - lastStopAttempt_ < 250) return;
        lastStopAttempt_ = clock_.elapsed();
        stopOutputs();
        if (stopFailed_) return;
    }
    for (int i = 0; i < axisCount; ++i) {
        if (!driver_->idle(i) || (disablePending_ && (driver_->enabled(i) || driver_->output(12+i)))) {
            if (elapsed >= 500) stopFailed_ = true;
            return;
        }
    }
    if (!closePending_ && !faultPending_ && !driver_->estopNormal()) {
        state_.emergency = true;
        beginStop("急停输入异常，已中止任务", true, true, false);
        return;
    }
    if (closePending_) {
        driver_->close();
        timer_->stop();
        wheel_.reset();
        driver_.reset();
        state_ = {};
        setActivity(Activity::Offline, "控制卡已断开");
        faultPending_ = false;
        closePending_ = false;
        emit disconnected(true);
    } else {
        setActivity(faultPending_ ? Activity::Fault : Activity::Ready, stopReason_);
    }
    disablePending_ = false;
    stopFailed_ = false;
}

void MotionService::readState()
{
    const auto now = clock_.elapsed();
    for (int i = 0; i < axisCount; ++i) {
        if (cancelled()) return;
        auto &axis = state_.axes[i];
        const auto &wiring = config_.axis[i];
        axis.mm = driver_->position(i);
        axis.demand = driver_->demandPosition(i);
        axis.velocity = driver_->speed(i);
        if (!std::isfinite(axis.mm) || !std::isfinite(axis.demand) || !std::isfinite(axis.velocity))
            throw std::runtime_error("轴状态数据无效");
        axis.enabled = driver_->enabled(i);
        axis.idle = driver_->idle(i);
        axis.positive = driver_->input(wiring.positivePin);
        axis.negative = driver_->input(wiring.negativePin);
        if (state_.activity != Activity::Home || movingAxis_ != i)
            axis.origin = !driver_->input(wiring.homePin);
    }
    state_.encoder = driver_->position(HandwheelController::Source);
    if (lastRead_ >= 0 && now > lastRead_)
        state_.encoderRate = (state_.encoder - lastCount_) * 1000 / (now - lastRead_);
    lastCount_ = state_.encoder;
    lastRead_ = now;
    state_.feedbackValid = true;
    if (readIO_ && (lastIO_ < 0 || now - lastIO_ >= 350)
        && (state_.activity == Activity::Ready || state_.activity == Activity::Fault)) {
        DigitalIO io;
        for (int i = 0; i < int(io.inputs.size()); ++i) {
            if (cancelled()) return;
            io.inputs[i] = driver_->input(i);
            io.inverted[i] = driver_->inverted(i);
        }
        for (int i = 0; i < int(io.outputs.size()); ++i) {
            if (cancelled()) return;
            io.outputs[i] = driver_->output(i);
        }
        lastIO_ = now;
        emit ioChanged(io);
    }
}

void MotionService::poll()
{
    if (!state_.online) return;
    const auto now = clock_.elapsed();
    const auto previous = state_.activity;
    const int step = state_.step;
    try {
        if (previous == Activity::Stopping) {
            confirmStop();
        } else {
            state_.emergency = !driver_->estopNormal();
            if (state_.emergency && previous != Activity::Fault) {
                beginStop("急停输入异常，已中止任务", true, true, false);
            } else if (cancelled()) {
                return;
            } else if (sequence_.active()) {
                sequence_.poll(*driver_, now, [this] { return cancelled(); });
                updateSequence();
            } else if (previous == Activity::Jog) {
                const auto &cfg = config_.axis[movingAxis_];
                if (!driver_->enabled(movingAxis_)) throw std::runtime_error("点动轴使能丢失");
                if (driver_->input(positiveJog_ ? cfg.positivePin : cfg.negativePin)) {
                    endJog();
                    emit logMessage("触发方向限位，已停止点动");
                }
            } else if (previous == Activity::Home) {
                tickHome(now);
            } else if (previous == Activity::Wheel && !wheel_->isRunning()) {
                throw std::runtime_error("手轮监测已结束，请检查输入并复位");
            }
        }
        if (state_.activity != previous || step != sequence_.number() || now - lastRead_ >= 120) {
            if (state_.online && state_.activity != Activity::Stopping) readState();
            publish();
        }
    } catch (const std::exception &e) {
        if (state_.activity == Activity::Stopping) {
            stopFailed_ = true;
            state_.feedbackValid = false;
            if (state_.message != errorText(e)) {
                state_.message = errorText(e);
                emit logMessage("等待控制卡确认停机：" + state_.message);
                publish();
            }
        } else {
            invalidate(errorText(e));
        }
    }
}
} // namespace studio
