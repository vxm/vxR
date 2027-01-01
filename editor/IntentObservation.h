#pragma once
#include "MeetingTimeline.h"

namespace studio {
enum class FloorCue { none, self, sight, voice };
struct IntentObservation {
    FloorCue actorCue=FloorCue::none, incumbentCue=FloorCue::none;
    SimulationClock::Time at=0, overlap=0;
    int bin=0;
    bool stopped=false;
};

// Indices are zero-based. An observer never classifies their own action.
IntentObservation observeFloor(const MeetingTimeline &,const MeetingSignals &,int incoming,int observer);
} // namespace studio
