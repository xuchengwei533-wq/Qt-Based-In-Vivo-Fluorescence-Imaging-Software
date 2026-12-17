#include "program.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <cmath>

namespace studio {
namespace {
bool inside(double value, double low, double high)
{
    return std::isfinite(value) && value >= low && value <= high;
}
}

QString validateSettings(const MotionSettings &settings)
{
    const auto &p = settings.profile;
    if (!inside(p.speed, 0.001, 100000) || !inside(p.accel, 0.001, 1000000)
        || !inside(p.decel, 0.001, 1000000) || !inside(p.startSpeed, 0, p.speed)
        || !inside(p.sRamp, 0, 1000) || !inside(settings.tolerance, 0.001, 1))
        return "运动参数无效，请检查速度、加速度、起始速度和到位误差";
    if (!inside(settings.mmPerCount, 0.000001, 10) || !inside(settings.wheelAccel, 0.001, 1000000)
        || !inside(settings.wheelStart, 0, 1000) || !inside(settings.wheelRamp, 0, 1000))
        return "手轮随动参数超出范围";
    QSet<int> pins;
    for (const auto &axis : settings.axis) {
        if (axis.units < 1 || axis.units > 1000000 || !inside(axis.homeSpeed, 0.001, 10000))
            return "脉冲当量或回零速度无效";
        for (int pin : {axis.homePin, axis.positivePin, axis.negativePin}) {
            if (pin < 0 || pin >= 24 || fixedInput(pin) || pins.contains(pin))
                return QString("IN%1 已占用，原点和限位须分配独立的输入端口").arg(pin);
            pins.insert(pin);
        }
    }
    return {};
}

QString validateProgram(const Program &program)
{
    if (program.isEmpty() || program.size() > maxSteps)
        return QString("请选择 1 至 %1 个动作").arg(maxSteps);
    for (int i = 0; i < program.size(); ++i) {
        const Step &step = program[i];
        const QString prefix = QString("第 %1 步：").arg(i + 1);
        if (!inside(step.speed, 0.001, 100000) || step.settleMs < 0 || step.settleMs > 60000
            || step.capture < Capture::None || step.capture > Capture::Both)
            return prefix + "速度、等待时间或拍照通道无效";
        bool hasAxis = false;
        for (int axis = 0; axis < axisCount; ++axis) {
            if (!step.selected[axis]) continue;
            hasAxis = true;
            if (!inside(step.mm[axis], -maxMillimeters, maxMillimeters))
                return prefix + axisName(axis) + " 目标超出范围";
        }
        if (!hasAxis) return prefix + "至少选择一个运动轴";
    }
    return {};
}

QString captureName(Capture mode)
{
    switch (mode) {
    case Capture::Infrared: return "红外";
    case Capture::Visible: return "可见光";
    case Capture::Both: return "双路";
    default: return "不拍照";
    }
}

QString describeStep(const Step &step)
{
    QStringList coordinates;
    for (int i = 0; i < axisCount; ++i) {
        if (step.selected[i]) coordinates << axisName(i) + " " + QString::number(step.mm[i], 'f', 3);
    }
    return (step.absolute ? "绝对  " : "相对  ") + coordinates.join("   ");
}

QByteArray encodeProgram(const Program &program)
{
    QJsonArray steps;
    for (const auto &step : program) {
        QJsonObject coordinates;
        for (int i = 0; i < axisCount; ++i)
            if (step.selected[i]) coordinates.insert(axisName(i), step.mm[i]);
        steps.append(QJsonObject{{"absolute", step.absolute}, {"mm", coordinates},
                                 {"speedMmPerSec", step.speed}, {"settleMs", step.settleMs},
                                 {"capture", static_cast<int>(step.capture)}});
    }
    return QJsonDocument(QJsonObject{{"version", 1}, {"steps", steps}}).toJson();
}

QString decodeProgram(const QByteArray &json, Program &destination)
{
    if (json.size() > 256 * 1024) return "动作文件过大";
    const auto root = QJsonDocument::fromJson(json).object();
    if (root.value("version").toInt(-1) != 1 || !root.value("steps").isArray())
        return "无法识别动作文件或文件版本";
    Program program;
    for (const auto &item : root.value("steps").toArray()) {
        const auto data = item.toObject();
        const auto values = data.value("mm").toObject();
        if (!data.value("absolute").isBool() || values.isEmpty()) return "动作缺少模式或坐标";
        Step step;
        step.selected.fill(false);
        for (auto it = values.begin(); it != values.end(); ++it) {
            const auto index = QStringLiteral("XYZ").indexOf(it.key());
            if (it.key().size() != 1 || index < 0 || !it.value().isDouble())
                return "坐标必须以 X、Y 或 Z 为键，且包含有效数值";
            step.selected[index] = true;
            step.mm[index] = it.value().toDouble();
        }
        step.absolute = data.value("absolute").toBool();
        step.speed = data.value("speedMmPerSec").toDouble(-1);
        step.settleMs = data.value("settleMs").toInt(-1);
        step.capture = static_cast<Capture>(data.value("capture").toInt(-1));
        program.append(step);
    }
    const auto error = validateProgram(program);
    if (error.isEmpty()) destination = std::move(program);
    return error;
}
} // namespace studio
