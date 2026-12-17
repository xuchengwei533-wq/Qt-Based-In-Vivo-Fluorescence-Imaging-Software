#include "program_editor.h"
#include <QFileDialog>
#include <QSaveFile>

namespace studio::ui {

ProgramEditor::ProgramEditor()
{
    auto *layout = stack(this,0,7);
    editor_ = panel("inset");
    auto *edit = stack(editor_,10,7);
    auto *heading = line();
    heading->addWidget(label("动作参数","strong"));
    heading->addStretch();
    mode_ = new Segments({"相对","绝对"});
    mode_->setFixedWidth(136);
    mode_->setObjectName("stepMode");
    heading->addWidget(mode_);
    edit->addLayout(heading);
    auto *coordinates = line(6);
    for (int i = 0; i < axisCount; ++i) {
        auto *column = new QWidget;
        auto *items = stack(column,0,4);
        use_[i] = new QCheckBox(axisName(i) + "  (mm)");
        use_[i]->setObjectName("use" + axisName(i));
        use_[i]->setChecked(i == 0);
        amount_[i] = number(i == 0 ? 1 : 0,-maxMillimeters,maxMillimeters,3,0.1);
        amount_[i]->setObjectName("step" + axisName(i));
        amount_[i]->setAccessibleName(axisName(i) + " 轴位置或位移（毫米）");
        amount_[i]->setEnabled(i == 0);
        connect(use_[i], &QCheckBox::toggled, amount_[i], &QWidget::setEnabled);
        items->addWidget(use_[i]);
        items->addWidget(amount_[i]);
        coordinates->addWidget(column,1);
    }
    edit->addLayout(coordinates);
    auto *options = line(6);
    speed_ = number(5,0.001,100000,3,0.5);
    settle_ = integer(200,0,60000);
    capture_ = choice({"不拍照","红外","可见光","双路"});
    speed_->setObjectName("stepSpeed");
    settle_->setObjectName("settleMs");
    capture_->setObjectName("stepCapture");
    options->addWidget(field("速度 (mm/s)",speed_),11);
    options->addWidget(field("等待 (ms)",settle_),9);
    options->addWidget(field("到位拍照",capture_),11);
    edit->addLayout(options);
    auto *buttons = line();
    append_ = button("添加一步","tint",Glyph::Plus);
    append_->setObjectName("addStep");
    replace_ = button("更新选中步骤");
    replace_->setObjectName("updateStep");
    buttons->addWidget(append_,1);
    buttons->addWidget(replace_,1);
    edit->addLayout(buttons);
    layout->addWidget(editor_);

    auto *actions = line(3);
    count_ = label("动作清单","strong");
    actions->addWidget(count_);
    actions->addStretch();
    up_ = button({},"icon",Glyph::Up,"上移选中步骤");
    down_ = button({},"icon",Glyph::Down,"下移选中步骤");
    remove_ = button({},"icon",Glyph::Delete,"删除选中步骤");
    import_ = button({},"icon",Glyph::Import,"导入 JSON 动作文件");
    export_ = button({},"icon",Glyph::Save,"保存为 JSON 动作文件");
    for (auto *tool : {up_,down_,remove_,import_,export_}) actions->addWidget(tool);
    layout->addLayout(actions);

    list_ = new QListWidget;
    list_->setObjectName("steps");
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setMinimumHeight(64);
    list_->setMaximumHeight(246);
    list_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    layout->addWidget(list_,1);
    run_ = button("执行组合","primary",Glyph::Play);
    run_->setObjectName("runProgram");
    run_->setMinimumHeight(34);
    layout->addWidget(run_);
    connect(append_, &QPushButton::clicked, this, [this] { commit(false); });
    connect(replace_, &QPushButton::clicked, this, [this] { commit(true); });
    connect(up_, &QPushButton::clicked, this, [this] { shift(-1); });
    connect(down_, &QPushButton::clicked, this, [this] { shift(1); });
    connect(remove_, &QPushButton::clicked, this, [this] {
        const int index = list_->currentRow();
        if (index < 0) return;
        steps_.removeAt(index);
        refresh(qMin(index,int(steps_.size()) - 1));
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int index) {
        showStep(index);
        updateButtons();
    });
    connect(import_, &QPushButton::clicked, this, &ProgramEditor::load);
    connect(export_, &QPushButton::clicked, this, &ProgramEditor::save);
    for (int i = 0; i < axisCount; ++i) {
        connect(use_[i], &QCheckBox::toggled, this, &ProgramEditor::updateButtons);
        connect(amount_[i], &QDoubleSpinBox::valueChanged, this, &ProgramEditor::updateButtons);
    }
    connect(mode_, &Segments::changed, this, &ProgramEditor::updateButtons);
    connect(speed_, &QDoubleSpinBox::valueChanged, this, &ProgramEditor::updateButtons);
    connect(settle_, &QSpinBox::valueChanged, this, &ProgramEditor::updateButtons);
    connect(capture_, &QComboBox::currentIndexChanged, this, &ProgramEditor::updateButtons);
    connect(run_, &QPushButton::clicked, this, [this] {
        if (!steps_.isEmpty() && state_.ready()) emit runRequested(steps_);
    });
    refresh(-1);
}

Step ProgramEditor::draft() const
{
    Step step;
    for (int i = 0; i < axisCount; ++i) {
        step.selected[i] = use_[i]->isChecked();
        step.mm[i] = amount_[i]->value();
    }
    step.speed = speed_->value();
    step.settleMs = settle_->value();
    step.capture = static_cast<Capture>(capture_->currentIndex());
    step.absolute = mode_->index() == 1;
    return step;
}

void ProgramEditor::commit(bool replace)
{
    auto updated = steps_;
    int index = list_->currentRow();
    if (replace && index >= 0) updated[index] = draft();
    else {
        index = int(updated.size());
        updated.append(draft());
    }
    const auto error = validateProgram(updated);
    if (!error.isEmpty()) {
        emit message(error);
        return;
    }
    steps_ = std::move(updated);
    refresh(index);
}

void ProgramEditor::showStep(int index)
{
    if (index < 0 || index >= steps_.size()) return;
    const auto &step = steps_.at(index);
    for (int i = 0; i < axisCount; ++i) {
        use_[i]->setChecked(step.selected[i]);
        amount_[i]->setValue(step.mm[i]);
    }
    mode_->select(step.absolute ? 1 : 0);
    speed_->setValue(step.speed);
    settle_->setValue(step.settleMs);
    capture_->setCurrentIndex(static_cast<int>(step.capture));
}

void ProgramEditor::refresh(int selected)
{
    count_->setText(QString("动作清单 · %1").arg(steps_.size()));
    list_->clear();
    for (int i = 0; i < steps_.size(); ++i) {
        const auto &step = steps_.at(i);
        QString first = QString("%1    ").arg(i+1,2,10,QChar('0')) + describeStep(step);
        QString second = QString("        %1 mm/s    ·    %2 ms    ·    %3")
                         .arg(step.speed).arg(step.settleMs).arg(captureName(step.capture));
        auto *item = new QListWidgetItem(first + "\n" + second, list_);
        item->setToolTip(first + " mm\n" + second.trimmed());
    }
    list_->setCurrentRow(selected);
    updateButtons();
}

void ProgramEditor::shift(int delta)
{
    const int from = list_->currentRow();
    const int to = from + delta;
    if (from < 0 || to < 0 || to >= steps_.size()) return;
    steps_.move(from,to);
    refresh(to);
}

void ProgramEditor::setDemo(bool demo)
{
    (demo ? deviceSteps_ : demoSteps_) = steps_;
    steps_ = demo ? demoSteps_ : deviceSteps_;
    if (!demo || !steps_.isEmpty()) {
        refresh(steps_.isEmpty() ? -1 : 0);
        return;
    }
    Step first;
    first.selected = {true,true,false};
    first.mm = {2.0,1.5,0};
    first.capture = Capture::Both;
    Step second = first;
    second.mm = {-2.0,-1.5,0};
    second.capture = Capture::None;
    steps_ = {first,second};
    refresh(0);
}

void ProgramEditor::setState(const MotionState &state)
{
    const bool running = state.activity == Activity::Move || state.activity == Activity::Settle
                      || state.activity == Activity::Capture;
    if (running && state.step > 0 && state.step <= steps_.size()
        && state.total == steps_.size() && state.step != state_.step)
        list_->setCurrentRow(state.step-1);
    state_ = state;
    updateButtons();
}

void ProgramEditor::updateButtons()
{
    const bool editable = !state_.online || state_.ready() || state_.activity == Activity::Fault;
    const int index = list_->currentRow();
    editor_->setEnabled(editable);
    append_->setEnabled(steps_.size() < maxSteps);
    replace_->setEnabled(index >= 0);
    up_->setEnabled(editable && index > 0);
    down_->setEnabled(editable && index >= 0 && index+1 < steps_.size());
    remove_->setEnabled(editable && index >= 0);
    import_->setEnabled(editable);
    bool changed = false;
    if (index >= 0 && index < steps_.size()) {
        const auto &saved = steps_.at(index);
        const auto current = draft();
        changed = saved.selected != current.selected || saved.absolute != current.absolute
               || saved.speed != current.speed || saved.capture != current.capture
               || saved.settleMs != current.settleMs;
        for (int i = 0; i < axisCount; ++i)
            changed |= saved.selected[i] && saved.mm[i] != current.mm[i];
    }
    export_->setEnabled(!steps_.isEmpty() && editable && !changed);
    run_->setEnabled(state_.ready() && !steps_.isEmpty() && !changed);
    run_->setText(changed ? "请先添加或更新步骤" : steps_.isEmpty() ? "添加动作后执行"
                         : QString("执行组合  ·  %1 步").arg(steps_.size()));
}

void ProgramEditor::load()
{
    const auto path = QFileDialog::getOpenFileName(this,"导入动作清单",{},"动作清单 (*.json)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { emit message(file.errorString()); return; }
    const auto error = decodeProgram(file.read(256 * 1024 + 1), steps_);
    if (!error.isEmpty()) { emit message(error); return; }
    refresh(0);
    emit message(QString("已导入 %1 步动作，核对后可执行").arg(steps_.size()));
}

void ProgramEditor::save()
{
    QString path = QFileDialog::getSaveFileName(this,"保存动作清单","sequence.json","动作清单 (*.json)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".json",Qt::CaseInsensitive)) path += ".json";
    QSaveFile file(path);
    const auto data = encodeProgram(steps_);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        emit message("未能保存动作清单：" + file.errorString());
        return;
    }
    emit message("动作清单已保存到 " + path);
}
} // namespace studio::ui
