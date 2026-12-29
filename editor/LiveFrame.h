#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace studio {

// The statistics describe completed full-resolution pixels in linear light.
// Only the top-down thumbnail is display encoded. Alpha zero means unknown.
struct LiveFrame {
    std::uint32_t width=0, height=0, previewWidth=0, previewHeight=0;
    std::uint64_t completedPixels=0;
    double meanY=0, peakY=0;
    std::vector<std::uint8_t> rgba;

    static std::optional<LiveFrame> load(const std::filesystem::path &path,
                                         std::uint32_t expectedWidth, std::uint32_t expectedHeight);
};

} // namespace studio
