#include "motion/motion_service.h"
#include "motion/simulated_driver.h"
#include <QtTest>
#include <limits>

using namespace studio;

namespace {
class Probe final : public SimulatedDriver {
public:
    int failOn = -1;
    int commands = 0;
    void move(int axis, bool absolute, float target, const MotionParams &params) override
    {
        if (failOn == axis) throw std::runtime_error("模拟指令失败");
        ++commands;
        SimulatedDriver::move(axis, absolute, target, params);
    }
};

void prepare(Probe &driver)
{
    driver.open({});
    for (int i = 0; i < axisCount; ++i) driver.servo(i, true);
}

bool proceed() { return false; }
}

class MotionTest final : public QObject {
    Q_OBJECT
private slots:
    void programFormat()
    {
        Step step;
        step.selected = {true, false, true};
        step.mm = {-1.125, 0, 3.14};
        step.absolute = true;
        step.capture = Capture::Both;
        Program restored;
        QVERIFY(decodeProgram(encodeProgram({step, step}), restored).isEmpty());
        QCOMPARE(restored.size(), 2);
        QCOMPARE(restored[1].mm[2], 3.14);
        QCOMPARE(restored[0].capture, Capture::Both);
        QVERIFY(restored[0].absolute);
        QVERIFY(!decodeProgram(R"({"version":1,"steps":[{}]})", restored).isEmpty());
        QCOMPARE(restored.size(), 2);
        step.mm[0] = std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!validateProgram({step}).isEmpty());
        MotionSettings settings;
        settings.axis[1].homePin = 8;
        QVERIFY(!validateSettings(settings).isEmpty());
    }

    void groupPreflight()
    {
        Probe driver;
        prepare(driver);
        Step step;
        step.selected = {true, true, false};
        step.mm = {2, 1, 0};
        driver.setPosition(1, 100);
        Sequence run;
        QVERIFY_EXCEPTION_THROWN(run.start({step}, {}, driver, 0, proceed), std::runtime_error);
        QCOMPARE(driver.commands, 0);
        run.cancel();
        driver.setPosition(1, 0);
        driver.servo(1, false);
        QVERIFY_EXCEPTION_THROWN(run.start({step}, {}, driver, 0, proceed), std::runtime_error);
        QCOMPARE(driver.commands, 0);
    }

    void cancellationBetweenAxes()
    {
        Probe driver;
        prepare(driver);
        Step step;
        step.selected = {true,true,true};
        step.mm = {1,1,1};
        Sequence run;
        const auto interrupted = [&driver] { return driver.commands > 0; };
        QVERIFY_EXCEPTION_THROWN(run.start({step}, {}, driver, 0, interrupted), std::runtime_error);
        QCOMPARE(driver.commands,1);
        driver.rapidStop();
        run.cancel();
        QVERIFY(driver.idle(0));
        QVERIFY(driver.idle(1));
        driver.commands = 0;
        driver.failOn = 1;
        QVERIFY_EXCEPTION_THROWN(run.start({step}, {}, driver, 10, proceed), std::runtime_error);
        QCOMPARE(driver.commands,1);
        QVERIFY(driver.idle(2));
        driver.rapidStop();
        run.cancel();
    }

    void captureBarrier()
    {
        Probe driver;
        prepare(driver);
        Step step;
        step.selected = {true, true, false};
        step.mm = {2, -1, 0};
        step.capture = Capture::Both;
        step.settleMs = 120;
        Sequence run;
        run.start({step, step}, {}, driver, 0, proceed);
        QCOMPARE(driver.commands, 2);
        run.poll(driver, 20, proceed);
        QCOMPARE(run.phase(), Activity::Move);
        driver.cancel(0);
        driver.setPosition(0, 2);
        run.poll(driver, 30, proceed);
        QCOMPARE(run.phase(), Activity::Move);
        driver.cancel(1);
        driver.setPosition(1, -1);
        run.poll(driver, 40, proceed);
        QCOMPARE(run.phase(), Activity::Settle);
        run.poll(driver, 159, proceed);
        QCOMPARE(run.phase(), Activity::Settle);
        run.poll(driver, 160, proceed);
        QCOMPARE(run.phase(), Activity::Capture);
        auto ticket = run.ticket();
        run.acknowledge(ticket + 1, {});
        run.poll(driver, 170, proceed);
        QCOMPARE(driver.commands, 2);
        run.acknowledge(ticket, {});
        run.acknowledge(ticket, "重复响应");
        run.poll(driver, 180, proceed);
        QCOMPARE(driver.commands, 4);
        QCOMPARE(run.number(), 2);
        run.cancel();
        run.acknowledge(ticket, "迟到的失败");
        run.poll(driver, 200, proceed);
        QVERIFY(!run.active());
    }

    void rejectsDriftAndTimeout()
    {
        Probe driver;
        prepare(driver);
        Step step;
        step.capture = Capture::Infrared;
        step.settleMs = 0;
        Sequence run;
        run.start({step}, {}, driver, 0, proceed);
        run.poll(driver, 20, proceed);
        QCOMPARE(run.phase(), Activity::Capture);
        QVERIFY_EXCEPTION_THROWN(run.poll(driver, 10100, proceed), std::runtime_error);
        run.cancel();
        run.start({step}, {}, driver, 0, proceed);
        run.poll(driver, 10, proceed);
        driver.setPosition(0, 0.5);
        QVERIFY_EXCEPTION_THROWN(run.poll(driver, 50, proceed), std::runtime_error);
        run.cancel();
        step.mm[0] = 10;
        run.start({step}, {}, driver, 0, proceed);
        driver.cancel(0);
        QVERIFY_EXCEPTION_THROWN(run.poll(driver, 610, proceed), std::runtime_error);
    }

    void failureAfterFirstAxisStopsTheGroup()
    {
        Probe *device = nullptr;
        MotionService service(nullptr,[&] {
            auto probe = std::make_unique<Probe>();
            device = probe.get();
            return probe;
        });
        MotionState latest;
        connect(&service, &MotionService::stateChanged, this, [&](MotionState state){ latest = state; });
        QSignalSpy captures(&service,&MotionService::captureRequested);
        // Exercise the normal hardware connection path with an injected driver.
        service.submit([](auto &s) { s.open("127.0.0.1",false,{},true); });
        QTRY_VERIFY(latest.ready());
        QVERIFY(device);
        QVERIFY(!latest.axes[0].enabled);
        for (int i = 0; i < axisCount; ++i) service.submit([i](auto &s) { s.enable(i,true); });
        QTRY_VERIFY(latest.axes[2].enabled);
        device->failOn = 1;
        Step step;
        step.selected = {true,true,true};
        step.mm = {42,43,44};
        step.capture = Capture::Both;
        service.submit([step](auto &s) { s.execute({step,step}); });
        QTRY_COMPARE(latest.activity,Activity::Fault);
        QCOMPARE(device->commands,1);
        for (int i = 0; i < axisCount; ++i) {
            QVERIFY(device->idle(i));
            QVERIFY(!device->enabled(i));
            QCOMPARE(device->output(12+i),0u);
        }
        QCOMPARE(captures.count(),0);
        service.requestStop(true);
        QTRY_VERIFY(!latest.online);
    }

    void invalidatedCommandsNeverRun()
    {
        MotionService service;
        QSignalSpy completions(&service,&MotionService::commandFinished);
        int executed = 0;
        auto first = service.submit([&](auto &){ ++executed; });
        service.requestStop();
        auto second = service.submit([&](auto &){ ++executed; });
        QTRY_COMPARE(completions.size(),2);
        QCOMPARE(completions.at(0).first().toULongLong(),first);
        QCOMPARE(completions.at(1).first().toULongLong(),second);
        QCOMPARE(executed,1);
    }

    void stopAndInterlocks()
    {
        MotionService service;
        MotionState latest;
        connect(&service, &MotionService::stateChanged, this, [&](MotionState state){ latest = state; });
        QSignalSpy captures(&service, &MotionService::captureRequested);
        service.submit([](MotionService &s){ s.open({}, true, {}); });
        QTRY_VERIFY(latest.ready());
        QVERIFY(!latest.axes[0].enabled);
        service.submit([](MotionService &s){ s.enable(0, true); });
        QTRY_VERIFY(latest.axes[0].enabled);
        Step step;
        step.mm[0] = 1;
        step.capture = Capture::Both;
        service.submit([step](MotionService &s){ s.execute({step, step}); });
        QTRY_COMPARE(latest.activity, Activity::Move);
        service.submit([](MotionService &s){ s.setWheel(true); });
        service.requestStop();
        QTRY_VERIFY(latest.ready());
        QCOMPARE(captures.size(), 0);
        service.submit([step](MotionService &s){ s.execute({step, step}); });
        QTRY_COMPARE(captures.size(), 1);
        const auto ticket = captures.first().first().toULongLong();
        service.submit([](MotionService &s){ s.simulateEmergency(true); });
        QTRY_COMPARE(latest.activity, Activity::Fault);
        QVERIFY(!latest.axes[0].enabled);
        service.submit([ticket](MotionService &s){ s.photoSaved(ticket, {}); });
        service.submit([](MotionService &s){ s.resetFault(); });
        QTest::qWait(200);
        QCOMPARE(latest.activity, Activity::Fault);
        QCOMPARE(captures.size(), 1);
        service.submit([](MotionService &s){ s.simulateEmergency(false); });
        service.submit([](MotionService &s){ s.resetFault(); });
        QTRY_VERIFY(latest.ready());
        QVERIFY(!latest.axes[0].enabled);
        service.requestStop(true);
        QTRY_VERIFY(!latest.online);
    }
};

QTEST_GUILESS_MAIN(MotionTest)
#include "test_motion.moc"
