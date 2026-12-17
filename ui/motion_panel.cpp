#include "motion_panel.h"
#include "motion_settings.h"
#include "program_editor.h"
#include <QGridLayout>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QResizeEvent>
#include <QStyle>

namespace studio::ui {
namespace {
QWidget *scrollPage(QWidget *page)
{
    auto *view = new QScrollArea;
    view->setFrameStyle(QFrame::NoFrame);
    view->setWidgetResizable(true);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setWidget(page);
    view->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    return view;
}

QLabel *wheelReading(QVBoxLayout *layout, const QString &title)
{
    auto *row = line();
    row->addWidget(label(title,"muted"));
    row->addStretch();
    auto *value = label("—","strong");
    row->addWidget(value);
    layout->addLayout(row);
    return value;
}
} // namespace

MotionPanel::MotionPanel(MotionService *worker) : worker_(worker)
{
    setProperty("role","sidebar");
    setObjectName("motionPanel");
    setFixedWidth(368);
    auto *body = stack(this,0,10);
    body->setContentsMargins(17,14,17,14);
    auto *heading = line();
    heading->addWidget(label("电机控制","title"));
    heading->addStretch();
    status_ = new Status("未连接");
    heading->addWidget(status_);
    body->addLayout(heading);

    auto *link = line(6);
    address_ = choice({"192.168.0.11"});
    address_->setEditable(true);
    address_->setInsertPolicy(QComboBox::NoInsert);
    address_->setObjectName("boardAddress");
    address_->setAccessibleName("ZMC404 控制卡 IPv4 地址");
    address_->lineEdit()->setMaxLength(15);
    address_->lineEdit()->setPlaceholderText("控制卡 IP 地址");
    search_ = button({},"plain",Glyph::Search,"搜索控制卡");
    search_->setFixedWidth(36);
    connection_ = button("连接板卡","primary");
    connection_->setObjectName("connectCard");
    connection_->setFixedWidth(91);
    link->addWidget(address_,1);
    link->addWidget(search_);
    link->addWidget(connection_);
    body->addLayout(link);
    body->addWidget(axisMonitor());
    mode_ = new Segments({"手动","组合","手轮","I/O","设置"});
    mode_->setObjectName("motionTabs");
    body->addWidget(mode_);
    pages_ = new QStackedWidget;
    pages_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    pages_->addWidget(scrollPage(manualPage()));
    editor_ = new ProgramEditor;
    pages_->addWidget(scrollPage(editor_));
    pages_->addWidget(scrollPage(wheelPage()));
    pages_->addWidget(scrollPage(ioPage()));
    settings_ = new MotionSettingsEditor;
    pages_->addWidget(scrollPage(settings_));
    body->addWidget(pages_,1);

    body->addWidget(divider());
    auto *feedback = line(5);
    notice_ = label("等待连接控制卡","muted");
    notice_->setObjectName("motionNotice");
    notice_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    feedback->addWidget(notice_,1);
    emergency_ = button("模拟急停","red");
    emergency_->setObjectName("simulateEmergency");
    emergency_->setToolTip("仅操作模拟板卡的急停输入");
    feedback->addWidget(emergency_);
    reset_ = button("复位","link");
    reset_->setObjectName("resetFault");
    feedback->addWidget(reset_);
    body->addLayout(feedback);
    stop_ = button("停止全部运动     Esc","stop",Glyph::Stop,"停止全部电机运动并取消组合任务 (Esc)");
    stop_->setObjectName("stopAll");
    body->addWidget(stop_);

    connect(mode_, &Segments::changed, this, &MotionPanel::selectMode);
    connect(stop_, &QPushButton::pressed, this, &MotionPanel::stop);
    connect(reset_, &QPushButton::clicked, this, [this] {
        worker_->submit([](auto &worker) { worker.resetFault(); });
    });
    connect(emergency_, &QPushButton::clicked, this, [this] {
        worker_->submit([active = !state_.emergency](auto &worker) { worker.simulateEmergency(active); });
    });
    connect(search_, &QPushButton::clicked, this, [this] {
        if (demo_ || connecting_ || state_.online) return;
        setConnecting(true);
        notice("正在搜索控制卡…");
        connectingId_ = worker_->submit([](auto &worker) { worker.search(); });
    });
    connect(connection_, &QPushButton::clicked, this, &MotionPanel::connectCard);
    connect(worker_, &MotionService::commandFinished, this, [this](quint64 commandId) {
        if (connecting_ && commandId == connectingId_) setConnecting(false);
    });
    connect(worker_, &MotionService::addressesFound, this, [this](const QStringList &addresses) {
        if (addresses.isEmpty() || demo_) return;
        address_->clear();
        address_->addItems(addresses);
    });
    connect(worker_, &MotionService::ioChanged, this, &MotionPanel::showIO);
    connect(worker_, &MotionService::settingsApplied, this, &MotionPanel::remember);
    connect(worker_, &MotionService::logMessage, this, &MotionPanel::notice);
    connect(settings_, &MotionSettingsEditor::requested, this, &MotionPanel::apply);
    connect(editor_, &ProgramEditor::runRequested, this, &MotionPanel::programRequested);
    connect(editor_, &ProgramEditor::message, this, &MotionPanel::notice);
    refresh();
}

void MotionPanel::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    const bool compact = height() < 740;
    if (compact == compact_) return;
    compact_ = compact;
    layout()->setContentsMargins(17,compact ? 8 : 14,17,compact ? 8 : 14);
    layout()->setSpacing(compact ? 6 : 10);
    for (auto *button : jog_) {
        button->setProperty("compact",compact);
        button->style()->unpolish(button);
        button->style()->polish(button);
        button->updateGeometry();
    }
}

