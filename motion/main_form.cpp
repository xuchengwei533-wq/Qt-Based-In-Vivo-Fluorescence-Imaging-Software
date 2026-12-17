#include "main_form.h"
#include "ui_main_form.h"
#include <QCloseEvent>
#include <QMessageBox>
#include <QScreen>
#include <QTime>
#include <cmath>

namespace {
QString axisName(int axis) { return QString("XYZ").mid(axis, 1); }
bool fixedInput(int pin) { return pin < 2 || (pin >= 16 && pin <= 21); }
float value(const QDoubleSpinBox *box) { return static_cast<float>(box->value()); }
QString errorText(const std::exception &e) { return QString::fromUtf8(e.what()); }

void lamp(QWidget *widget, bool on, bool alarm = false)
{
    const QString color = on ? "#32cd32" : (alarm ? "#ff0000" : "#dcdcdc");
    widget->setStyleSheet("background: " + color + "; border: 1px solid #c0c0c0;");
}

void require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}
}

MainForm::MainForm() : ui(std::make_unique<Ui::MainForm>())
{
    ui->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    ui->txt_log->setFrameShape(QFrame::NoFrame);
    for (auto *scroll : findChildren<QScrollArea*>()) scroll->setFrameShape(QFrame::NoFrame);
    ui->cmb_ip->setEditText("192.168.0.11");
    axes = {{
        {ui->position_labels_0, ui->speed_labels_0, ui->state_labels_0, ui->axis_pos_labels_0, 
         ui->axis_dpos_labels_0, ui->axis_speed_labels_0, ui->axis_enabled_labels_0, ui->home_state_labels_0, 
         ui->num_units_0, ui->num_home_input_0, ui->num_home_pos_limit_0, ui->num_home_neg_limit_0, 
         ui->num_home_speed_0, ui->btn_apply_units_0, ui->btn_home_start_0,
         ui->jog_buttons_0, ui->jog_buttons_1, ui->rdo_x},
        {ui->position_labels_1, ui->speed_labels_1, ui->state_labels_1, ui->axis_pos_labels_1, 
         ui->axis_dpos_labels_1, ui->axis_speed_labels_1, ui->axis_enabled_labels_1, ui->home_state_labels_1, 
         ui->num_units_1, ui->num_home_input_1, ui->num_home_pos_limit_1, ui->num_home_neg_limit_1, 
         ui->num_home_speed_1, ui->btn_apply_units_1, ui->btn_home_start_1,
         ui->jog_buttons_2, ui->jog_buttons_3, ui->rdo_y},
        {ui->position_labels_2, ui->speed_labels_2, ui->state_labels_2, ui->axis_pos_labels_2, 
         ui->axis_dpos_labels_2, ui->axis_speed_labels_2, ui->axis_enabled_labels_2, ui->home_state_labels_2, 
         ui->num_units_2, ui->num_home_input_2, ui->num_home_pos_limit_2, ui->num_home_neg_limit_2, 
         ui->num_home_speed_2, ui->btn_apply_units_2, ui->btn_home_start_2,
         ui->jog_buttons_4, ui->jog_buttons_5, ui->rdo_z}
    }};
    for (int pin = 0; pin < int(inputLabels.size()); ++pin) {
        inputLabels[pin] = findChild<QLabel*>(QString("in_state_labels_%1").arg(pin));
        invertChecks[pin] = findChild<QCheckBox*>(QString("in_invert_checks_%1").arg(pin));
    }
    for (int pin = 0; pin < int(outputLabels.size()); ++pin) {
        outputLabels[pin] = findChild<QLabel*>(QString("out_state_labels_%1").arg(pin));
        outputButtons[pin] = findChild<QPushButton*>(QString("out_buttons_%1").arg(pin));
    }
    wireControls();
    updateButtons();
    clock.start();
    connect(&refreshTimer, &QTimer::timeout, this, &MainForm::refresh);
    connect(&motionTimer, &QTimer::timeout, this, &MainForm::tickMotion);
    refreshTimer.start(150);
    motionTimer.start(20);
}

