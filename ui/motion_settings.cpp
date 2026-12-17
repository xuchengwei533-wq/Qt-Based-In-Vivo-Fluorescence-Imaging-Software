#include "motion_settings.h"
#include <QGridLayout>

namespace studio::ui {
namespace {
void addPair(QVBoxLayout *layout, const QString &name, QWidget *left,
             const QString &other, QWidget *right)
{
    auto *row = line();
    row->addWidget(field(name,left),1);
    row->addWidget(field(other,right),1);
    layout->addLayout(row);
}
}

MotionSettingsEditor::MotionSettingsEditor()
{
    auto *content = stack(this,0,10);
    auto *axisBox = panel("inset");
    auto *axisLayout = stack(axisBox,10,8);
    axisLayout->addWidget(label("轴参数与输入端口","strong"));
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(6);
    const QStringList names{"轴","脉冲/mm","回零速度","原点","正限","负限"};
    for (int col = 0; col < names.size(); ++col) {
        auto *caption = label(names[col],"muted");
        caption->setAlignment(Qt::AlignCenter);
        grid->addWidget(caption,0,col);
        grid->setColumnStretch(col,col == 0 ? 0 : (col < 3 ? 3 : 2));
    }
    for (int i = 0; i < axisCount; ++i) {
        auto &a = axes_[i];
        a.units = integer(1000,1,1000000);
        a.speed = number(5,0.001,10000,3,0.5);
        a.home = integer(0,0,23);
        a.positive = integer(0,0,23);
        a.negative = integer(0,0,23);
        grid->addWidget(label(axisName(i),"strong"),i+1,0);
        int col = 0;
        for (QAbstractSpinBox *box : std::array<QAbstractSpinBox*,5>{a.units,a.speed,a.home,a.positive,a.negative}) {
            ++col;
            box->setAccessibleName(axisName(i) + " 轴" + names[col]);
            box->setObjectName(QString("axis%1Field%2").arg(i).arg(col));
            box->setMinimumWidth(col < 3 ? 60 : 33);
            grid->addWidget(box,i+1,col);
        }
    }
    axisLayout->addLayout(grid);
    axisLayout->addWidget(label("回零速度单位为 mm/s，端口填写 IN 编号。","muted"));
    content->addWidget(axisBox);

    auto *motion = panel("inset");
    auto *profile = stack(motion,10,8);
    profile->addWidget(label("运动曲线","strong"));
    speed_ = number(20,0.001,100000,3);
    tolerance_ = number(0.01,0.001,1,3,0.001);
    accel_ = number(200,0.001,1000000,3,10);
    decel_ = number(200,0.001,1000000,3,10);
    start_ = number(0,0,100000,3,0.5);
    ramp_ = number(0,0,1000,3,0.01);
    addPair(profile,"手动速度 (mm/s)",speed_,"到位误差 (mm)",tolerance_);
    addPair(profile,"加速度 (mm/s²)",accel_,"减速度 (mm/s²)",decel_);
    addPair(profile,"起始速度 (mm/s)",start_,"S 曲线时间",ramp_);
    content->addWidget(motion);

    auto *wheelBox = panel("inset");
    auto *wheel = stack(wheelBox,10,8);
    wheel->addWidget(label("手轮随动","strong"));
    perCount_ = number(0.00025,0.000001,10,6,0.00001);
    wheelAccel_ = number(2000,0.001,1000000,3,100);
    wheelStart_ = number(0,0,1000,3,0.1);
    wheelRamp_ = number(0.05,0,1000,3,0.01);
    addPair(wheel,"每计数当量 (mm)",perCount_,"加速度 (mm/s²)",wheelAccel_);
    addPair(wheel,"起始速度 (mm/s)",wheelStart_,"S 曲线时间",wheelRamp_);
    content->addWidget(wheelBox);
    auto *hint = label("连接后应用会写入三轴脉冲当量。请先核对接线、单位和端口。","muted");
    hint->setWordWrap(true);
    content->addWidget(hint);
    apply_ = button("应用参数","primary",Glyph::Check);
    apply_->setObjectName("applyMotion");
    content->addWidget(apply_);
    content->addStretch();
    connect(apply_, &QPushButton::clicked, this, [this] { emit requested(settings()); });
    display({});
}

MotionSettings MotionSettingsEditor::settings() const
{
    MotionSettings result;
    for (int i = 0; i < axisCount; ++i) {
        const auto &a = axes_[i];
        result.axis[i] = {a.units->value(),a.home->value(),a.positive->value(),
                          a.negative->value(),float(a.speed->value())};
    }
    result.profile = {float(speed_->value()),float(accel_->value()),float(decel_->value()),
                      float(start_->value()),float(ramp_->value())};
    result.tolerance = tolerance_->value();
    result.mmPerCount = perCount_->value();
    result.wheelAccel = float(wheelAccel_->value());
    result.wheelStart = float(wheelStart_->value());
    result.wheelRamp = float(wheelRamp_->value());
    return result;
}

void MotionSettingsEditor::display(const MotionSettings &settings)
{
    for (int i = 0; i < axisCount; ++i) {
        const auto &a = axes_[i];
        const auto &axis = settings.axis[i];
        a.units->setValue(axis.units);
        a.speed->setValue(axis.homeSpeed);
        a.home->setValue(axis.homePin);
        a.positive->setValue(axis.positivePin);
        a.negative->setValue(axis.negativePin);
    }
    speed_->setValue(settings.profile.speed);
    accel_->setValue(settings.profile.accel);
    decel_->setValue(settings.profile.decel);
    start_->setValue(settings.profile.startSpeed);
    ramp_->setValue(settings.profile.sRamp);
    tolerance_->setValue(settings.tolerance);
    perCount_->setValue(settings.mmPerCount);
    wheelAccel_->setValue(settings.wheelAccel);
    wheelStart_->setValue(settings.wheelStart);
    wheelRamp_->setValue(settings.wheelRamp);
}

void MotionSettingsEditor::locked(bool locked, bool online)
{
    setEnabled(!locked);
    apply_->setText(online ? "应用并核对板卡参数" : "使用这些参数连接");
}
} // namespace studio::ui