QWidget *MotionPanel::axisMonitor()
{
    auto *container = panel("inset");
    auto *grid = new QGridLayout(container);
    grid->setContentsMargins(11,8,11,9);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);
    const QStringList headers{"轴","位置 (mm)","速度 (mm/s)","限位","使能"};
    for (int col = 0; col < headers.size(); ++col) {
        auto *caption = label(headers[col],"muted");
        grid->addWidget(caption,0,col,Qt::AlignCenter);
    }
    grid->setColumnStretch(1,6);
    grid->setColumnStretch(2,5);
    for (int i = 0; i < axisCount; ++i) {
        auto *name = label(axisName(i),"axis");
        name->setFixedSize(24,24);
        name->setAlignment(Qt::AlignCenter);
        grid->addWidget(name,i+1,0);
        positions_[i] = label("—","reading");
        positions_[i]->setObjectName("position" + axisName(i));
        speeds_[i] = label("—","muted");
        limits_[i] = label("—","muted");
        enabled_[i] = new Switch("使能 " + axisName(i) + " 轴");
        enabled_[i]->setObjectName("enable" + axisName(i));
        grid->addWidget(positions_[i],i+1,1,Qt::AlignCenter);
        grid->addWidget(speeds_[i],i+1,2,Qt::AlignCenter);
        grid->addWidget(limits_[i],i+1,3,Qt::AlignCenter);
        grid->addWidget(enabled_[i],i+1,4,Qt::AlignCenter);
        connect(enabled_[i], &Switch::clicked, this, [this,i](bool on) {
            enabled_[i]->setChecked(state_.axes[i].enabled);
            if (!state_.ready()) return;
            worker_->submit([i,on](auto &worker) { worker.enable(i,on); });
        });
    }
    return container;
}

