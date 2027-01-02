#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace studio {

// Keep the on-disk order from vxCore::pathNames and RenderProcess::writeLightPaths.
inline constexpr std::array<const char *,8> renderLayerNames{
    "diffuse","specular","transmission","engraving","subsurface","emission","volume","reconstructed"
};

inline std::filesystem::path layerPath(const std::filesystem::path &masterNPY,std::string_view layer) {
    if (layer.empty()) return masterNPY;
    if (std::find(renderLayerNames.begin(),renderLayerNames.end(),layer)==renderLayerNames.end())
        throw std::invalid_argument("Unknown render layer.");
    auto path=masterNPY;
    path.replace_extension(std::string(layer)+".npy");
    return path;
}

inline std::vector<std::string> commonLayers(const std::filesystem::path &aNPY,
                                             const std::filesystem::path &bNPY) {
    std::vector<std::string> result;
    if (aNPY.empty() || bNPY.empty()) return result;
    auto exists=[](const std::filesystem::path &path) {
        std::error_code ec;
        return std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec));
    };
    for (const auto *name:renderLayerNames)
        if (exists(layerPath(aNPY,name)) && (aNPY==bNPY || exists(layerPath(bNPY,name))))
            result.emplace_back(name);
    return result;
}

} // namespace studio
