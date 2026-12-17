#include "preview_processor.h"
#include <QtConcurrentRun>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace studio {
namespace {

QImage adjustGamma(const QImage &source, double gamma)
{
    std::array<uchar,256> values{};
    if (!std::isfinite(gamma)) gamma = 1;
    gamma = std::clamp(gamma,0.1,5.0);
    for (int i = 0; i < 256; ++i) values[i] = uchar(qRound(255 * std::pow(i/255.0,gamma)));
    QImage output(source.size(),QImage::Format_Grayscale8);
    for (int y = 0; y < source.height(); ++y) {
        const auto *row = source.constScanLine(y);
        auto *dst = output.scanLine(y);
        for (int x = 0; x < source.width(); ++x) dst[x] = values[row[x]];
    }
    return output;
}

template<int radius>
QImage blur(const QImage &source, const std::array<int,2*radius+1> &weights, int sum)
{
    const int width = source.width(), height = source.height();
    QImage output(source.size(),QImage::Format_Grayscale8);
    std::vector<quint16> horizontal(size_t(width)*height);
    for (int y = 0; y < height; ++y) {
        const auto *row = source.constScanLine(y);
        auto *line = horizontal.data() + y*width;
        for (int x = 0; x < width; ++x) {
            int value = 0;
            for (int i = -radius; i <= radius; ++i)
                value += weights[i+radius]*row[std::clamp(x+i,0,width-1)];
            line[x] = quint16(value);
        }
    }
    for (int y = 0; y < height; ++y) {
        auto *dst = output.scanLine(y);
        std::array<const quint16 *,2*radius+1> rows{};
        for (int i = -radius; i <= radius; ++i)
            rows[i+radius] = horizontal.data()+std::clamp(y+i,0,height-1)*width;
        for (int x = 0; x < width; ++x) {
            int value = 0;
            for (int i = 0; i < 2*radius+1; ++i) value += weights[i]*rows[i][x];
            dst[x] = uchar((value+sum*sum/2)/(sum*sum));
        }
    }
    return output;
}

template<int radius>
QImage median(const QImage &source)
{
    constexpr int window = 2*radius+1;
    constexpr int half = window*window/2;
    const int width = source.width();
    QImage output(source.size(),QImage::Format_Grayscale8);
    for (int y = 0; y < source.height(); ++y) {
        auto *dst = output.scanLine(y);
        std::array<int,256> bins{};
        std::array<int,16> groups{};
        std::array<const uchar *,window> rows{};
        for (int i = -radius; i <= radius; ++i)
            rows[i+radius] = source.constScanLine(std::clamp(y+i,0,source.height()-1));
        const auto add = [&](int col, int amount) {
            for (const auto *row : rows) {
                const int value = row[col];
                bins[value] += amount;
                groups[value>>4] += amount;
            }
        };
        for (int i = -radius; i <= radius; ++i) add(std::clamp(i,0,width-1),1);
        for (int x = 0; x < width; ++x) {
            if (x) {
                add(std::max(x-radius-1,0),-1);
                add(std::min(x+radius,width-1),1);
            }
            int group = 0, count = 0;
            while (count+groups[group] <= half) count += groups[group++];
            int value = group*16;
            while (count+bins[value] <= half) count += bins[value++];
            dst[x] = uchar(value);
        }
    }
    return output;
}

QImage bilateral(const QImage &source)
{
    std::array<double,256> intensity{};
    for (int i = 0; i < 256; ++i) intensity[i] = std::exp(-i*i/(2.0*25*25));
    std::array<double,5> spatial{};
    for (int i = 0; i <= 4; ++i) spatial[i] = std::exp(-i/(2.0*5*5));
    QImage output(source.size(),QImage::Format_Grayscale8);
    for (int y = 0; y < source.height(); ++y) {
        auto *dst = output.scanLine(y);
        std::array<const uchar*,5> rows{};
        for (int i = -2; i <= 2; ++i)
            rows[i+2] = source.constScanLine(std::clamp(y+i,0,source.height()-1));
        for (int x = 0; x < source.width(); ++x) {
            double sum = 0, total = 0;
            const int center = rows[2][x];
            for (int i = -2; i <= 2; ++i) {
                for (int j = -2; j <= 2; ++j) {
                    const int distance = i*i+j*j;
                    if (distance > 4) continue;
                    const int sample = rows[i+2][std::clamp(x+j,0,source.width()-1)];
                    const double weight = spatial[distance]*intensity[std::abs(sample-center)];
                    sum += sample*weight;
                    total += weight;
                }
            }
            dst[x] = uchar(qRound(sum/total));
        }
    }
    return output;
}

// Sobel gradients, non-maximum suppression and connected weak edges (50 / 150).
QImage edges(const QImage &gray, bool overlay)
{
    const int width = gray.width(), height = gray.height();
    const size_t area = size_t(width)*height;
    std::vector<quint16> magnitude(area);
    std::vector<uchar> directions(area), mask(area);
    std::vector<int> frontier;
    for (int y = 1; y < height-1; ++y) {
        const auto *a = gray.constScanLine(y-1);
        const auto *b = gray.constScanLine(y);
        const auto *c = gray.constScanLine(y+1);
        for (int x = 1; x < width-1; ++x) {
            const int gx = a[x+1]-a[x-1] + 2*(b[x+1]-b[x-1]) + c[x+1]-c[x-1];
            const int gy = c[x-1]-a[x-1] + 2*(c[x]-a[x]) + c[x+1]-a[x+1];
            const int i = y*width+x;
            const int dx = std::abs(gx), dy = std::abs(gy);
            magnitude[i] = quint16(dx+dy);
            directions[i] = dy*1000 < dx*414 ? 0 : dx*1000 < dy*414 ? 1 : gx*gy < 0 ? 2 : 3;
        }
    }
    const int offsets[] = {1,width,width-1,width+1};
    for (int y = 1; y < height-1; ++y) {
        for (int x = 1; x < width-1; ++x) {
            const int i = y*width+x;
            const int offset = offsets[directions[i]];
            const int value = magnitude[i];
            if (value <= 50 || value <= magnitude[i-offset] || value < magnitude[i+offset]) continue;
            mask[i] = value > 150 ? 255 : 1;
            if (mask[i] == 255) frontier.push_back(i);
        }
    }
    while (!frontier.empty()) {
        const int i = frontier.back();
        frontier.pop_back();
        for (const int offset : offsets) {
            for (const int index : {i-offset,i+offset}) {
                if (mask[index] != 1) continue;
                mask[index] = 255;
                frontier.push_back(index);
            }
        }
    }
    QImage output(gray.size(),overlay ? QImage::Format_RGB32 : QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        const auto *row = gray.constScanLine(y);
        auto *dst = output.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const bool edge = mask[y*width+x] == 255;
            if (overlay) reinterpret_cast<QRgb *>(dst)[x] =
                edge ? qRgb(255,0,0) : qRgb(row[x],row[x],row[x]);
            else dst[x] = edge ? 255 : 0;
        }
    }
    return output;
}

} // namespace

