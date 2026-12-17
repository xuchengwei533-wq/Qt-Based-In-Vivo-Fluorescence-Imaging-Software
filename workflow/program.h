#pragma once
#include "interfaces/instrument.h"

namespace studio {

constexpr int maxSteps = 128;
constexpr double maxMillimeters = 100000.0;
QString validateProgram(const Program &program);
QString describeStep(const Step &step);
QByteArray encodeProgram(const Program &program);
QString decodeProgram(const QByteArray &json, Program &destination);
QString captureName(Capture capture);
QString validateSettings(const MotionSettings &settings);

} // namespace studio
