#pragma once
#include "ABPixels.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace studio::pixelio {

// The paired viewer and contact sheet accept the same RGB64 masters.
class Reader {
public:
    explicit Reader(const std::filesystem::path &path);
    void seek(std::size_t x, std::size_t y);
    void read(ABRGB *pixels, std::size_t count);
    std::size_t width, height;
private:
    std::filesystem::path path_;
    std::ifstream in;
    std::streamoff offset_;
    bool swap_;
};

struct Sum {
    double total = 0, correction = 0;
    void add(double value) {
        const double t = total + value;
        correction += std::abs(total) >= std::abs(value) ?
            (total - t) + value : (value - t) + total;
        total = t;
    }
    double value() const { return total + correction; }
};

struct Bounds {
    std::size_t x0, y0, x1, y1; // Inclusive. Clip before computing the pixel count.
};

inline Bounds bounds(std::size_t width, std::size_t height, std::size_t size,
                     std::size_t x, std::size_t y, std::optional<std::size_t> r={}) {
    if (x >= width || y >= height) throw std::out_of_range("Patch center outside image");
    const auto radius=r.value_or(size/2);
    const auto farRadius=r.value_or((size-1)/2);
    return {x - std::min(x, radius), y - std::min(y, radius),
            x + std::min(width - x - 1, farRadius), y + std::min(height - y - 1, farRadius)};
}

template<class Sample>
ABRGB patch(const Bounds &bounds, Sample sample) {
    const auto [x0,y0,x1,y1] = bounds;
    const double count = double((x1-x0+1)*(y1-y0+1));
    Sum sums[3];
    for (auto row = y0; row <= y1; ++row) for (auto col = x0; col <= x1; ++col) {
        const auto pixel = sample(col, row);
        for (unsigned c = 0; c < 3; ++c) sums[c].add(pixel[c]);
    }
    ABRGB mean;
    for (unsigned c = 0; c < 3; ++c) {
        mean[c] = sums[c].value()/count;
        if (!std::isfinite(mean[c])) {
            // A finite mean may still overflow before division. Retry this
            // channel with normalized values in that exceptional case.
            Sum normalized;
            const auto scale = std::numeric_limits<double>::max();
            for (auto row = y0; row <= y1; ++row) for (auto col = x0; col <= x1; ++col)
                normalized.add(sample(col, row)[c]/scale);
            mean[c] = (normalized.value()/count)*scale;
        }
    }
    return mean;
}

} // namespace studio::pixelio
