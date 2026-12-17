#pragma once
#include "motion_driver.h"
#include "zmotion_native.h"
#include <QStringList>
#include <memory>
#include <mutex>
#include <stdexcept>

class MotionCard final : public MotionDriver {
public:
    ~MotionCard() override;
    QStringList search(unsigned timeoutMs = 300) override;
    void open(const QString &ip) override;
    bool connected() const override;
    void close() override;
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
    int axisStatus(int axis) override;
    bool clearAxisStatus(int axis) override;
    unsigned input(int pin) override;
    unsigned output(int pin) override;
    void setOutput(int pin, bool on) override;
    bool inverted(int pin) override;
    void invert(int pin, bool on) override;
    void configure(int axis, const MotionParams &params) override;
    void jog(int axis, bool positive, const MotionParams &params) override;
    void move(int axis, bool absolute, float target, const MotionParams &params) override;
    void home(int axis, float creep, int pin, int mode, const MotionParams &params);
    unsigned homeStatus(int axis);
    void follow(float ratio, int source, int target) override;
    void cancel(int axis, int mode = 2) override;
    void rapidStop(int mode = 2) override;
    void servo(int axis, bool on) override;
    void disableAll() override;
private:
    ZMotionNative &sdk();
    void *handle_ = nullptr;
    std::unique_ptr<ZMotionNative> sdk_;
    mutable std::recursive_mutex mutex_;
    template<class F, class... Args>
    void call(const char *name, F ZMotionNative::*function, Args... args) {
        std::lock_guard lock(mutex_);
        if (!handle_) throw std::runtime_error("板卡未连接");
        const int rc = (sdk().*function)(handle_, args...);
        if (rc != 0) throw std::runtime_error(QString("%1 失败，错误码 %2").arg(name).arg(rc).toStdString());
    }
};