QWidget *MotionPanel::manualPage()
{
    auto *page = new QWidget;
    auto *layout = stack(page,0,10);
    auto *top = line();
    top->addWidget(label("手动微调","heading"));
    top->addStretch();
    jogMode_ = new Segments({"按住点动","单步移动"});
    jogMode_->setFixedWidth(186);
    jogMode_->setObjectName("jogMode");
    top->addWidget(jogMode_);
    layout->addLayout(top);
    auto *values = line();
    speed_ = number(20,0.001,100000,3,1);
    speed_->setObjectName("manualSpeed");
    distance_ = number(1,0.001,maxMillimeters,3,0.1);
    distance_->setObjectName("stepLength");
    values->addWidget(field("速度 (mm/s)",speed_),1);
    values->addWidget(field("单步距离 (mm)",distance_),1);
    layout->addLayout(values);
    auto *pad = new QGridLayout;
    pad->setHorizontalSpacing(9);
    pad->setVerticalSpacing(7);
    for (int i = 0; i < int(jog_.size()); ++i) {
        const int axis = i / 2;
        const bool positive = i % 2;
        const QString name = axisName(axis);
        auto *key = button(name + (positive ? "   +" : "   −"),"jog");
        key->setObjectName("jog" + name + (positive ? "Plus" : "Minus"));
        key->setToolTip(name + (positive ? " 轴正向" : " 轴负向"));
        key->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        key->setMaximumHeight(63);
        key->setAutoRepeat(false);
        pad->addWidget(key,axis,positive ? 1 : 0);
        jog_[i] = key;
        connect(key, &QPushButton::pressed, this, [this,key,axis,positive] {
            if (!state_.ready() || jogHeld_ || jogMode_->index() != 0) return;
            heldButton_ = key;
            jogHeld_ = true;
            worker_->submit([axis,positive,speed = speed_->value()](auto &worker) {
                worker.startJog(axis,positive,speed);
            });
        });
        connect(key, &QPushButton::released, this, [this,key] {
            if (key == heldButton_) releaseJog();
        });
        connect(key, &QPushButton::clicked, this, [this,axis,positive] {
            if (jogMode_->index() == 1) runSingle(axis,false,(positive ? 1 : -1) * distance_->value());
        });
    }
    layout->addLayout(pad,1);
    layout->addWidget(divider());
    auto *target = line();
    target->addWidget(label("单轴定位","heading"));
    target->addStretch();
    moveMode_ = new Segments({"相对","绝对"});
    moveMode_->setFixedWidth(140);
    moveMode_->setObjectName("moveMode");
    target->addWidget(moveMode_);
    layout->addLayout(target);
    auto *move = line();
    axis_ = choice({"X 轴","Y 轴","Z 轴"});
    axis_->setObjectName("positionAxis");
    axis_->setFixedWidth(73);
    destination_ = number(1,-maxMillimeters,maxMillimeters,3,0.1," mm");
    destination_->setObjectName("destination");
    destination_->setAccessibleName("定位距离或坐标（毫米）");
    position_ = button("移动","primary",Glyph::Play);
    position_->setObjectName("moveAxis");
    move->addWidget(axis_);
    move->addWidget(destination_,1);
    move->addWidget(position_);
    layout->addLayout(move);
    auto *actions = line();
    home_ = button("回原点","plain",Glyph::Home);
    home_->setObjectName("homeAxis");
    zero_ = button("位置清零","plain",Glyph::Crosshair);
    zero_->setObjectName("zeroAxis");
    actions->addWidget(home_,1);
    actions->addWidget(zero_,1);
    layout->addLayout(actions);
    connect(jogMode_, &Segments::changed, this, [this] { releaseJog(); refresh(); });
    connect(axis_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(position_, &QPushButton::clicked, this, [this] {
        runSingle(axis_->currentIndex(),moveMode_->index() == 1,destination_->value());
    });
    connect(home_, &QPushButton::clicked, this, [this] {
        worker_->submit([index = axis_->currentIndex()](auto &worker) { worker.home(index); });
    });
    connect(zero_, &QPushButton::clicked, this, [this] {
        worker_->submit([index = axis_->currentIndex()](auto &worker) { worker.zero(index); });
    });
    return page;
}

QWidget *MotionPanel::wheelPage()
{
    auto *page = new QWidget;
    auto *content = stack(page,0,10);
    auto *info = panel("inset");
    auto *layout = stack(info,12,12);
    layout->addWidget(label("手轮随动","heading"));
    gear_ = wheelReading(layout,"选轴与倍率");
    encoder_ = wheelReading(layout,"编码器计数");
    rate_ = wheelReading(layout,"计数速度");
    ratio_ = wheelReading(layout,"随动比率");
    auto *tools = line();
    wheel_ = button("启用手轮","primary");
    wheel_->setObjectName("toggleWheel");
    zeroCounter_ = button("计数清零");
    tools->addWidget(wheel_,1);
    tools->addWidget(zeroCounter_,1);
    layout->addLayout(tools);
    content->addWidget(info);

    simWheel_ = panel("inset");
    auto *sim = stack(simWheel_,12,9);
    sim->addWidget(label("模拟手轮","strong"));
    simKeys_ = new QWidget;
    auto *keys = stack(simKeys_,0,8);
    auto *selectors = line();
    wheelAxis_ = choice({"X 轴","Y 轴","Z 轴"});
    wheelGear_ = choice({"× 1","× 10","× 100"},1);
    wheelAxis_->setObjectName("demoWheelAxis");
    wheelGear_->setObjectName("demoWheelGear");
    connect(wheelAxis_, &QComboBox::currentIndexChanged, this, &MotionPanel::selectSimulatedWheel);
    connect(wheelGear_, &QComboBox::currentIndexChanged, this, &MotionPanel::selectSimulatedWheel);
    selectors->addWidget(wheelAxis_,1);
    selectors->addWidget(wheelGear_,1);
    keys->addLayout(selectors);
    auto *buttons = line();
    for (int delta : {-100,100}) {
        auto *key = button(delta > 0 ? "+ 100 计数" : "− 100 计数","tint");
        turn_[delta > 0] = key;
        key->setObjectName(delta > 0 ? "demoWheelForward" : "demoWheelBackward");
        buttons->addWidget(key,1);
        connect(key, &QPushButton::clicked, this, [this,delta] {
            worker_->submit([axis = wheelAxis_->currentIndex(),gear = wheelGear_->currentIndex(),delta]
                            (auto &worker) { worker.simulateWheel(axis,gear,delta); });
        });
    }
    keys->addLayout(buttons);
    sim->addWidget(simKeys_);
    content->addWidget(simWheel_);
    auto *hint = label("AXIS3 接手轮编码器。启用期间，点动、定位、回零和组合操作会锁定。","muted");
    hint->setWordWrap(true);
    content->addWidget(hint);
    content->addStretch();
    connect(wheel_, &QPushButton::clicked, this, [this] {
        const bool on = state_.activity != Activity::Wheel;
        worker_->submit([on](auto &worker) { worker.setWheel(on); });
        if (on && demo_) selectSimulatedWheel();
    });
    connect(zeroCounter_, &QPushButton::clicked, this, [this] {
        worker_->submit([](auto &worker) { worker.zeroEncoder(); });
    });
    return page;
}

void MotionPanel::selectSimulatedWheel()
{
    if (!demo_) return;
    for (auto *key : turn_) key->setEnabled(false);
    worker_->submit([axis = wheelAxis_->currentIndex(),gear = wheelGear_->currentIndex()]
                    (auto &worker) { worker.simulateWheel(axis,gear,0); });
}

QWidget *MotionPanel::ioPage()
{
    auto *page = new QWidget;
    auto *content = stack(page,0,10);
    auto *inputs = panel("inset");
    auto *layout = stack(inputs,10,9);
    layout->addWidget(label("数字输入","strong"));
    auto *grid = new QGridLayout;
    grid->setSpacing(5);
    QStringList options;
    for (int pin = 0; pin < int(inputs_.size()); ++pin) {
        auto *item = label(QString("IN%1  —").arg(pin),"muted");
        inputs_[pin] = item;
        grid->addWidget(item,pin / 4,pin % 4);
        if (!fixedInput(pin)) options.append(QString("IN%1").arg(pin));
    }
    layout->addLayout(grid);
    auto *settings = line();
    invertPin_ = choice(options);
    for (int i = 0; i < options.size(); ++i) invertPin_->setItemData(i, options[i].mid(2).toInt());
    invert_ = new Switch("反转所选输入的极性");
    settings->addWidget(label("输入极性反转","muted"));
    settings->addWidget(invertPin_,1);
    settings->addWidget(invert_);
    layout->addLayout(settings);
    content->addWidget(inputs);

    auto *outputs = panel("inset");
    auto *out = stack(outputs,10,9);
    out->addWidget(label("数字输出","strong"));
    auto *matrix = new QGridLayout;
    matrix->setSpacing(8);
    for (int pin = 0; pin < int(outputs_.size()); ++pin) {
        const auto name = QString("OUT%1").arg(pin);
        auto *toggle = new Switch(name);
        outputs_[pin] = toggle;
        if (pin == 1 || pin >= 12) toggle->setToolTip("由手轮或轴使能管理");
        auto *row = line();
        row->addWidget(label(name,"muted"));
        row->addStretch();
        row->addWidget(toggle);
        matrix->addLayout(row,pin/2,pin%2);
        connect(toggle, &Switch::clicked, this, [this,pin](bool on) {
            outputs_[pin]->setChecked(io_.outputs[pin]);
            worker_->submit([pin,on](auto &worker) { worker.setOutput(pin,on); });
        });
    }
    out->addLayout(matrix);
    content->addWidget(outputs);
    auto *hint = label("空闲时刷新。IN0、IN1 为急停，IN16–21 为手轮选轴与倍率。OUT1、OUT12–15 仅显示状态。","muted");
    hint->setWordWrap(true);
    content->addWidget(hint);
    content->addStretch();
    connect(invertPin_, &QComboBox::currentIndexChanged, this, [this] {
        invert_->setChecked(io_.inverted[invertPin_->currentData().toInt()]);
    });
    connect(invert_, &Switch::clicked, this, [this](bool on) {
        const int pin = invertPin_->currentData().toInt();
        invert_->setChecked(io_.inverted[pin]);
        worker_->submit([pin,on](auto &worker) { worker.invertInput(pin,on); });
    });
    return page;
}

void MotionPanel::showIO(const DigitalIO &io)
{
    io_ = io;
    for (int pin = 0; pin < int(inputs_.size()); ++pin) {
        auto *item = inputs_[pin];
        item->setText(QString("IN%1   %2").arg(pin).arg(io.inputs[pin] ? "1" : "0"));
        item->setStyleSheet(io.inputs[pin] ? "color:#167849;font-weight:600" : "");
        item->setToolTip(io.inverted[pin] ? "极性已反转" : "原始极性");
    }
    for (int pin = 0; pin < int(outputs_.size()); ++pin) outputs_[pin]->setChecked(io.outputs[pin]);
    invert_->setChecked(io.inverted[invertPin_->currentData().toInt()]);
}

void MotionPanel::setDemo(bool active)
{
    if (demo_ == active) return;
    demo_ = active;
    editor_->setDemo(active);
    const auto &config = demo_ ? demoConfig_ : realConfig_;
    settings_->display(config);
    speed_->setValue(config.profile.speed);
    if (active) {
        address_->lineEdit()->setPlaceholderText("模拟控制卡");
        address_->setProperty("savedIp",address_->currentText());
        address_->setEditText("ZMC404 · 模拟");
        connectCard();
    } else {
        address_->setEditText(address_->property("savedIp").toString());
        address_->lineEdit()->setPlaceholderText("控制卡 IP 地址");
        mode_->select(0);
        jogMode_->select(0);
        moveMode_->select(0);
        distance_->setValue(1);
        destination_->setValue(0);
        axis_->setCurrentIndex(0);
    }
    refresh();
}

void MotionPanel::connectCard()
{
    if (connecting_) return;
    if (state_.online) {
        releaseJog();
        worker_->requestStop(true);
        return;
    }
    setConnecting(true);
    notice(demo_ ? "启动模拟控制卡…" : "正在连接控制卡…");
    connectingId_ = worker_->submit([ip = address_->currentText().trimmed(),simulate = demo_,
                     config = demo_ ? demoConfig_ : realConfig_](auto &worker) {
        worker.open(ip,simulate,config,simulate);
    });
}

void MotionPanel::setConnecting(bool busy)
{
    connecting_ = busy;
    refresh();
    emit connectionBusy(busy);
}

void MotionPanel::present(const MotionState &state)
{
    const bool lost = state_.online && !state.online;
    state_ = state;
    if (lost) {
        io_ = {};
        for (int i = 0; i < int(inputs_.size()); ++i) {
            inputs_[i]->setText(QString("IN%1  —").arg(i));
            inputs_[i]->setStyleSheet({});
        }
        for (auto *item : outputs_) item->setChecked(false);
        invert_->setChecked(false);
    }
    refresh();
}

void MotionPanel::selectMode(int index)
{
    releaseJog();
    pages_->setCurrentIndex(index);
    worker_->submit([on = index == 3](auto &worker) { worker.watchIO(on); });
}

void MotionPanel::notice(const QString &text)
{
    notice_->setToolTip(text);
    const int width = qMax(135,notice_->width());
    setText(notice_,notice_->fontMetrics().elidedText(text,Qt::ElideRight,width));
    emit message(text);
}

void MotionPanel::stop()
{
    jogHeld_ = false;
    heldButton_ = nullptr;
    worker_->requestStop();
    emit stopRequested();
}

void MotionPanel::releaseJog()
{
    if (!jogHeld_) return;
    jogHeld_ = false;
    heldButton_ = nullptr;
    // A tap can end before the driver has even received the queued press.
    // Invalidate that request instead of starting a delayed jog after release.
    if (state_.activity == Activity::Jog)
        worker_->submit([](auto &worker) { worker.endJog(); });
    else
        worker_->requestStop();
}

void MotionPanel::runSingle(int axis, bool absolute, double mm)
{
    if (!state_.ready() || axis < 0 || axis >= axisCount) return;
    Step step;
    step.selected.fill(false);
    step.selected[axis] = true;
    step.mm[axis] = mm;
    step.absolute = absolute;
    step.speed = speed_->value();
    step.settleMs = 0;
    emit programRequested(Program{step});
}

void MotionPanel::apply(const MotionSettings &settings)
{
    const auto error = validateSettings(settings);
    if (!error.isEmpty()) {
        notice(error);
        return;
    }
    if (state_.online) worker_->submit([settings](auto &worker) { worker.apply(settings); });
    else {
        remember(settings);
        notice("本次连接使用新设置，板卡当量需另行应用");
    }
}

void MotionPanel::remember(const MotionSettings &settings)
{
    (demo_ ? demoConfig_ : realConfig_) = settings;
    settings_->display(settings);
    speed_->setValue(settings.profile.speed);
}

void MotionPanel::refresh()
{
    const bool online = state_.online;
    const bool ready = state_.ready();
    const bool fault = state_.activity == Activity::Fault;
    const bool wheel = state_.activity == Activity::Wheel;
    const bool valid = online && state_.feedbackValid;
    const bool stopping = state_.activity == Activity::Stopping;
    if (fault || state_.emergency) status_->showState("故障锁定","#db3530");
    else if (stopping) status_->showState("停机确认中","#ef8a13");
    else if (online) status_->showState(demo_ ? "模拟已连接" : "已连接","#2bb65d");
    else status_->showState(connecting_ ? "连接中" : "未连接","#959daa");
    address_->setEnabled(!online && !connecting_ && !demo_);
    search_->setEnabled(!online && !connecting_ && !demo_);
    connection_->setText(online ? "断开" : (demo_ ? "重新连接" : "连接板卡"));
    connection_->setEnabled(!connecting_ && !stopping);
    reset_->setEnabled((fault || ready) && !state_.emergency);
    emergency_->setVisible(demo_);
    emergency_->setEnabled(online && !stopping);
    emergency_->setText(state_.emergency ? "释放急停" : "模拟急停");
    for (int i = 0; i < axisCount; ++i) {
        const auto &a = state_.axes[i];
        setText(positions_[i],valid ? QString::number(a.mm,'f',3) : "—");
        setText(speeds_[i],valid ? QString::number(a.velocity,'f',2) : "—");
        setText(limits_[i],!valid ? "—" : a.negative && a.positive ? "±" :
                 a.negative ? "−" : a.positive ? "+" : "正常");
        const bool alarm = valid && (a.negative || a.positive);
        if (alarm != limits_[i]->property("alarm").toBool()) {
            limits_[i]->setProperty("alarm",alarm);
            limits_[i]->setStyleSheet(alarm ? "color:#c02b24;font-weight:600" : "");
        }
        positions_[i]->setToolTip(valid ? QString("目标 %1 mm  ·  %2  ·  %3")
                 .arg(a.demand,0,'f',3).arg(a.idle ? "静止" : "运动中",
                    a.origin ? "原点有效" : "未到原点") : "等待有效位置");
        enabled_[i]->setChecked(valid && a.enabled);
        enabled_[i]->setEnabled(ready);
        for (int direction : {0,1}) {
            auto *key = jog_[2*i + direction];
            const bool held = jogHeld_ && key == heldButton_;
            key->setEnabled(held || (!jogHeld_ && ready && a.enabled
                                    && !(direction ? a.positive : a.negative)));
        }
    }
    const bool editable = !online || ready;
    const int current = axis_->currentIndex();
    const bool enabled = ready && current >= 0 && state_.axes[current].enabled;
    speed_->setEnabled(editable);
    distance_->setEnabled(editable && jogMode_->index() == 1);
    jogMode_->setEnabled(editable && !jogHeld_);
    axis_->setEnabled(editable);
    moveMode_->setEnabled(editable);
    destination_->setEnabled(editable);
    position_->setEnabled(enabled);
    home_->setEnabled(enabled);
    zero_->setEnabled(ready);
    editor_->setState(state_);
    settings_->locked(!editable || connecting_,online);
    setText(encoder_,valid ? QString::number(state_.encoder,'f',0) : "—");
    setText(rate_,valid ? QString::number(state_.encoderRate,'f',0) + " /s" : "—");
    setText(gear_,wheel && state_.wheelAxis >= 0 ? axisName(state_.wheelAxis)
                     + " 轴   × " + QString::number(state_.wheelGear) : "—");
    setText(ratio_,wheel ? QString::number(state_.wheelRatio,'g',6) : "—");
    wheel_->setText(wheel ? "停用手轮" : "启用手轮");
    wheel_->setEnabled(ready || wheel);
    zeroCounter_->setEnabled(ready);
    simWheel_->setVisible(demo_);
    simKeys_->setEnabled(wheel);
    constexpr int gears[]{1,10,100};
    const bool linked = wheel && state_.wheelAxis == wheelAxis_->currentIndex()
                      && state_.wheelGear == gears[wheelGear_->currentIndex()];
    for (auto *key : turn_) key->setEnabled(linked);
    invert_->setEnabled(ready);
    for (int pin = 0; pin < int(outputs_.size()); ++pin)
        outputs_[pin]->setEnabled(ready && pin < 12 && pin != 1);
}
} // namespace studio::ui
