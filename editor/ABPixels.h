#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <vector>
#include <optional>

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

    // Preserve the angular extent of a 9x9 preview patch at 4K. Explicit
    // radii keep symmetric pixel neighborhoods for callers needing them.
    std::size_t patchSize() const { return width==3840 && height==2160 ? 54 : 9; }
    ABRGB meanA(std::size_t x, std::size_t y, std::optional<std::size_t> radius = {}) const;
    ABRGB meanB(std::size_t x, std::size_t y, std::optional<std::size_t> radius = {}) const;
    ABRGB meanDelta(std::size_t x, std::size_t y, std::optional<std::size_t> radius = {}) const;

private:
    std::vector<ABRGB> left_, right_;
    std::size_t index(std::size_t x, std::size_t y) const;
};

} // namespace studio
