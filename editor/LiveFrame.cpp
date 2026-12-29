#include "LiveFrame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace studio {

std::optional<LiveFrame> LiveFrame::load(const std::filesystem::path &path,
                                         std::uint32_t expectedWidth, std::uint32_t expectedHeight) {
    if (!expectedWidth || !expectedHeight) return std::nullopt;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path,ec)) return std::nullopt;
    std::ifstream in(path,std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    const auto length=in.tellg();
    in.seekg(0);

    // Same-host interchange only. Verify the layout before reading any data.
    struct Header {
        char magic[8];
        std::uint32_t width, height, previewWidth, previewHeight;
        std::uint64_t completed;
        double meanY, peakY, reserved[2];
    } h;
    static_assert(sizeof(Header)==64 && sizeof(double)==8 && std::numeric_limits<double>::is_iec559);
    if (!in.read(reinterpret_cast<char *>(&h),sizeof h) || std::memcmp(h.magic,"VXRLIVE1",8) ||
        h.width!=expectedWidth || h.height!=expectedHeight ||
        h.completed>std::uint64_t(h.width)*h.height ||
        !std::isfinite(h.meanY) || !std::isfinite(h.peakY) || h.reserved[0]!=0 || h.reserved[1]!=0)
        return std::nullopt;

    // Compute the expected box size from the requested image. Never allocate
    // based on unchecked sidecar dimensions or file length.
    auto ceilDiv=[](std::uint32_t n,std::uint32_t d) { return 1+(n-1)/d; };
    const auto box=std::max(ceilDiv(h.width,960),ceilDiv(h.height,540));
    if (h.previewWidth!=ceilDiv(h.width,box) || h.previewHeight!=ceilDiv(h.height,box))
        return std::nullopt;
    const auto bytes=4*h.previewWidth*h.previewHeight;
    if (length!=std::streamoff(sizeof h+bytes)) return std::nullopt;
    LiveFrame frame{h.width,h.height,h.previewWidth,h.previewHeight,h.completed,h.meanY,h.peakY,{}};
    frame.rgba.resize(bytes);
    if (!in.read(reinterpret_cast<char *>(frame.rgba.data()),bytes)) return std::nullopt;

    // Each visible box contains at least one completed source pixel.
    std::uint64_t filled=0, capacity=0;
    auto p=frame.rgba.data();
    for (std::uint32_t y=0; y<h.previewHeight; ++y) {
        const auto rows=std::min(box,h.height-y*box);
        for (std::uint32_t x=0; x<h.previewWidth; ++x,p+=4) {
            if (p[3]==255) {
                ++filled;
                capacity+=std::uint64_t(rows)*std::min(box,h.width-x*box);
            } else if (p[0] || p[1] || p[2] || p[3]) return std::nullopt;
        }
    }
    if (filled>h.completed || capacity<h.completed) return std::nullopt;
    return frame;
}

} // namespace studio
