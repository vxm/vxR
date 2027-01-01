#pragma once
#import "InteractionTrace.h"
#include "InteractionSight.h"

// A selection in the recording. Only the optical experiment can change.
@interface InteractionMoment : NSObject
@property(nonatomic, readonly) InteractionTrace *trace;
@property(nonatomic, readonly) NSUInteger index, listener;
@property(nonatomic, readonly) NSDictionary *turn, *before, *after;
@property(nonatomic, readonly) NSString *name, *ballot, *vote;
@property(nonatomic, readonly) BOOL unstable;
- (instancetype)initWithTrace:(InteractionTrace *)trace index:(NSUInteger)index
                     listener:(NSUInteger)listener dividerCm:(int)height;
- (const studio::InteractionStage &)stage;
- (const studio::InteractionSight &)sight;
- (NSDictionary *)recordFromEyes:(BOOL)eyes;
// Validates and freezes a stand-alone native scene and its audit trail.
// Throws std::exception on error. Never replaces an existing snapshot.
- (NSString *)saveIn:(NSString *)parent fromEyes:(BOOL)eyes;
@end
