#include "ui/studio_window.h"
#include "ui/capture_panel.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QMediaFormat>
#include <QSettings>

int main(int argc, char **argv)
{
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("Snowlab-425");
    QCoreApplication::setApplicationName("InGaAs Studio");
    QCoreApplication::setApplicationVersion(STUDIO_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("上海理工大学 · InGaAs 双通道成像与三轴运动控制");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"demo","以模拟控制卡与双路测试图启动"});
    parser.addOption({"smoke-test","离线自检后退出，供部署验证使用"});
    parser.process(app);
    studio::ui::installTheme();
    const bool smoke = parser.isSet("smoke-test");
    studio::ui::LaunchOptions options;
    options.demo = smoke || parser.isSet("demo");
    options.discover = !smoke;
    QSettings config;
    options.storage = config.value("capture/folder").toString();
    studio::ui::StudioWindow window(options);
    QObject::connect(window.findChild<studio::ui::CapturePanel *>(),&studio::ui::CapturePanel::folderChanged,
                     &window,[&config](const QString &path) { config.setValue("capture/folder",path); });
    window.show();
    bool healthy = !smoke;
    if (smoke) {
        QTimer::singleShot(1200,&window,[&] {
            QMediaFormat format(QMediaFormat::MPEG4);
            format.setVideoCodec(QMediaFormat::VideoCodec::MPEG4);
            healthy = window.motionState().ready() && window.motionState().simulated
                   && window.acquisitionReady() && format.isSupported(QMediaFormat::Encode)
                   && !QPixmap(":/studio/usst.png").isNull();
            window.close();
        });
        QTimer::singleShot(12000,&app,[&] { app.exit(3); });
    }
    const int result = app.exec();
    return healthy ? result : 2;
}
