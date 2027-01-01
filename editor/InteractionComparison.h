#pragma once
#import "InteractionTrace.h"
#include "InteractionStage.h"
#include "MeetingTimeline.h"

namespace studio {

enum class ConversationMode { rules, yieldOnly, repeatOnly, learned, reactive, alwaysYield, elapsed, anticipate, repair };
NSString *conversationName(ConversationMode mode);
NSString *intentName(FloorIntent intent);

// All four branches start with the same seating, planned speech and background.
// Local responses to the divider can change the actual schedule.
struct InteractionSettings {
    int dividerCm=178;
    int noiseDb=0; // Raise the noise floor for every listener, including the masked turn.
    bool onRequest=true;
    bool trolley=true;
    MeetingTiming timing{};
    ConversationMode policy=ConversationMode::rules;
    SpeechLengths speech{};
    FloorIntentions intentions{};
    bool operator==(const InteractionSettings &b) const {
        return dividerCm==b.dividerCm && noiseDb==b.noiseDb &&
               onRequest==b.onRequest && trolley==b.trolley && timing==b.timing && policy==b.policy &&
               speech==b.speech && intentions==b.intentions;
    }
};
}

// The immutable recording supplies the initial sources and open-table signals.
// Each branch replays the exchange locally, without language-model calls.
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
// Only this observer's completed observations, excluding experiment labels.
- (NSArray *)inferencesAtTick:(int)tick observer:(NSString *)seat branch:(NSString *)branch;
- (NSString *)saveLogIn:(NSString *)parent;
@end
