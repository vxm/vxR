#pragma once
#import "InteractionComparison.h"

// One explicit series of completed meetings, using the combined branch.
// Scrubbing the timeline, changing controls and opening logs never append.
@interface InteractionSeries : NSObject
@property(nonatomic,readonly) NSString *path;
@property(nonatomic,readonly) NSArray *meetings;
- (instancetype)initWithTrace:(InteractionTrace *)trace path:(NSString *)path;
- (NSArray *)remember:(InteractionComparison *)run log:(NSString *)savedLog;
// An agent can query its own history as of a completed meeting.
- (NSDictionary *)beliefsForObserver:(NSString *)seat afterMeetings:(NSUInteger)count;
@end
