#include "SweepPixels.h"
#include "PixelIO.h"
#include <mutex>

namespace studio {

struct SweepPixels::Source {
    pixelio::Reader reader;
    std::mutex mutex;

    explicit Source(const std::filesystem::path &path) : reader(path) {
        // Validate even the last channel without keeping ~190 MiB per UHD
        // image resident. Later probes read just the requested row spans.
        std::array<ABRGB,4096> block;
        for (auto left=reader.width*reader.height; left;) {
            auto n=std::min(left,block.size());
            reader.read(block.data(),n);
            left-=n;
        }
    }
};

SweepPixels::SweepPixels(const std::filesystem::path &path) : source_(std::make_shared<Source>(path)) {}
std::size_t SweepPixels::width() const { return source_->reader.width; }
std::size_t SweepPixels::height() const { return source_->reader.height; }
std::size_t SweepPixels::patchSize() const { return width()==3840 && height()==2160 ? 54 : 9; }

ABRGB SweepPixels::pixel(std::size_t x, std::size_t y) const {
    const std::lock_guard lock(source_->mutex);
    auto &reader=source_->reader;
    reader.seek(x,y);
    ABRGB rgb;
    reader.read(&rgb,1);
    return rgb;
}

ABRGB SweepPixels::mean(std::size_t x, std::size_t y) const {
    const auto area=pixelio::bounds(width(),height(),patchSize(),x,y);
    const std::lock_guard lock(source_->mutex);
    auto &reader=source_->reader;
    std::vector<ABRGB> row(area.x1-area.x0+1);
    auto cached=height();
    return pixelio::patch(area,[&](auto i, auto j) {
        if (cached!=j) {
            reader.seek(area.x0,j);
            reader.read(row.data(),row.size());
            cached=j;
        }
        return row[i-area.x0];
    });
}

} // namespace studio
