#pragma once

#include "controls.h"
#include "interfaces/instrument.h"

namespace studio::ui {

class MotionSettingsEditor final : public QWidget {
    Q_OBJECT
public:
    MotionSettingsEditor();
    void display(const MotionSettings &settings);
    MotionSettings settings() const;
    void locked(bool locked, bool online);
signals:
    void requested(studio::MotionSettings settings);
private:
    struct AxisFields {
        QSpinBox *units, *home, *positive, *negative;
        QDoubleSpinBox *speed;
    };
    Axes<AxisFields> axes_{};
    QDoubleSpinBox *accel_, *decel_, *start_, *ramp_, *tolerance_, *speed_;
    QDoubleSpinBox *perCount_, *wheelAccel_, *wheelRamp_, *wheelStart_;
    QPushButton *apply_;
};
} // namespace studio::ui
