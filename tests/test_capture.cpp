#include "camera/studio/camera_serial.h"
#include "camera/studio/capture_service.h"
#include "camera/studio/preview_processor.h"
#include <QMediaPlayer>
#include <QTemporaryDir>
#include <QVideoSink>
#include <QtTest>

using namespace studio;

class CaptureTest final : public QObject {
    Q_OBJECT
private slots:
    void nonDestructiveFilters()
    {
        QImage gray(17,11,QImage::Format_Grayscale8);
        gray.fill(64);
        gray.scanLine(5)[8] = 255;
        const QImage original = gray.copy();
        QCOMPARE(filterInfrared(gray,Filter::Median3,1).constScanLine(5)[8],64);
        QCOMPARE(filterInfrared(gray,Filter::Median5,1).constScanLine(5)[8],64);
        QCOMPARE(filterInfrared(gray,Filter::Gamma,0.5).constScanLine(0)[0],128);
        for (auto mode : {Filter::Mean,Filter::Gaussian3,Filter::Gaussian5}) {
            auto processed = filterInfrared(gray,mode,1);
            QVERIFY(processed.constScanLine(5)[8] > 64 && processed.constScanLine(5)[8] < 255);
        }
        QCOMPARE(filterInfrared(gray,Filter::Bilateral,1).constScanLine(5)[8],255);
        const auto outline = filterInfrared(gray,Filter::Edges,1);
        const auto overlay = filterInfrared(gray,Filter::Overlay,1);
        bool found = false;
        for (int y=0; y<gray.height(); ++y) {
            for (int x=0; x<gray.width(); ++x) {
                if (!outline.constScanLine(y)[x]) continue;
                found = true;
                QCOMPARE(overlay.pixel(x,y),qRgb(255,0,0));
            }
        }
        QVERIFY(found);
        QCOMPARE(original,gray);
        const QImage single = gray.copy(0,0,1,1);
        for (int mode = 0; mode <= int(Filter::Overlay); ++mode)
            QCOMPARE(filterInfrared(single,Filter(mode),1).size(),QSize(1,1));
    }

    void discardOldProcessing()
    {
        PreviewProcessor processor;
        QSignalSpy ready(&processor,&PreviewProcessor::ready);
        QImage sample(32,32,QImage::Format_Grayscale8);
        sample.fill(80);
        processor.configure(Filter::Median5,1);
        processor.submit(sample);
        processor.configure(Filter::Gamma,1);
        for (int i=0; i<24; ++i) {
            sample.fill(i);
            processor.submit(sample);
        }
        QTRY_COMPARE(ready.count(),1);
        QCOMPARE(processor.processed().constScanLine(0)[0],23);
        processor.reset();
        QVERIFY(processor.processed().isNull());
    }

    void serialFrames()
    {
        QCOMPARE(CameraSerial::exposurePacket(0.020).toHex(), QByteArray("cc00000190bb"));
        QCOMPARE(CameraSerial::exposurePacket(300).toHex(), QByteArray("cc005b8d80bb"));
        QVERIFY(CameraSerial::exposurePacket(0.001).isEmpty());
        QCOMPARE(CameraSerial::settingsPacket(0, true, true).toHex(), QByteArray("aa1fc04ebbbb"));
        QCOMPARE(CameraSerial::settingsPacket(1, false, false).toHex(), QByteArray("aa04c04ebbbb"));
        QCOMPARE(CameraSerial::coolerPacket(true).toHex(), QByteArray("dd00000000ee"));
        QCOMPARE(CameraSerial::coolerPacket(false).toHex(), QByteArray("dd11111111ee"));
    }

    void freshPair()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        CaptureService capture;
        QSignalSpy completed(&capture, &CaptureService::captureFinished);
        capture.source(0).startSimulation();
        capture.source(1).startSimulation();
        capture.capture(22, Capture::Both, root.path());
        QCOMPARE(completed.size(), 0);
        QTRY_COMPARE(completed.size(), 1);
        const auto result = completed.takeFirst();
        QCOMPARE(result[0].toULongLong(), quint64(22));
        QCOMPARE(result[2].toString(), QString());
        const auto paths = result[1].toStringList();
        QCOMPARE(paths.size(), 2);
        QVERIFY(paths[0].endsWith("_IR.png"));
        QVERIFY(paths[1].endsWith("_VIS.png"));
        QCOMPARE(QImage(paths[0]).size(), QSize(960,720));
        QCOMPARE(QImage(paths[1]).size(), QSize(960,720));
        capture.capture(23, Capture::Both, root.path());
        capture.cancel(23);
        QVERIFY(!completed.takeFirst()[2].toString().isEmpty());
        capture.capture(24, Capture::Both, root.path());
        capture.source(1).stop();
        QVERIFY(!completed.takeFirst()[2].toString().isEmpty());
        QTest::qWait(100);
        QCOMPARE(QDir(root.filePath("Image")).entryList(QDir::Files).size(), 2);
        capture.capture(25, Capture::Infrared, paths[0]);
        QTRY_COMPARE(completed.size(), 1);
        QVERIFY(!completed.takeFirst()[2].toString().isEmpty());
    }

    void recorder_data()
    {
        QTest::addColumn<bool>("avi");
        QTest::newRow("avi") << true;
        QTest::newRow("mp4") << false;
    }

    void recorder()
    {
        QFETCH(bool, avi);
        QTemporaryDir root;
        CaptureService capture;
        QString problem;
        connect(&capture, &CaptureService::message, this, [&](QString reason) { problem = reason; });
        QSignalSpy saved(&capture, &CaptureService::videoReady);
        capture.source(0).startSimulation();
        capture.startRecording(0, root.path(), avi);
        QVERIFY2(capture.recording(), qPrintable(problem));
        QTest::qWait(1400);
        capture.stopRecording();
        QTRY_VERIFY_WITH_TIMEOUT(!capture.recording(), 5000);
        QVERIFY2(saved.size() == 1, qPrintable(problem));
        const auto path = saved.first().first().toString();
        QVERIFY(QFileInfo(path).size() > 1024);
        QVideoSink sink;
        QMediaPlayer player;
        player.setVideoSink(&sink);
        player.setSource(QUrl::fromLocalFile(path));
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().isValid(), 5000);
        QVERIFY2(player.duration() >= 950 && player.duration() < 2300, qPrintable(QString::number(player.duration())));
        player.stop();
    }
};

QTEST_MAIN(CaptureTest)
#include "test_capture.moc"
