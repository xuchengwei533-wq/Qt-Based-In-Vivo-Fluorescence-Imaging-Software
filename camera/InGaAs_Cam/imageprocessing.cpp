#include "imageprocessing.h"

#include <QtGlobal>
#include <opencv2/imgproc.hpp>

#include <cmath>

QImage applyDisplayProcessing(const QImage &source,
                              DisplayProcessingMode mode,
                              double gammaValue,
                              DenoiseAlgorithm denoise)
{
    if (source.isNull() || mode == DisplayProcessingMode::None) {
        return source;
    }

    const QImage rgbImage = source.convertToFormat(QImage::Format_RGB888);
    cv::Mat rgb(rgbImage.height(), rgbImage.width(), CV_8UC3,
                const_cast<uchar *>(rgbImage.constBits()), rgbImage.bytesPerLine());
    cv::Mat result;

    switch (mode) {
    case DisplayProcessingMode::Grayscale: {
        cv::cvtColor(rgb, result, cv::COLOR_RGB2GRAY);
        return QImage(result.data, result.cols, result.rows,
                      static_cast<int>(result.step), QImage::Format_Grayscale8).copy();
    }
    case DisplayProcessingMode::MeanBlur:
        cv::blur(rgb, result, cv::Size(5, 5));
        break;
    case DisplayProcessingMode::EdgeDetection: {
        cv::Mat gray;
        cv::cvtColor(rgb, gray, cv::COLOR_RGB2GRAY);
        cv::Canny(gray, result, 50.0, 150.0);
        return QImage(result.data, result.cols, result.rows,
                      static_cast<int>(result.step), QImage::Format_Grayscale8).copy();
    }
    case DisplayProcessingMode::EdgeOverlay: {
        cv::Mat gray;
        cv::Mat edges;
        cv::cvtColor(rgb, gray, cv::COLOR_RGB2GRAY);
        cv::Canny(gray, edges, 50.0, 150.0);
        result = rgb.clone();
        for (int row = 0; row < edges.rows; ++row) {
            const uchar *edgeRow = edges.ptr<uchar>(row);
            cv::Vec3b *outputRow = result.ptr<cv::Vec3b>(row);
            for (int column = 0; column < edges.cols; ++column) {
                if (edgeRow[column] != 0) {
                    outputRow[column] = cv::Vec3b(255, 0, 0);
                }
            }
        }
        break;
    }
    case DisplayProcessingMode::Gamma: {
        const double safeGamma = qBound(0.1, gammaValue, 5.0);
        cv::Mat lookupTable(1, 256, CV_8U);
        for (int value = 0; value < 256; ++value) {
            lookupTable.at<uchar>(value) = cv::saturate_cast<uchar>(
                std::pow(value / 255.0, safeGamma) * 255.0);
        }
        cv::LUT(rgb, lookupTable, result);
        break;
    }
    case DisplayProcessingMode::Denoise: {
        // 可选的几种去噪算法：中值最适合探测器的孤立热点，高斯适合随机噪声，双边保边。
        switch (denoise) {
        case DenoiseAlgorithm::Median3:
            cv::medianBlur(rgb, result, 3);
            break;
        case DenoiseAlgorithm::Median5:
            cv::medianBlur(rgb, result, 5);
            break;
        case DenoiseAlgorithm::Gaussian3:
            cv::GaussianBlur(rgb, result, cv::Size(3, 3), 0);
            break;
        case DenoiseAlgorithm::Gaussian5:
            cv::GaussianBlur(rgb, result, cv::Size(5, 5), 0);
            break;
        case DenoiseAlgorithm::Bilateral:
            cv::bilateralFilter(rgb, result, 5, 25, 5);
            break;
        case DenoiseAlgorithm::GrayMedian3:
        case DenoiseAlgorithm::GrayMedian5: {
            // 先转灰度再中值：单色探测器上等价，但能顺带去掉彩色噪点/彩边。
            cv::Mat gray;
            cv::cvtColor(rgb, gray, cv::COLOR_RGB2GRAY);
            cv::medianBlur(gray, result,
                           denoise == DenoiseAlgorithm::GrayMedian3 ? 3 : 5);
            return QImage(result.data, result.cols, result.rows,
                          static_cast<int>(result.step), QImage::Format_Grayscale8).copy();
        }
        }
        break;
    }
    case DisplayProcessingMode::None:
        return source;
    }

    return QImage(result.data, result.cols, result.rows,
                  static_cast<int>(result.step), QImage::Format_RGB888).copy();
}
