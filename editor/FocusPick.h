#pragma once
#include "Scene.h"
#include <optional>

namespace studio {
// Object ID and visibility (including Solo) come from the viewport. The
// sample is in its image gate, normalized from the lower left. Reads only
// the selected source file. Invalid mesh data can raise std::runtime_error.
std::optional<Vec> focusHit(const Camera &view,double u,double v,const Item &item);
} // namespace studio
