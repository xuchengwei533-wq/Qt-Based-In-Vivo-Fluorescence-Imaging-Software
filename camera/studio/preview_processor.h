#pragma once

#include <QFutureWatcher>
#include <QImage>

namespace studio {

enum class Filter { Original, Gamma, Mean, Median3, Median5, Gaussian3, Gaussian5,
                    Bilateral, Edges, Overlay };

QImage filterInfrared(const QImage &source, Filter mode, double gamma);

// At most one in-flight computation and one replaceable pending frame.
// Frames from an old camera or processing mode expire on reset().
class PreviewProcessor final : public QObject {
    Q_OBJECT
public:
    explicit PreviewProcessor(QObject *parent = nullptr);
    void configure(Filter mode, double gamma);
    void reset();
    void submit(const QImage &frame);
    const QImage &processed() const { return result_; }
signals:
    void ready();
private:
    void start();
    QFutureWatcher<QImage> job_;
    QImage pending_, result_;
    Filter mode_ = Filter::Original;
    double gamma_ = 1;
    bool busy_ = false;
    quint64 generation_ = 0, running_ = 0;
};
} // namespace studio
