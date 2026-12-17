#include "ui/studio_window.h"
#include "ui/camera_pane.h"
#include "ui/program_editor.h"
#include <QDir>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QtTest>

using namespace studio;
using namespace studio::ui;

namespace {
template<class T> T *widget(QWidget &window, const char *name)
{
    auto *item = window.findChild<T *>(name);
    if (!item) qFatal("Missing control %s",name);
    return item;
}

void click(QWidget &window, const char *name)
{
    auto *key = widget<QAbstractButton>(window,name);
    QVERIFY2(key->isVisible() && key->isEnabled(),name);
    QTest::mouseClick(key,Qt::LeftButton);
}

bool allEnabled(const MotionState &state)
{
    return state.ready() && state.axes[0].enabled && state.axes[1].enabled && state.axes[2].enabled;
}

bool finish(StudioWindow &window)
{
    window.close();
    return QTest::qWaitFor([&] { return !window.isVisible(); },5000);
}

void saveView(StudioWindow &window, const QString &name)
{
    auto directory = qEnvironmentVariable("STUDIO_SNAPSHOT_DIR");
    if (directory.isEmpty()) return;
    QVERIFY(QDir().mkpath(directory));
    QTest::qWait(130);
    QVERIFY(window.grab().save(QDir(directory).filePath(name + ".png")));
}
} // namespace

class StudioTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QApplication::setQuitOnLastWindowClosed(false);
        installTheme();
    }

    void layoutAndModeIsolation()
    {
        // This scenario never captures. Use a neutral path for the published screenshots.
        StudioWindow window({"InGaAs Studio/采集数据",false,false});
        window.resize(1440,900);
        window.show();
        QTest::qWait(100);
        QVERIFY(!window.isDemo());
        QVERIFY(!window.motionState().online);
        QVERIFY(!widget<QLabel>(window,"universityLogo")->pixmap().isNull());
        QVERIFY(!widget<QPushButton>(window,"jogXPlus")->isEnabled());
        QVERIFY(!widget<QPushButton>(window,"takePhoto")->isEnabled());
        auto *modes = widget<Segments>(window,"motionTabs");
        auto *steps = widget<QListWidget>(window,"steps");
        QCOMPARE(steps->count(),0);
        saveView(window,"offline");
        click(window,"demoToggle");
        QTRY_VERIFY_WITH_TIMEOUT(allEnabled(window.motionState()),4000);
        QVERIFY(window.acquisitionReady());
        QTest::qWait(1100);
        saveView(window,"studio");
        modes->select(1);
        QCOMPARE(steps->count(),2);
        saveView(window,"sequence");
        auto *left = widget<QFrame>(window,"motionPanel");
        const auto inside = [](QWidget *child) {
            return child->parentWidget()->rect().contains(child->geometry());
        };
        QVERIFY(inside(widget<QComboBox>(window,"colorInfrared")));
        QVERIFY(inside(widget<QComboBox>(window,"fitVisible")));
        QVERIFY(!widget<QComboBox>(window,"positionAxis")->geometry()
                 .intersects(widget<QDoubleSpinBox>(window,"destination")->geometry()));
        auto *stop = widget<QPushButton>(window,"stopAll");
        auto *cameraTabs = widget<Segments>(window,"captureTabs");
        for (auto size : {QSize(1440,900),QSize(1280,760),QSize(1060,660)}) {
            window.resize(size);
            for (int index = 0; index < 5; ++index) {
                modes->select(index);
                cameraTabs->select(index);
                QTest::qWait(45);
                QCOMPARE(window.size(),size);
                QVERIFY(stop->isVisible() && stop->isEnabled());
                QVERIFY(stop->mapTo(&window,stop->rect().bottomRight()).y() < size.height());
                QVERIFY(left->width() < size.width()*0.4);
                if (index == 0) {
                    auto *z = widget<QPushButton>(window,"jogZPlus");
                    QVERIFY(z->visibleRegion().contains(z->rect().center()));
                }
                QVERIFY(inside(widget<QComboBox>(window,"fitVisible")));
                QVERIFY(inside(widget<QComboBox>(window,"colorInfrared")));
                if (size.width() == 1060) saveView(window,QString("small%1").arg(index));
            }
        }
        click(window,"expandVisible");
        QVERIFY(!widget<QFrame>(window,"paneInfrared")->isVisible());
        QVERIFY(left->isVisible());
        click(window,"expandVisible");
        QVERIFY(widget<QFrame>(window,"paneInfrared")->isVisible());
        click(window,"demoToggle");
        QTRY_VERIFY(!window.isDemo());
        QTRY_VERIFY(!window.motionState().online);
        QVERIFY(!window.acquisitionReady());
        QCOMPARE(steps->count(),0);
        QVERIFY(finish(window));
    }

    void combinationAndPhoto()
    {
        QTemporaryDir root;
        StudioWindow window({root.path(),true,false});
        window.resize(1376,900);
        window.show();
        QTRY_VERIFY(allEnabled(window.motionState()));
        auto *modes = widget<Segments>(window,"motionTabs");
        modes->select(1);
        auto *steps = widget<QListWidget>(window,"steps");
        auto *editor = window.findChild<ProgramEditor *>();
        QVERIFY(editor);
        QSignalSpy photos(&window,&StudioWindow::filesSaved);
        QSignalSpy logs(&window,&StudioWindow::messageLogged);
        QCOMPARE(steps->count(),2);
        click(window,"runProgram");
        QTRY_VERIFY(window.motionState().activity == Activity::Move);
        QVERIFY(!widget<QPushButton>(window,"takePhoto")->isEnabled());
        QTRY_COMPARE_WITH_TIMEOUT(photos.size(),1,5000);
        const auto paths = photos.at(0).first().toStringList();
        QCOMPARE(paths.size(),2);
        for (const auto &path : paths) {
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(QFileInfo(path).fileName().startsWith("DEMO_"));
            QCOMPARE(QImage(path).size(),QSize(960,720));
        }
        QTRY_VERIFY_WITH_TIMEOUT(window.motionState().ready(),5000);
        QVERIFY(qAbs(window.motionState().axes[0].mm) <= 0.01);
        QVERIFY(qAbs(window.motionState().axes[1].mm) <= 0.01);
        steps->setCurrentRow(0);
        widget<QDoubleSpinBox>(window,"stepX")->setValue(30);
        QVERIFY(!widget<QPushButton>(window,"runProgram")->isEnabled());
        widget<QDoubleSpinBox>(window,"stepSpeed")->setValue(2);
        click(window,"updateStep");
        QCOMPARE(editor->steps().at(0).mm[0],30.0);
        click(window,"runProgram");
        QTRY_VERIFY(window.motionState().activity == Activity::Move);
        QTest::keyClick(&window,Qt::Key_Escape);
        QTRY_VERIFY(window.motionState().ready());
        QTest::qWait(250);
        QVERIFY(window.motionState().axes[0].mm < 3.0);
        QCOMPARE(photos.count(),1);
        click(window,"startVisible");
        QVERIFY(!window.acquisitionReady());
        const double before = window.motionState().axes[0].mm;
        click(window,"runProgram");
        QTest::qWait(160);
        QVERIFY(logs.last().first().toString().contains("开启组合所需"));
        QCOMPARE(window.motionState().axes[0].mm,before);
        QVERIFY(window.motionState().ready());
        QVERIFY(finish(window));
    }

    void jogFaultAndClose()
    {
        QTemporaryDir root;
        StudioWindow window({root.path(),true,false});
        window.resize(1376,900);
        window.show();
        QTRY_VERIFY(allEnabled(window.motionState()));
        auto *key = widget<QPushButton>(window,"jogXPlus");
        QTest::mouseClick(key,Qt::LeftButton);
        QTest::qWait(160);
        QTRY_VERIFY(window.motionState().ready());
        QVERIFY(window.motionState().axes[0].idle);
        QTest::mousePress(key,Qt::LeftButton);
        QTRY_VERIFY(window.motionState().activity == Activity::Jog);
        QTest::qWait(150);
        QTest::mouseRelease(key,Qt::LeftButton);
        QTRY_VERIFY(window.motionState().ready());
        const double stopped = window.motionState().axes[0].mm;
        QVERIFY(stopped > 0);
        QTest::qWait(180);
        QCOMPARE(window.motionState().axes[0].mm,stopped);
        QTest::mousePress(key,Qt::LeftButton);
        QTRY_VERIFY(window.motionState().activity == Activity::Jog);
        QEvent event(QEvent::WindowDeactivate);
        QApplication::sendEvent(&window,&event);
        QTRY_VERIFY(window.motionState().ready());
        QTest::mouseRelease(key,Qt::LeftButton);
        click(window,"simulateEmergency");
        QTRY_VERIFY(window.motionState().activity == Activity::Fault && window.motionState().emergency);
        for (const auto &axis : window.motionState().axes) QVERIFY(!axis.enabled);
        QVERIFY(!key->isEnabled());
        click(window,"simulateEmergency");
        QTRY_VERIFY(!window.motionState().emergency);
        QVERIFY(window.motionState().activity == Activity::Fault);
        click(window,"resetFault");
        QTRY_VERIFY(window.motionState().ready());
        QVERIFY(!key->isEnabled());
        click(window,"enableX");
        QTRY_VERIFY(key->isEnabled());
        widget<QDoubleSpinBox>(window,"destination")->setValue(60);
        click(window,"moveAxis");
        QTRY_VERIFY(window.motionState().activity == Activity::Move);
        QVERIFY(finish(window));
        QVERIFY(!window.motionState().online);
    }

    void wheelSwitchAndHome()
    {
        QTemporaryDir root;
        StudioWindow window({root.path(),true,false});
        window.resize(1440,900);
        window.show();
        QTRY_VERIFY(allEnabled(window.motionState()));
        auto *modes = widget<Segments>(window,"motionTabs");
        modes->select(2);
        click(window,"toggleWheel");
        QTRY_COMPARE(window.motionState().wheelAxis,0);
        QTRY_COMPARE(window.motionState().wheelGear,10);
        click(window,"demoWheelForward");
        QTRY_COMPARE(window.motionState().axes[0].mm,0.25);
        widget<QComboBox>(window,"demoWheelAxis")->setCurrentIndex(1);
        widget<QComboBox>(window,"demoWheelGear")->setCurrentIndex(2);
        QTRY_COMPARE(window.motionState().wheelAxis,1);
        QTRY_COMPARE(window.motionState().wheelGear,100);
        click(window,"demoWheelForward");
        QTRY_COMPARE(window.motionState().axes[1].mm,2.5);
        QCOMPARE(window.motionState().axes[0].mm,0.25);
        modes->select(0);
        QVERIFY(!widget<QPushButton>(window,"moveAxis")->isEnabled());
        click(window,"stopAll");
        QTRY_VERIFY(window.motionState().ready());
        click(window,"homeAxis");
        QTRY_VERIFY(window.motionState().ready() && qAbs(window.motionState().axes[0].mm) < 0.001);
        widget<Segments>(window,"jogMode")->select(1);
        click(window,"jogZMinus");
        QTRY_VERIFY(window.motionState().ready() && qAbs(window.motionState().axes[2].mm+1.0) < 0.001);
        QCOMPARE(window.motionState().axes[1].mm,2.5);
        QVERIFY(finish(window));
    }

    void measureAndRecord()
    {
        QTemporaryDir root;
        StudioWindow window({root.path(),true,false});
        window.resize(1440,900);
        window.show();
        QTRY_VERIFY(allEnabled(window.motionState()));
        auto *preview = widget<Viewfinder>(window,"previewInfrared");
        const auto center = preview->rect().center();
        QTest::mouseClick(preview,Qt::LeftButton,{},center);
        QCOMPARE(preview->selection().mode,SelectionMode::Point);
        QTest::mousePress(preview,Qt::LeftButton,{},center-QPoint(32,32));
        QTest::mouseRelease(preview,Qt::LeftButton,{},center+QPoint(32,32));
        QCOMPARE(preview->selection().mode,SelectionMode::Rect);
        widget<QComboBox>(window,"colorInfrared")->setCurrentIndex(1);
        widget<QComboBox>(window,"fitInfrared")->setCurrentIndex(1);
        widget<Segments>(window,"captureTabs")->select(2);
        widget<QComboBox>(window,"irFilter")->setCurrentIndex(int(Filter::Gamma));
        widget<QDoubleSpinBox>(window,"irGamma")->setValue(0.85);
        QTest::qWait(200);
        saveView(window,"measure");
        QSignalSpy photos(&window,&StudioWindow::filesSaved);
        click(window,"takePhoto");
        QTRY_COMPARE(photos.size(),1);
        const auto paths = photos.first().first().toStringList();
        QVERIFY(QImage(paths.at(0)).isGrayscale());
        QTest::mouseClick(preview,Qt::RightButton);
        QVERIFY(!preview->selection().active());
        click(window,"recordVideo");
        QTest::qWait(900);
        click(window,"recordVideo");
        QTRY_COMPARE_WITH_TIMEOUT(photos.size(),2,5000);
        const QString video = photos.at(1).first().toStringList().first();
        QVERIFY(video.endsWith("_IR.mp4"));
        QVERIFY(QFileInfo(video).size() > 1024);
        QCOMPARE(widget<QListWidget>(window,"recentFiles")->count(),3);
        QVERIFY(finish(window));
    }
};

QTEST_MAIN(StudioTest)
#include "test_studio.moc"
