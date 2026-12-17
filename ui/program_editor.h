#pragma once

#include "controls.h"
#include "workflow/program.h"
#include <QCheckBox>
#include <QListWidget>

namespace studio::ui {

class ProgramEditor final : public QWidget {
    Q_OBJECT
public:
    ProgramEditor();
    void setState(const MotionState &state);
    void setDemo(bool demo);
    const Program &steps() const { return steps_; }
signals:
    void runRequested(studio::Program program);
    void message(QString text);
private:
    Step draft() const;
    void commit(bool replace);
    void showStep(int index);
    void shift(int delta);
    void refresh(int selected);
    void updateButtons();
    void load();
    void save();
    Program steps_, deviceSteps_, demoSteps_;
    MotionState state_;
    QFrame *editor_;
    Segments *mode_;
    Axes<QCheckBox *> use_{};
    Axes<QDoubleSpinBox *> amount_{};
    QDoubleSpinBox *speed_;
    QSpinBox *settle_;
    QComboBox *capture_;
    QPushButton *append_, *replace_, *up_, *down_, *remove_, *import_, *export_, *run_;
    QListWidget *list_;
    QLabel *count_;
};

} // namespace studio::ui
