#pragma once

#include <QAbstractButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace studio::ui {

enum class Glyph { None, Search, Refresh, Camera, Record, Folder, Expand, Collapse,
                   Stop, Plus, Minus, Up, Down, Delete, Play, Save, Import,
                   Link, Sliders, Monitor, Aperture, Home, Crosshair, Check, Pause, Demo };
QIcon symbol(Glyph glyph, const QColor &color = QColor("#37648b"));
QIcon applicationIcon();
void installTheme();

QLabel *label(const QString &text, const char *role = "body");
QPushButton *button(const QString &text, const char *role = "plain",
                    Glyph icon = Glyph::None, const QString &tooltip = {});
QComboBox *choice(const QStringList &options, int current = 0);
QDoubleSpinBox *number(double value, double low, double high, int precision,
                       double step = 1, const QString &suffix = {});
QSpinBox *integer(int value, int low, int high, const QString &suffix = {});
QFrame *panel(const char *role = "card");
QFrame *divider(Qt::Orientation orientation = Qt::Horizontal);
QVBoxLayout *stack(QWidget *owner, int margin = 0, int spacing = 8);
QHBoxLayout *line(int spacing = 8);
QWidget *field(const QString &name, QWidget *input);
void setText(QLabel *target, const QString &text);

class Segments final : public QFrame {
    Q_OBJECT
public:
    explicit Segments(const QStringList &items, int current = 0);
    int index() const { return buttons_.checkedId(); }
    QAbstractButton *at(int index) const { return buttons_.button(index); }
    void select(int index);
signals:
    void changed(int index);
private:
    QButtonGroup buttons_;
};

class Switch final : public QAbstractButton {
    Q_OBJECT
public:
    explicit Switch(const QString &description);
    QSize sizeHint() const override { return QSize(36, 22); }
protected:
    void paintEvent(QPaintEvent *) override;
};

class Status final : public QWidget {
public:
    explicit Status(const QString &text);
    void showState(const QString &text, const QColor &color);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QColor color_;
    QLabel *text_;
};

} // namespace studio::ui
