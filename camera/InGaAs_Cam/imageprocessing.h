#ifndef IMAGEPROCESSING_H
#define IMAGEPROCESSING_H

#include <QImage>

enum class DisplayProcessingMode
{
    None,
    Grayscale,
    MeanBlur,
    EdgeDetection,
    EdgeOverlay,
    Gamma,
    Denoise
};

// “去噪点”可选的算法。现场相机与本机不同，所以做成可选项而不是写死一个。
enum class DenoiseAlgorithm
{
    Median3,      // 中值 3×3：去孤立噪点/热点，保边
    Median5,      // 中值 5×5：更强，细节更软
    Gaussian3,    // 高斯 3×3：平滑随机噪声
    Gaussian5,    // 高斯 5×5
    Bilateral,    // 双边：保边平滑，耗时高一些
    GrayMedian3,  // 先转灰度再做中值 3×3：顺带去掉彩色噪点
    GrayMedian5   // 先转灰度再做中值 5×5
};

QImage applyDisplayProcessing(const QImage &source,
                              DisplayProcessingMode mode,
                              double gammaValue = 0.7,
                              DenoiseAlgorithm denoise = DenoiseAlgorithm::Median3);

#endif // IMAGEPROCESSING_H
