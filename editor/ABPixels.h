#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <vector>

namespace studio {

using ABRGB = std::array<double, 3>;
inline double luminance(const ABRGB &c) { return .2126*c[0]+.7152*c[1]+.0722*c[2]; }

// Scene-linear RGB64 from vxR's NPY masters, in top-to-bottom row order.
struct ABPixels {
    std::size_t width = 0, height = 0;
    double rmse = 0, maxAbs = 0;
    bool identical = false, blackA = false, blackB = false;

    static ABPixels load(const std::filesystem::path &aNPY, const std::filesystem::path &bNPY);
    ABRGB a(std::size_t x, std::size_t y) const;
    ABRGB b(std::size_t x, std::size_t y) const;
    ABRGB delta(std::size_t x, std::size_t y) const; // B minus A

    // Square patches include the center pixel and clip at image edges.
    ABRGB meanA(std::size_t x, std::size_t y, std::size_t radius = 4) const;
    ABRGB meanB(std::size_t x, std::size_t y, std::size_t radius = 4) const;
    ABRGB meanDelta(std::size_t x, std::size_t y, std::size_t radius = 4) const;

private:
    std::vector<ABRGB> left_, right_;
    std::size_t index(std::size_t x, std::size_t y) const;
};

} // namespace studio
