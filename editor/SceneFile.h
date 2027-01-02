#pragma once

#include "Document.h"
#include <filesystem>
#include <string>

namespace studio {

// Studio storage only. Renderer snapshots continue to use Document::serialize().
bool isBinaryScene(const std::filesystem::path &path);
std::string encodeSceneFile(const std::filesystem::path &path, const std::string &sceneText);
// Validation parses the authoritative text once. Return the checked document
// directly so callers never parse a second copy or skip the index check.
Document decodeSceneFile(const std::filesystem::path &path, const std::string &bytes);

} // namespace studio
