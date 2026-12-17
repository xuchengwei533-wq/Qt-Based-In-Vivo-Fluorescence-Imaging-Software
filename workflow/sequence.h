#pragma once

#include "program.h"
#include <functional>

namespace studio {

// Runs on the motion thread. The sequence holds an immutable copy of the user's steps.
class Sequence {
public:
    void start(Program steps, const MotionSettings &settings, MotionDriver &driver,
               qint64 now, const std::function<bool()> &cancelled);
    void poll(MotionDriver &driver, qint64 now, const std::function<bool()> &cancelled);
    void acknowledge(quint64 ticket, const QString &error);
    void cancel();
    bool active() const { return !steps_.isEmpty(); }
    Activity phase() const { return phase_; }
    int number() const { return current_ + 1; }
    int size() const { return int(steps_.size()); }
    quint64 ticket() const { return ticket_; }
    Capture requestedChannels() const { return steps_.at(current_).capture; }

private:
    void dispatch(MotionDriver &driver, qint64 now, const std::function<bool()> &cancelled);
    bool arrived(MotionDriver &driver, qint64 now);

    Program steps_;
    MotionSettings settings_;
    Axes<double> targets_{};
    Axes<int> directions_{};
    Axes<bool> seenMoving_{};
    Activity phase_ = Activity::Ready;
    int current_ = -1;
    quint64 ticket_ = 0;
    qint64 phaseStart_ = 0;
    qint64 deadline_ = 0;
    bool saved_ = false;
};
} // namespace studio
