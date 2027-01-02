#pragma once
#include "Scene.h"

namespace studio {

// Use the saved camera, even when the viewport has orbited away from it.
// Thin and physical lenses focus at an axial depth. Legacy rays use a sphere.
double focusDistance(const Node &camera, Vec world, const std::filesystem::path &sceneDir = {});
void validateFocusDistance(const Node &camera, double distance, const std::filesystem::path &sceneDir = {});

// First-order film scales in mm for the editor's physical camera projection.
// Cylindrical lenses have distinct horizontal and vertical meridians.
// Invalid or unsupported prescriptions keep a usable 44.56 mm preview.
struct FocusScales { double x, y; };
FocusScales focusImageScales(const Node &camera, double distance, const std::filesystem::path &sceneDir);

} // namespace studio
