#pragma once

#include <filesystem>
#include <string>

namespace studio {

// Studio storage only. Renderer snapshots continue to use Document::serialize().
bool isBinaryScene(const std::filesystem::path &path);
std::string encodeSceneFile(const std::filesystem::path &path, const std::string &sceneText);
std::string decodeSceneFile(const std::filesystem::path &path, const std::string &bytes);

} // namespace studio
