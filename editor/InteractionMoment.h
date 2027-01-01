#pragma once
#import "InteractionComparison.h"
#include "InteractionSight.h"

// turn preserves the recorded source. event, before and after are the
// corresponding results from the joint hearing and sight simulation.
@interface InteractionMoment : NSObject
@property(nonatomic, readonly) InteractionTrace *trace;
@property(nonatomic, readonly) InteractionComparison *comparison;
@property(nonatomic, readonly) NSUInteger index, listener;
@property(nonatomic, readonly) int stageTick;
@property(nonatomic, readonly) NSDictionary *turn, *event, *before, *after;
@property(nonatomic, readonly) NSString *name, *ballot, *vote;
@property(nonatomic, readonly) BOOL unstable;
- (instancetype)initWithComparison:(InteractionComparison *)comparison
                             index:(NSUInteger)index listener:(NSUInteger)listener;
- (const studio::InteractionStage &)stage;
- (const studio::InteractionSight &)sight;
- (NSDictionary *)recordFromEyes:(BOOL)eyes;
// Validates and freezes a stand-alone native scene and its audit trail.
// Throws std::exception on error. Never replaces an existing snapshot.
- (NSString *)saveIn:(NSString *)parent fromEyes:(BOOL)eyes;
@end