MainForm::~MainForm() = default;

void MainForm::wireControls()
{
    auto button = [this](QAbstractButton *widget, std::function<void()> operation) {
        connect(widget, &QAbstractButton::clicked, this, [this, operation] {
            guarded(operation, true);
            updateButtons();
        });
    };
    button(ui->btn_search, [this] { search(false); });
    button(ui->btn_connect, [this] { if (card.connected()) disconnectCard(); else openCard(); });
    button(ui->btn_handwheel, [this] { toggleWheel(); });
    button(ui->btn_reset_estop, [this] { wheel->resetEmergency(); });
    button(ui->btn_zero_count, [this] {
        require(!running(), "请先停用手轮");
        card.setPosition(HandwheelController::Source, 0);
        log("手轮计数已清零");
    });
    for (auto *widget : {ui->btn_enable, ui->btn_axis_enable})
        button(widget, [this] { setServo(true); });
    for (auto *widget : {ui->btn_disable, ui->btn_axis_disable})
        button(widget, [this] { setServo(false); });
    for (auto *widget : {ui->btn_zero_pos, ui->btn_axis_zero})
        button(widget, [this] { zeroPosition(); });
    button(ui->btn_stop_all, [this] { stopMotion(false); log("已停止全部轴"); });
    button(ui->btn_move_relative, [this] { moveAxis(false); });
    button(ui->btn_move_absolute, [this] { moveAxis(true); });
    button(ui->btn_move_stop, [this] { stopAxis(); });
    button(ui->btn_alarm_reset, [this] { resetAlarm(); });
    for (int a = 0; a < 3; ++a) {
        auto &view = axes[a];
        button(view.apply, [this,a] { applyUnits(a, true); });
        button(view.home, [this,a] { startHome(a); });
        connect(view.radio, &QRadioButton::toggled, this, [this,a](bool checked) {
            if (checked) ui->cmb_axis_motion->setCurrentIndex(a);
        });
        for (auto *key : {view.minus, view.plus}) {
            const bool positive = key == view.plus;
            key->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            connect(key, &QPushButton::pressed, this, [this,a,positive] {
                guarded([&] { jog(a, positive); });
            });
            connect(key, &QPushButton::released, this, [this] { guarded([&] { stopJog(); }); });
        }
    }
    connect(ui->cmb_axis_motion, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0 && index < 3) axes[index].radio->setChecked(true);
    });
    for (int pin = 0; pin < int(inputLabels.size()); ++pin) {
        if (fixedInput(pin)) continue;
        connect(invertChecks[pin], &QCheckBox::clicked, this, [this,pin](bool on) {
            try {
                card.invert(pin, on);
                log(QString("IN%1 极性%2").arg(pin).arg(on ? "已反转" : "已恢复"));
            } catch (const std::exception &e) {
                invertChecks[pin]->setChecked(!on);
                log(errorText(e));
            }
        });
    }
    for (int pin = 0; pin < 12; ++pin) {
        button(outputButtons[pin], [this,pin] {
            bool on = card.output(pin) != 1;
            card.setOutput(pin, on);
            outputLabels[pin]->setText(on ? "已输出" : "未输出");
            lamp(outputLabels[pin], on);
            log(QString("OUT%1 %2").arg(pin).arg(on ? "已输出" : "已关闭"));
        });
    }
}

void MainForm::log(const QString &message)
{
    ui->txt_log->appendPlainText(QTime::currentTime().toString("HH:mm:ss  ") + message);
    if (ui->txt_log->document()->characterCount() > 200000) ui->txt_log->clear();
}

void MainForm::guarded(const std::function<void()> &operation, bool dialog)
{
    try { operation(); }
    catch (const std::exception &e) {
        log(errorText(e));
        if (dialog) QMessageBox::warning(this, "操作提示", errorText(e));
    }
}

int MainForm::selected() const { return ui->cmb_axis_motion->currentIndex(); }
bool MainForm::running() const { return wheel && wheel->isRunning(); }

