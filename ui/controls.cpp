#include "controls.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QStyleHints>
#include <QWheelEvent>
#include <cmath>

namespace studio::ui {
namespace {

void drawMark(QPainter &p, Glyph glyph, const QColor &color)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    auto edge = [&](int x1, int y1, int x2, int y2) { p.drawLine(x1, y1, x2, y2); };
    auto box = [&](int x, int y, int w, int h, int r) { p.drawRoundedRect(QRectF(x,y,w,h),r,r); };
    auto circle = [&](int x, int y, int r) { p.drawEllipse(QPoint(x,y),r,r); };
    auto path = [&](QPolygonF points) { p.drawPolyline(points); };
    switch (glyph) {
    case Glyph::Search: circle(10,10,7); edge(15,15,21,21); break;
    case Glyph::Refresh:
        p.drawArc(QRect(4,4,16,16), 80*16, 265*16);
        path({{13,2},{17,5},{13,8}}); break;
    case Glyph::Camera:
        path({{4,6},{7,6},{9,3},{15,3},{17,6},{20,6}});
        p.drawArc(QRect(18,6,4,4),0,90*16); edge(22,8,22,18);
        p.drawArc(QRect(18,16,4,4),-90*16,90*16); edge(20,20,4,20);
        p.drawArc(QRect(2,16,4,4),180*16,90*16); edge(2,18,2,8);
        p.drawArc(QRect(2,6,4,4),90*16,90*16); circle(12,13,4); break;
    case Glyph::Record:
        circle(12,12,9); p.setBrush(color); circle(12,12,5); break;
    case Glyph::Folder:
        path({{2,19},{2,5},{9,5},{11,8},{22,8},{22,19},{2,19}}); edge(2,11,22,11); break;
    case Glyph::Expand:
        path({{4,10},{4,4},{10,4}}); path({{14,4},{20,4},{20,10}});
        path({{20,14},{20,20},{14,20}}); path({{10,20},{4,20},{4,14}}); break;
    case Glyph::Collapse:
        path({{3,9},{9,9},{9,3}}); path({{15,3},{15,9},{21,9}});
        path({{15,21},{15,15},{21,15}}); path({{3,15},{9,15},{9,21}}); break;
    case Glyph::Stop: p.setBrush(color); box(5,5,14,14,3); break;
    case Glyph::Plus: edge(12,5,12,19); edge(5,12,19,12); break;
    case Glyph::Minus: edge(5,12,19,12); break;
    case Glyph::Up: path({{5,15},{12,8},{19,15}}); break;
    case Glyph::Down: path({{5,9},{12,16},{19,9}}); break;
    case Glyph::Delete:
        edge(4,6,20,6); edge(9,3,15,3); path({{6,6},{7,21},{17,21},{18,6}});
        edge(10,10,10,17); edge(14,10,14,17); break;
    case Glyph::Play: p.setBrush(color); p.drawPolygon(QPolygonF{{6,4},{20,12},{6,20}}); break;
    case Glyph::Save: case Glyph::Import:
        if (glyph == Glyph::Save) path({{7,8},{12,3},{17,8}});
        else path({{7,10},{12,15},{17,10}});
        edge(12,3,12,15); path({{4,14},{4,21},{20,21},{20,14}}); break;
    case Glyph::Link:
        edge(6,3,6,8); edge(14,3,14,8); path({{3,8},{17,8},{17,12},{13,16},{7,16},{3,12},{3,8}});
        path({{10,16},{10,21},{20,21}}); break;
    case Glyph::Sliders:
        for (int i = 0; i < 3; ++i) {
            const int x = 5 + i * 7, y = i == 1 ? 15 : 9;
            circle(x,y,2); edge(x,3,x,y-2); edge(x,y+2,x,21);
        } break;
    case Glyph::Monitor: box(2,4,20,13,3); edge(12,17,12,21); edge(8,21,16,21); break;
    case Glyph::Aperture:
        circle(12,12,10); p.translate(12,12);
        for (int i = 0; i < 6; ++i) { edge(-2,-4,9,-4); p.rotate(60); }
        break;
    case Glyph::Crosshair:
        circle(12,12,7); edge(2,12,7,12); edge(17,12,22,12); edge(12,2,12,7); edge(12,17,12,22); break;
    case Glyph::Home:
        path({{2,11},{12,3},{22,11}}); path({{5,9},{5,21},{10,21},{10,15},{14,15},{14,21},{19,21},{19,9}}); break;
    case Glyph::Check: path({{4,12},{10,18},{20,6}}); break;
    case Glyph::Pause: edge(8,4,8,20); edge(16,4,16,20); break;
    case Glyph::Demo: box(2,4,20,16,4); p.setBrush(color); p.drawPolygon(QPolygonF{{10,9},{15,12},{10,15}}); break;
    case Glyph::None: break;
    }
}

// A wheel gesture over a sidebar field must scroll the page without changing a setpoint.
template<typename Input> class ScrollSafe : public Input {
protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

void tuneSpin(QAbstractSpinBox *box, const QString &suffix)
{
    box->setKeyboardTracking(false);
    box->setAccelerated(true);
    box->setAlignment(Qt::AlignCenter);
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    box->setMinimumWidth(42);
    box->setToolTip(suffix.isEmpty() ? "输入数值，或使用上下方向键微调"
                                   : "单位 " + suffix.trimmed() + " · 方向键微调");
}
} // namespace

QIcon symbol(Glyph glyph, const QColor &color)
{
    if (glyph == Glyph::None) return {};
    QPixmap image(72,72);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.scale(3,3);
    drawMark(p,glyph,color);
    p.end();
    return QIcon(image);
}

QIcon applicationIcon()
{
    QPixmap image(256,256);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient blue(0,0,120,240);
    blue.setColorAt(0, QColor("#45c4fc"));
    blue.setColorAt(1, QColor("#1359cf"));
    p.setPen(Qt::NoPen);
    p.setBrush(blue);
    p.drawRoundedRect(QRectF(4,4,248,248),58,58);
    p.translate(32,32);
    p.scale(8,8);
    drawMark(p,Glyph::Aperture,Qt::white);
    p.end();
    return QIcon(image);
}

void installTheme()
{
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
    QApplication::setStyle("Fusion");
    if (QGuiApplication::platformName() == "offscreen") {
        const QDir fonts(qEnvironmentVariable("WINDIR") + "/Fonts");
        for (auto file : {"msyh.ttc","msyhbd.ttc","segoeui.ttf","seguisb.ttf","consola.ttf"})
            QFontDatabase::addApplicationFont(fonts.filePath(file));
    }
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(13);
    font.setHintingPreference(QFont::PreferVerticalHinting);
    QApplication::setFont(font);
    QApplication::setWindowIcon(applicationIcon());
    QFile sheet(":/studio/style.qss");
    if (sheet.open(QIODevice::ReadOnly)) qApp->setStyleSheet(QString::fromUtf8(sheet.readAll()));
}

QLabel *label(const QString &text, const char *role)
{
    auto *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    result->setProperty("role", role);
    return result;
}

QPushButton *button(const QString &text, const char *role, Glyph icon, const QString &tooltip)
{
    auto *result = new QPushButton(text);
    result->setProperty("role", role);
    result->setCursor(Qt::PointingHandCursor);
    result->setAutoDefault(false);
    if (icon != Glyph::None) {
        const QByteArray kind(role);
        const auto color = kind == "primary" || kind == "stop" ? "#ffffff"
                         : kind == "red" || icon == Glyph::Record ? "#e33d3b"
                         : kind == "tint" || kind == "link" ? "#006bdf" : "#43556c";
        result->setIcon(symbol(icon, QColor(color)));
        result->setIconSize(QSize(17,17));
    }
    if (!tooltip.isEmpty()) {
        result->setToolTip(tooltip);
        result->setAccessibleName(tooltip);
    }
    return result;
}

QComboBox *choice(const QStringList &options, int current)
{
    auto *box = new ScrollSafe<QComboBox>;
    box->addItems(options);
    box->setCurrentIndex(current);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(3);
    box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    box->setMinimumWidth(50);
    return box;
}

QDoubleSpinBox *number(double value, double low, double high, int precision,
                       double step, const QString &suffix)
{
    auto *box = new ScrollSafe<QDoubleSpinBox>;
    tuneSpin(box,suffix);
    box->setDecimals(precision);
    box->setRange(low,high);
    box->setSingleStep(step);
    box->setValue(value);
    box->setSuffix(suffix);
    return box;
}

QSpinBox *integer(int value, int low, int high, const QString &suffix)
{
    auto *box = new ScrollSafe<QSpinBox>;
    tuneSpin(box,suffix);
    box->setRange(low,high);
    box->setValue(value);
    box->setSuffix(suffix);
    return box;
}

QFrame *panel(const char *role)
{
    auto *result = new QFrame;
    result->setProperty("role", role);
    return result;
}

QFrame *divider(Qt::Orientation orientation)
{
    auto *result = panel("divider");
    if (orientation == Qt::Horizontal) result->setFixedHeight(1);
    else result->setFixedWidth(1);
    return result;
}

QVBoxLayout *stack(QWidget *owner, int margin, int spacing)
{
    auto *result = new QVBoxLayout(owner);
    result->setContentsMargins(margin,margin,margin,margin);
    result->setSpacing(spacing);
    return result;
}

QHBoxLayout *line(int spacing)
{
    auto *result = new QHBoxLayout;
    result->setSpacing(spacing);
    result->setContentsMargins(0,0,0,0);
    return result;
}

QWidget *field(const QString &name, QWidget *input)
{
    auto *result = new QWidget;
    auto *layout = stack(result,0,5);
    auto *caption = label(name,"muted");
    caption->setBuddy(input);
    input->setAccessibleName(name);
    layout->addWidget(caption);
    layout->addWidget(input);
    return result;
}

void setText(QLabel *target, const QString &text)
{
    if (target->text() != text) target->setText(text);
}

Segments::Segments(const QStringList &items, int current)
{
    setProperty("role","segments");
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(3,3,3,3);
    layout->setSpacing(1);
    for (int i = 0; i < items.size(); ++i) {
        auto *item = button(items[i],"segment");
        item->setCheckable(true);
        item->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        buttons_.addButton(item,i);
        layout->addWidget(item,1);
    }
    select(current);
    connect(&buttons_, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        if (on) emit changed(id);
    });
}

void Segments::select(int index)
{
    if (auto *item = buttons_.button(index)) item->setChecked(true);
}

Switch::Switch(const QString &description)
{
    setCheckable(true);
    setAccessibleName(description);
    setToolTip(description);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
}

void Switch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(hasFocus() ? QPen(QColor("#007aff"),1.0) : QPen(Qt::NoPen));
    p.setBrush(isChecked() ? QColor("#2cbe62") : QColor("#c3c9d3"));
    if (!isEnabled()) p.setOpacity(isChecked() ? 0.8 : 0.55);
    p.drawRoundedRect(QRectF(1,1,34,20),10,10);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0,0,0,24));
    p.drawEllipse(QPointF(isChecked() ? 25 : 11,11.8),8.9,8.9);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(isChecked() ? 25 : 11,11),8.5,8.5);
}

Status::Status(const QString &text) : color_("#989fab"), text_(label(text,"muted"))
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(14,0,0,0);
    layout->addWidget(text_);
    setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
}

void Status::showState(const QString &text, const QColor &color)
{
    setText(text_,text);
    if (color_ != color) {
        color_ = color;
        update();
    }
}

void Status::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color_);
    p.drawEllipse(QPointF(5,height() / 2.0),4,4);
}
} // namespace studio::ui
