#pragma once

#include "InstanceSimulation.h"

namespace studio {

inline constexpr std::size_t maxBakeCount = 4096;

// Resolve a shared mesh prototype, bake a single evaluated tick, and return
// the document index of the first placement. All placements undo together.
std::size_t bakeInstances(Document &doc, const InstanceSnapshot &snapshot, double radius,
                          const std::filesystem::path &directory);

} // namespace studio