void MainForm::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (shown) return;
    shown = true;
    if (screen()) move(screen()->availableGeometry().center() - rect().center());
    QTimer::singleShot(0, this, [this] { guarded([&] { search(true); }); });
}

bool MainForm::event(QEvent *event)
{
    if (event->type() == QEvent::WindowDeactivate && jogAxis >= 0)
        guarded([this] { stopJog(); });
    return QWidget::event(event);
}

void MainForm::closeEvent(QCloseEvent *event)
{
    try {
        if (card.connected()) disconnectCard();
        refreshTimer.stop();
        motionTimer.stop();
        event->accept();
    } catch (const std::exception &e) {
        event->ignore();
        log(errorText(e));
        QMessageBox::critical(this, "停机未确认", errorText(e));
    }
}

void MainForm::search(bool silent)
{
    if (card.connected()) return;
    const QStringList found = card.search();
    if (found.isEmpty()) {
        if (!silent) log("未搜索到控制器，请检查网线、网段与防火墙设置");
        return;
    }
    const QString current = ui->cmb_ip->currentText();
    ui->cmb_ip->clear();
    ui->cmb_ip->addItems(found);
    ui->cmb_ip->setEditText(found.contains(current) ? current : found.first());
    log("搜索到控制器：" + found.join("，"));
}

void MainForm::openCard()
{
    const QString ip = ui->cmb_ip->currentText().trimmed();
    card.open(ip);
    wheel = std::make_unique<HandwheelController>(card);
    connect(wheel.get(), &HandwheelController::stateChanged, this, [this](const QString &message) {
        if (sender() != wheel.get() || !wheel) return;
        log(message);
        updateWheelDisplay();
        updateButtons();
    }, Qt::QueuedConnection);
    connect(wheel.get(), &HandwheelController::fault, this, [this](const QString &message) {
        if (sender() != wheel.get() || !wheel) return;
        log(message);
        updateButtons();
        if (!message.contains("IN0/IN1")) QMessageBox::warning(this, "手轮故障", message);
    }, Qt::QueuedConnection);
    ui->lbl_card->setText("已连接 " + ip);
    ui->lbl_card->setStyleSheet("color: seagreen; font-weight: bold;");
    log("已连接板卡 " + ip);
    guarded([&] {
        card.setAxisType(HandwheelController::Source, 3);
        card.setUnits(HandwheelController::Source, 1);
    });
    for (int a = 0; a < 3; ++a) guarded([&] { applyUnits(a, true); });
    for (int pin = 0; pin < int(invertChecks.size()); ++pin)
        guarded([&] { invertChecks[pin]->setChecked(card.inverted(pin)); });
    for (int a = 0; a < 4; ++a) guarded([&] {
        log(QString("AXIS%1: ATYPE=%2，UNITS=%3，ENABLE=%4").arg(a).arg(card.axisType(a))
            .arg(card.units(a)).arg(card.enabled(a)));
    });
    emergency = false;
    if (!card.estopNormal()) {
        log("急停未复位，跳过自动上使能");
        refresh();
        return;
    }
    for (int a = 0; a < 3; ++a) guarded([&] {
        require(card.estopNormal(), "急停未复位");
        card.servo(a, true);
        log(axisName(a) + " 轴已自动上使能");
    });
}

void MainForm::disconnectCard()
{
    stopMotion(true);
    card.close();
    wheel.reset();
    jogAxis = homeAxis = -1;
    emergency = false;
    emergencyStopPending = false;
    previousCountTime = -1;
    ui->lbl_card->setText("未连接");
    ui->lbl_card->setStyleSheet("color: gray; font-weight: bold;");
    ui->lbl_count->setText("手轮计数（AXIS3）：0");
    ui->lbl_count->setStyleSheet("");
    for (auto &axis : axes) {
        axis.homeState->setText("未回零");
        axis.homeState->setStyleSheet("");
        axis.state->setText("—");
        axis.enabled->setText("—");
        for (auto *label : {axis.actual,axis.demand,axis.velocity,axis.position,axis.speed})
            label->setText("—");
    }
    for (auto *check : invertChecks) check->setChecked(false);
    refreshIO();
    updateWheelDisplay();
    log("已断开板卡连接");
}

