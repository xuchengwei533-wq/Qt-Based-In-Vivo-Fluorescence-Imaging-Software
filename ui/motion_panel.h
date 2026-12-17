#pragma once

#include "controls.h"
#include "motion/motion_service.h"
#include <QStackedWidget>

namespace studio::ui {

class MotionSettingsEditor;
class ProgramEditor;

class MotionPanel final : public QFrame {
    Q_OBJECT
public:
    explicit MotionPanel(MotionService *worker);
    void setDemo(bool active);
    bool busyConnecting() const { return connecting_; }
    void present(const MotionState &state);
    void stop();
    void releaseJog();
signals:
    void message(QString text);
    void programRequested(studio::Program steps);
    void stopRequested();
    void connectionBusy(bool busy);
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    QWidget *axisMonitor();
    QWidget *manualPage();
    QWidget *wheelPage();
    QWidget *ioPage();
    void connectCard();
    void setConnecting(bool busy);
    void showIO(const DigitalIO &io);
    void runSingle(int axis, bool absolute, double mm);
    void refresh();
    void notice(const QString &text);
    void apply(const MotionSettings &settings);
    void remember(const MotionSettings &settings);
    void selectMode(int index);
    void selectSimulatedWheel();

    MotionService *worker_;
    MotionState state_;
    MotionSettings realConfig_, demoConfig_;
    bool demo_ = false;
    bool connecting_ = false;
    bool compact_ = false;
    quint64 connectingId_ = 0;
    bool jogHeld_ = false;
    QPushButton *heldButton_ = nullptr;
    Status *status_;
    QComboBox *address_;
    QPushButton *search_, *connection_, *reset_, *stop_, *emergency_;
    QLabel *notice_;
    Axes<QLabel *> positions_{}, speeds_{}, limits_{};
    Axes<Switch *> enabled_{};
    Segments *mode_;
    QStackedWidget *pages_;
    Segments *jogMode_, *moveMode_;
    QDoubleSpinBox *speed_, *distance_, *destination_;
    QComboBox *axis_;
    std::array<QPushButton *,6> jog_{};
    QPushButton *position_, *home_, *zero_;
    ProgramEditor *editor_;
    MotionSettingsEditor *settings_;
    QLabel *encoder_, *gear_, *ratio_, *rate_;
    QPushButton *wheel_, *zeroCounter_;
    QWidget *simWheel_, *simKeys_;
    std::array<QPushButton*,2> turn_{};
    QComboBox *wheelAxis_, *wheelGear_;
    std::array<QLabel*,24> inputs_{};
    std::array<Switch*,16> outputs_{};
    QComboBox *invertPin_;
    Switch *invert_;
    DigitalIO io_;
};
} // namespace studio::ui
