#pragma once

#include "Document.h"

namespace studio {

struct ABMaterial {
    std::size_t shader;
    // Sorted scene indices. Affected includes active prototypes and placements
    // inheriting from them, but excludes placements with a different override.
    std::vector<std::size_t> targets, affected;
    double roughness;
};

ABMaterial inspectMaterial(const Document &, const std::vector<std::size_t> &selected);
// A local copy at unchanged roughness is the material-binding control.
bool applyRoughness(Document &, const std::vector<std::size_t> &selected, double roughness, bool local);

} // namespace studio
