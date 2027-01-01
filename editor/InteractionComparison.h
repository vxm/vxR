#pragma once
#import "InteractionTrace.h"
#include "InteractionStage.h"
#include "MeetingTimeline.h"

namespace studio {

// All four branches use the same seating, speech schedule and background.
// Only the divider's optical and acoustic effects vary across branches.
struct InteractionSettings {
    int dividerCm=178;
    int noiseDb=0; // Raise the noise floor for every listener, including the masked turn.
    bool onRequest=true;
    bool trolley=true;
    MeetingTiming timing{};
    bool operator==(const InteractionSettings &b) const {
        return dividerCm==b.dividerCm && noiseDb==b.noiseDb &&
               onRequest==b.onRequest && trolley==b.trolley && timing==b.timing;
    }
};
}

// The immutable recording supplies the initial sources and open-table signals.
// Each branch replays the whole exchange from turn one, with no model calls.
@interface InteractionComparison : NSObject
@property(nonatomic,readonly) InteractionTrace *trace;
@property(nonatomic,readonly) NSDictionary *report;
- (instancetype)initWithTrace:(InteractionTrace *)trace settings:(studio::InteractionSettings)settings;
- (studio::InteractionSettings)settings;
- (const studio::InteractionStage &)stage;
- (NSDictionary *)turnAt:(NSUInteger)index branch:(NSString *)branch;
// Absolute simulation time, on the same grid as evaluateParticles and
// CrowdSimulation::evaluate. No turn outcome is visible before perception.
- (NSDictionary *)sampleAtTick:(int)tick branch:(NSString *)branch;
- (NSString *)saveLogIn:(NSString *)parent;
@end