void MainForm::stopMotion(bool disable)
{
    QStringList failures;
    auto attempt = [&](auto action) {
        try { action(); } catch (const std::exception &e) { failures << errorText(e); }
    };
    if (homeAxis >= 0) finishHome("回零中止", false);
    attempt([&] { stopJog(); });
    if (wheel) attempt([&] { wheel->stop(); });
    attempt([&] { card.rapidStop(); });
    if (disable) attempt([&] { card.disableAll(); });
    if (!failures.isEmpty()) throw std::runtime_error(failures.join("；").toStdString());
}

void MainForm::toggleWheel()
{
    if (running()) { wheel->stop(); return; }
    require(wheel != nullptr && homeAxis < 0, "请先连接板卡并结束回零");
    WheelSettings settings;
    settings.mmPerCount = ui->num_mm_per_count->value();
    settings.motion.accel = settings.motion.decel = value(ui->num_follow_accel);
    settings.motion.startSpeed = value(ui->num_follow_lspeed);
    settings.motion.sRamp = value(ui->num_follow_sramp);
    for (int a = 0; a < 3; ++a) {
        settings.positive[a] = axes[a].posLimit->value();
        settings.negative[a] = axes[a].negLimit->value();
    }
    wheel->enable(settings);
}

void MainForm::setServo(bool enable)
{
    require(!running(), "请先停用手轮");
    if (enable) require(card.estopNormal(), "急停未复位");
    card.servo(selected(), enable);
    log(axisName(selected()) + (enable ? " 轴已上使能" : " 轴已下使能"));
}

void MainForm::zeroPosition()
{
    require(!running(), "请先停用手轮");
    card.setPosition(selected(), 0);
    log(axisName(selected()) + " 轴位置已清零");
}

void MainForm::applyUnits(int a, bool verbose)
{
    require(!running() && card.idle(a), "请先停用手轮并等待轴停止，再修改脉冲当量");
    card.setUnits(a, axes[a].units->value());
    const float actual = card.units(a);
    if (verbose) log(QString("AXIS%1 脉冲当量读回 %2 脉冲/mm").arg(a).arg(actual));
}

void MainForm::checkMotion(int a)
{
    require(card.connected() && !running() && homeAxis < 0, "请先连接板卡并结束手轮随动或回零");
    require(card.estopNormal(), "急停未复位");
    require(card.idle(a), "轴正在运动，请先停止");
    require(card.enabled(a), "请先给所选轴上使能");
}

void MainForm::jog(int a, bool positive)
{
    if (jogAxis >= 0) stopJog();
    checkMotion(a);
    require(card.input((positive ? axes[a].posLimit : axes[a].negLimit)->value()) != 1,
            "该方向极限已触发，禁止点动");
    applyUnits(a, false);
    card.jog(a, positive, {value(ui->num_speed),value(ui->num_acc),value(ui->num_dec)});
    jogAxis = a;
    jogPositive = positive;
    log("点动 " + axisName(a) + (positive ? "+" : "-"));
}

void MainForm::stopJog()
{
    if (jogAxis < 0) return;
    card.cancel(jogAxis);
    jogAxis = -1;
}

void MainForm::moveAxis(bool absolute)
{
    const int a = selected();
    checkMotion(a);
    applyUnits(a, true);
    const float target = value(ui->num_distance);
    MotionParams parameters{value(ui->num_move_speed), value(ui->num_move_acc),
        value(ui->num_move_dec), value(ui->num_vel_min), value(ui->num_sramp)};
    card.move(a, absolute, target, parameters);
    log(QString("%1 轴%2 %3 mm，速度 %4 mm/s").arg(axisName(a))
        .arg(absolute ? "绝对运动到" : "相对运动").arg(target).arg(parameters.speed));
}

