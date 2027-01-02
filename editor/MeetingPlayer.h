#pragma once
#import "InteractionComparison.h"

// Main-thread transport. Speech synthesis and mixing run on one worker.
@interface MeetingPlayer : NSObject
@property(nonatomic,copy) void (^status)(NSString *state, NSString *message, double seconds, NSArray<NSString *> *speakers);
@property(nonatomic,readonly) NSString *state;
- (void)play:(InteractionComparison *)comparison log:(NSString *)comparisonLog;
- (void)play:(InteractionComparison *)comparison log:(NSString *)comparisonLog
    listener:(NSInteger)seat bypassDivider:(BOOL)bypass fromTurn:(NSUInteger)index;
- (void)togglePause;
- (void)stop;
@end
