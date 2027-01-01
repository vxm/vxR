#pragma once
#include "InteractionStage.h"

namespace studio {

// Explicit assumptions for a single speech band in the staged meeting.
inline constexpr double stageMouthY=1.34, soundSpeed=343.0, speechProxyHz=2000.0;
inline constexpr double soundLeakEnergy=0.01, soundFresnelScale=20.0;

struct InteractionSound {
    double distance=0; // Direct mouth-to-ear distance in metres.
    double detour=0;   // Excess path length over the top or around a side.
    double lossDb=0;   // Incremental loss relative to the recorded open room.
    bool blocked=false, overTop=false;
};

// Relative geometric estimate. The recorded SNR already includes distance
// loss and local noise. Subtract only lossDb when evaluating a listener.
InteractionSound interactionSound(const InteractionStage &stage,int listener);

} // namespace studio
