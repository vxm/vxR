#pragma once
#include "InteractionStage.h"

namespace studio {

// Direct visibility of the speaker's head from another seat. The diagram
// uses separate rays across the equator, including the centre ray.
struct SightRay {
    double x, z, distance;
    int hit; // seat index or divider
    static constexpr int divider=-1;
};

struct InteractionSight {
    int visible=0, samples=0;
    std::vector<SightRay> equator;
    const SightRay &centre() const { return equator.at(equator.size()/2); }
};

InteractionSight interactionSight(const InteractionStage &stage, int listener);

} // namespace studio
