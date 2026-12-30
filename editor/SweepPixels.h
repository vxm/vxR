#pragma once
#include "ABPixels.h"
#include <memory>

namespace studio {

// Bounded RGB64 access for a sheet of completed masters. Construction scans
// the file for invalid values, so open it off the UI thread. Copies share
// the same open file. A failed read or out-of-bounds coordinate throws.
class SweepPixels {
public:
    explicit SweepPixels(const std::filesystem::path &npy);
    std::size_t width() const;
    std::size_t height() const;
    std::size_t patchSize() const;
    ABRGB pixel(std::size_t x, std::size_t y) const;
    ABRGB mean(std::size_t x, std::size_t y) const;

private:
    struct Source;
    std::shared_ptr<Source> source_;
};

} // namespace studio