void MainForm::stopAxis()
{
    if (homeAxis >= 0) {
        card.cancel(homeAxis);
        finishHome("回零中止", false);
    }
    card.cancel(selected());
    log("已停止 " + axisName(selected()) + " 轴");
}

void MainForm::resetAlarm()
{
    if (QMessageBox::question(this, "驱动器报警复位",
            "将停止全部运动，断开并重新使能 X/Y/Z 轴。是否继续？",
            QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Ok) return;
    auto status = [&] {
        QStringList states;
        for (int a = 0; a < 3; ++a) states << QString("%1=0x%2").arg(axisName(a)).arg(card.axisStatus(a),0,16);
        return states.join("，");
    };
    guarded([&] { log("复位前 " + status()); });
    stopMotion(true);
    for (int a = 0; a < 3; ++a)
        if (!card.clearAxisStatus(a)) log(axisName(a) + " 轴未确认清除状态位");
    QThread::msleep(150);
    for (int a = 0; a < 3; ++a) {
        require(card.estopNormal(), "急停仍处于按下状态，已停止运动，禁止重新上使能");
        card.servo(a, true);
    }
    log("复位后 " + status());
}

void MainForm::startHome(int a)
{
    checkMotion(a);
    applyUnits(a, true);
    const auto &view = axes[a];
    if (card.input(view.homePin->value()) == 0) {
        card.setPosition(a, 0);
        view.homeState->setText("已在原点，位置已清零");
        view.homeState->setStyleSheet("color: seagreen;");
        log(axisName(a) + " 轴已在原点，位置已清零");
        return;
    }
    require(card.input(view.posLimit->value()) != 1, "正极限已触发，无法回零");
    homeParams = {value(view.homeSpeed), value(ui->num_move_acc), value(ui->num_move_dec)};
    if (card.input(view.negLimit->value()) == 1) {
        phase = HomePhase::SettleReverse;
        view.homeState->setText("已在负极限，等待反向");
    } else {
        card.jog(a, false, homeParams);
        phase = HomePhase::Negative;
        view.homeState->setText("回零中（负向找原点）");
    }
    homeAxis = a;
    phaseTime.start();
    view.homeState->setStyleSheet("color: darkorange;");
    log(QString("%1 轴开始回零，原点 IN%2，正极限 IN%3，负极限 IN%4，速度 %5 mm/s")
        .arg(axisName(a)).arg(view.homePin->value()).arg(view.posLimit->value())
        .arg(view.negLimit->value()).arg(homeParams.speed));
}

void MainForm::finishHome(const QString &message, bool success)
{
    if (homeAxis < 0) return;
    axes[homeAxis].homeState->setText(message);
    axes[homeAxis].homeState->setStyleSheet(success ? "color: seagreen;" : "color: indianred;");
    log(axisName(homeAxis) + " 轴" + message);
    homeAxis = -1;
    homeAbortPending = false;
    updateButtons();
}

void MainForm::tickMotion()
{
    if (jogAxis >= 0) guarded([&] {
        const auto &view = axes[jogAxis];
        if (card.input((jogPositive ? view.posLimit : view.negLimit)->value()) == 1) {
            stopJog();
            log("触发方向极限，已停止点动");
        }
    });
    if (homeAxis < 0) return;
    try { tickHome(); }
    catch (const std::exception &e) {
        // Keep the monitor active until the stop is acknowledged.
        try { card.cancel(homeAxis); }
        catch (const std::exception &stopError) {
            log("回零停止未确认：" + errorText(stopError));
            homeAbortPending = true;
            return;
        }
        finishHome("回零中止：" + errorText(e), false);
        homeAbortPending = false;
    }
}

void MainForm::tickHome()
{
    require(!homeAbortPending, "正在重试停止回零");
    require(phaseTime.elapsed() <= 120000, "回零超时");
    const int a = homeAxis;
    const auto &view = axes[a];
    if (phase == HomePhase::SettleZero) {
        if (!card.idle(a)) return;
        card.setPosition(a, 0);
        finishHome("回零完成，位置已清零", true);
        return;
    }
    if (card.input(view.homePin->value()) == 0) {
        card.cancel(a);
        phase = HomePhase::SettleZero;
        phaseTime.restart();
        view.homeState->setText("到原点，停止中…");
        return;
    }
    require(card.input(view.posLimit->value()) != 1, "已到正极限，未找到原点");
    if (phase == HomePhase::SettleReverse) {
        if (phaseTime.elapsed() < 200 || !card.idle(a)) return;
        card.jog(a, true, homeParams);
        phase = HomePhase::Positive;
        phaseTime.restart();
        view.homeState->setText("回零中（正向找原点）");
    } else if (phase == HomePhase::Negative && card.input(view.negLimit->value()) == 1) {
        card.cancel(a);
        phase = HomePhase::SettleReverse;
        phaseTime.restart();
        view.homeState->setText("遇负极限，等待反向");
    }
}

void MainForm::refreshIO()
{
    const bool connected = card.connected();
    auto update = [&](QLabel *label, int pin, bool output) {
        if (connected) {
            try {
                bool on = (output ? card.output(pin) : card.input(pin)) == 1;
                label->setText(output ? (on ? "已输出" : "未输出") : (on ? "有信号" : "无信号"));
                lamp(label, on);
                return;
            } catch (const std::exception &) { /* Mark this channel unreadable. */ }
        }
        label->setText("—");
        lamp(label, false);
    };
    for (int pin = 0; pin < int(inputLabels.size()); ++pin) update(inputLabels[pin],pin,false);
    for (int pin = 0; pin < int(outputLabels.size()); ++pin) update(outputLabels[pin],pin,true);
    ui->lbl_io_message->setText(connected
        ? "绿色：有信号/已输出；灰色：无信号/未输出。IN0、IN1、IN16-21 与 OUT12-15 为功能点只读。"
        : "未连接：绿色为有信号，灰色为无信号；输入可勾选反转，输出点击切换。");
}

void MainForm::refresh()
{
    if (!card.connected()) return;
    try {
        const bool active = !card.estopNormal();
        if (active && !emergency) emergencyStopPending = true;
        if (emergencyStopPending) {
            emergency = true;
            stopMotion(true);
            emergencyStopPending = false;
            log("急停按下，已停止运动并断开 X/Y/Z 使能");
        } else if (!active && emergency) {
            emergency = false;
            log("急停已释放，请手动重新上使能");
        }
    } catch (const std::exception &e) { log(errorText(e)); }
    try {
        const std::array<QFrame*,8> dots{ui->io_dots_IN0,ui->io_dots_IN1,ui->io_dots_IN16,
            ui->io_dots_IN17,ui->io_dots_IN18,ui->io_dots_IN19,ui->io_dots_IN20,ui->io_dots_IN21};
        constexpr int pins[]{0,1,16,17,18,19,20,21};
        for (int i = 0; i < 8; ++i) lamp(dots[i], card.input(pins[i]) == 1, i < 2);
        lamp(ui->io_dots_OUT1, card.output(1) == 1);
        const double count = card.position(HandwheelController::Source);
        const qint64 now = clock.elapsed();
        const double rate = previousCountTime >= 0 && now > previousCountTime
            ? (count-previousCount)*1000.0/(now-previousCountTime) : 0;
        previousCountTime = now;
        previousCount = count;
        ui->lbl_count->setText(QString("手轮计数（AXIS3）：%1   %2 /s").arg(count,0,'f',3).arg(rate,0,'f',0));
        ui->lbl_count->setStyleSheet(std::abs(rate) > HandwheelController::MaxRate ? "color: red;" : "");
        for (int a = 0; a < 3; ++a) {
            auto &view = axes[a];
            const QString position = QString::number(card.position(a),'f',3);
            const QString speed = QString::number(card.speed(a),'f',1);
            const bool idle = card.idle(a), enabled = card.enabled(a);
            view.position->setText(position);
            view.actual->setText(position);
            view.speed->setText(speed);
            view.velocity->setText(speed);
            view.demand->setText(QString::number(card.demandPosition(a),'f',3));
            view.state->setText(idle ? (enabled ? "停止" : "未使能") : "运动");
            view.state->setStyleSheet(idle ? "color: dimgray;" : "color: seagreen;");
            view.enabled->setText(enabled ? "已使能" : "未使能");
            view.enabled->setStyleSheet(enabled ? "color: seagreen;" : "color: dimgray;");
        }
    } catch (const std::exception &) { /* Retry transient read failures next cycle. */ }
    if (ui->tabs->currentWidget() == ui->tab_io && ++ioTicks >= 2) {
        ioTicks = 0;
        refreshIO();
    }
    updateWheelDisplay();
    updateButtons();
}

void MainForm::updateWheelDisplay()
{
    const int a = wheel ? wheel->axis() : -1;
    const int multiplier = wheel ? wheel->multiplier() : 0;
    ui->lbl_axis_selection->setText("当前轴：" + (a >= 0 ? axisName(a) : QString("—")));
    ui->lbl_gear_selection->setText("当前倍率：" + (multiplier ? QString("×%1").arg(multiplier) : QString("—")));
    ui->lbl_ratio->setText("随动比率：" + (a >= 0 ? QString::number(wheel->ratio(),'f',4) : QString("—")));
    ui->lbl_led->setText(running() ? "OUT1 手轮指示灯：亮" : "OUT1 手轮指示灯：灭");
    lamp(ui->led_panel, running());
}

void MainForm::updateButtons()
{
    const bool online = card.connected(), active = running();
    const bool motion = online && !active && homeAxis < 0 && !emergency;
    ui->btn_connect->setText(online ? "断开连接" : "连接板卡");
    ui->cmb_ip->setEnabled(!online);
    ui->btn_search->setEnabled(!online);
    ui->btn_handwheel->setEnabled(online && (active || (!emergency && homeAxis < 0)));
    ui->btn_handwheel->setText(active ? "停用手轮" : "启用手轮");
    ui->btn_handwheel->setStyleSheet(active
        ? "font-weight: bold; font-size: 11pt; background: mediumseagreen; color: white;"
        : "font-weight: bold; font-size: 11pt; background: white;");
    ui->btn_reset_estop->setEnabled(online && !active && wheel && wheel->latched());
    for (auto *control : {ui->num_mm_per_count,ui->num_follow_accel,ui->num_follow_sramp,ui->num_follow_lspeed})
        control->setEnabled(!active);
    ui->btn_zero_count->setEnabled(online && !active);
    for (auto *button : {ui->btn_enable,ui->btn_disable,ui->btn_zero_pos,ui->btn_move_relative,
                         ui->btn_move_absolute,ui->btn_axis_enable,ui->btn_axis_disable})
        button->setEnabled(motion);
    for (auto *control : {ui->num_move_speed,ui->num_move_acc,ui->num_move_dec,
                          ui->num_vel_min,ui->num_sramp,ui->num_distance}) control->setEnabled(motion);
    ui->cmb_axis_motion->setEnabled(motion);
    ui->btn_stop_all->setEnabled(online);
    ui->btn_move_stop->setEnabled(online);
    ui->btn_axis_zero->setEnabled(online && !active);
    ui->btn_alarm_reset->setEnabled(online && !active);
    for (auto &view : axes) {
        view.minus->setEnabled(motion);
        view.plus->setEnabled(motion);
        view.home->setEnabled(motion);
        view.units->setEnabled(!active);
        view.apply->setEnabled(online && !active);
    }
    for (int pin = 0; pin < int(inputLabels.size()); ++pin)
        invertChecks[pin]->setEnabled(online && !fixedInput(pin));
    for (int pin = 0; pin < int(outputLabels.size()); ++pin)
        outputButtons[pin]->setEnabled(online && pin < 12);
}
