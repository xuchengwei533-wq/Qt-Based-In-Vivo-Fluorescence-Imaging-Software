#include "motion_card.h"
#include <array>

ZMotionNative &MotionCard::sdk()
{
    if (!sdk_) sdk_ = std::make_unique<ZMotionNative>();
    return *sdk_;
}

MotionCard::~MotionCard() { try { close(); } catch (...) {} }

QStringList MotionCard::search(unsigned timeoutMs)
{
    std::lock_guard lock(mutex_);
    std::array<char, 2049> buf{};
    if (sdk().SearchEthlist(buf.data(), 2048, timeoutMs)) return {};
    auto addresses = QString::fromLatin1(buf.data()).simplified().split(' ', Qt::SkipEmptyParts);
    addresses.removeDuplicates();
    return addresses;
}

bool MotionCard::connected() const { std::lock_guard lock(mutex_); return handle_ != nullptr; }

void MotionCard::open(const QString &ip)
{
    std::lock_guard lock(mutex_);
    if (handle_) return;
    auto address = ip.trimmed().toLatin1();
    if (address.isEmpty()) throw std::runtime_error("请填写板卡 IP 地址");
    void *handle = nullptr;
    const int rc = sdk().OpenEth(address.data(), &handle);
    if (rc || !handle)
        throw std::runtime_error(QString("连接 %1 失败，错误码 %2").arg(ip).arg(rc).toStdString());
    handle_ = handle;
}

void MotionCard::close()
{
    std::lock_guard lock(mutex_);
    if (!handle_) return;
    call("关闭连接", &ZMotionNative::Close);
    handle_ = nullptr;
}

int MotionCard::axisType(int index)
{
    int value{};
    call("GetAtype", &ZMotionNative::GetAtype, index, &value);
    return value;
}

float MotionCard::units(int index)
{
    float value{};
    call("GetUnits", &ZMotionNative::GetUnits, index, &value);
    return value;
}

float MotionCard::position(int index)
{
    float value{};
    call("GetMpos", &ZMotionNative::GetMpos, index, &value);
    return value;
}

float MotionCard::demandPosition(int index)
{
    float value{};
    call("GetDpos", &ZMotionNative::GetDpos, index, &value);
    return value;
}

float MotionCard::speed(int index)
{
    float value{};
    call("GetVpSpeed", &ZMotionNative::GetVpSpeed, index, &value);
    return value;
}

int MotionCard::axisStatus(int index)
{
    int value{};
    call("GetAxisStatus", &ZMotionNative::GetAxisStatus, index, &value);
    return value;
}

unsigned MotionCard::input(int index)
{
    unsigned value{};
    call("GetIn", &ZMotionNative::GetIn, index, &value);
    return value;
}

unsigned MotionCard::output(int index)
{
    unsigned value{};
    call("GetOp", &ZMotionNative::GetOp, index, &value);
    return value;
}

unsigned MotionCard::homeStatus(int index)
{
    unsigned value{};
    call("GetHomeStatus", &ZMotionNative::GetHomeStatus, index, &value);
    return value;
}

bool MotionCard::enabled(int index)
{
    int value{};
    call("GetAxisEnable", &ZMotionNative::GetAxisEnable, index, &value);
    return value == 1;
}

bool MotionCard::idle(int index)
{
    int value{};
    call("GetIfIdle", &ZMotionNative::GetIfIdle, index, &value);
    return value != 0;
}

bool MotionCard::inverted(int index)
{
    int value{};
    call("GetInvertIn", &ZMotionNative::GetInvertIn, index, &value);
    return value != 0;
}

void MotionCard::setAxisType(int a, int v) { call("设置轴模式", &ZMotionNative::SetAtype, a, v); }
void MotionCard::setUnits(int a, float v) { call("设置脉冲当量", &ZMotionNative::SetUnits, a, v); }
void MotionCard::setPosition(int a, float v) { call("设置位置", &ZMotionNative::SetMpos, a, v); }
void MotionCard::setOutput(int i, bool v) { call("写输出", &ZMotionNative::SetOp, i, unsigned(v)); }
void MotionCard::invert(int i, bool v) { call("输入反转", &ZMotionNative::SetInvertIn, i, int(v)); }
void MotionCard::cancel(int a, int mode) { call("停止轴", &ZMotionNative::Single_Cancel, a, mode); }
void MotionCard::rapidStop(int mode) { call("快速停止", &ZMotionNative::Rapidstop, mode); }
void MotionCard::follow(float ratio, int source, int target) {
    call("手轮随动", &ZMotionNative::Connect, ratio, source, target);
}

void MotionCard::configure(int a, const MotionParams &p)
{
    std::lock_guard lock(mutex_);
    call("起始速度", &ZMotionNative::SetLspeed, a, p.startSpeed);
    call("运动速度", &ZMotionNative::SetSpeed, a, p.speed);
    call("加速度", &ZMotionNative::SetAccel, a, p.accel);
    call("减速度", &ZMotionNative::SetDecel, a, p.decel);
    call("S 曲线", &ZMotionNative::SetSramp, a, p.sRamp);
}

void MotionCard::jog(int axis, bool positive, const MotionParams &params)
{
    std::lock_guard lock(mutex_);
    configure(axis, params);
    call("点动", &ZMotionNative::Single_Vmove, axis, positive ? 1 : -1);
}

void MotionCard::move(int axis, bool absolute, float target, const MotionParams &params)
{
    std::lock_guard lock(mutex_);
    configure(axis, params);
    if (absolute) call("绝对运动", &ZMotionNative::Single_MoveAbs, axis, target);
    else call("相对运动", &ZMotionNative::Single_Move, axis, target);
}

void MotionCard::home(int axis, float creep, int pin, int mode, const MotionParams &params)
{
    std::lock_guard lock(mutex_);
    configure(axis, params);
    call("回零爬行速度", &ZMotionNative::SetCreep, axis, creep);
    call("原点输入", &ZMotionNative::SetDatumIn, axis, pin);
    call("板卡回零", &ZMotionNative::Single_Datum, axis, mode);
}

bool MotionCard::clearAxisStatus(int axis)
{
    std::lock_guard lock(mutex_);
    return handle_ && sdk().SetAxisStatus && sdk().SetAxisStatus(handle_, axis, 0) == 0;
}

void MotionCard::servo(int axis, bool on)
{
    std::lock_guard lock(mutex_);
    if (on) {
        call("软件使能", &ZMotionNative::SetAxisEnable, axis, 1);
        try { setOutput(12 + axis, true); }
        catch (...) {
            try { servo(axis, false); } catch (...) {}
            throw;
        }
        return;
    }
    // Try each disabling action even if an earlier operation failed.
    QStringList errors;
    auto attempt = [&](auto action) {
        try { action(); } catch (const std::exception &e) { errors << QString::fromUtf8(e.what()); }
    };
    attempt([&] { cancel(axis); });
    attempt([&] { setOutput(12 + axis, false); });
    attempt([&] { call("关闭软件使能", &ZMotionNative::SetAxisEnable, axis, 0); });
    if (!errors.isEmpty()) throw std::runtime_error(errors.join("，").toStdString());
}

void MotionCard::disableAll()
{
    QStringList failures;
    for (int axis = 0; axis < 3; ++axis) {
        try { servo(axis, false); }
        catch (const std::exception &e) { failures << QString("AXIS%1: %2").arg(axis).arg(QString::fromUtf8(e.what())); }
    }
    if (!failures.isEmpty()) throw std::runtime_error(failures.join("，").toStdString());
}