QImage filterInfrared(const QImage &source, Filter mode, double gamma)
{
    if (mode == Filter::Original || source.isNull()) return source;
    const auto gray = source.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull()) return {};
    switch (mode) {
    case Filter::Gamma: return adjustGamma(gray,gamma);
    case Filter::Mean: return blur<2>(gray,{1,1,1,1,1},5);
    case Filter::Median3: return median<1>(gray);
    case Filter::Median5: return median<2>(gray);
    case Filter::Gaussian3: return blur<1>(gray,{1,2,1},4);
    case Filter::Gaussian5: return blur<2>(gray,{1,4,6,4,1},16);
    case Filter::Bilateral: return bilateral(gray);
    case Filter::Edges: return edges(gray,false);
    case Filter::Overlay: return edges(gray,true);
    default: return gray;
    }
}

PreviewProcessor::PreviewProcessor(QObject *parent) : QObject(parent)
{
    connect(&job_,&QFutureWatcher<QImage>::finished,this,[this] {
        busy_ = false;
        if (running_ == generation_) {
            result_ = job_.result();
            emit ready();
        }
        if (!pending_.isNull()) start();
    });
}

void PreviewProcessor::configure(Filter mode, double gamma)
{
    reset();
    mode_ = mode;
    gamma_ = gamma;
}

void PreviewProcessor::reset()
{
    ++generation_;
    pending_ = {};
    result_ = {};
}

void PreviewProcessor::submit(const QImage &frame)
{
    if (mode_ == Filter::Original || frame.isNull()) return;
    pending_ = frame;
    if (!busy_) start();
}

void PreviewProcessor::start()
{
    running_ = generation_;
    busy_ = true;
    job_.setFuture(QtConcurrent::run(filterInfrared,pending_,mode_,gamma_));
    pending_ = {};
}

} // namespace studio
