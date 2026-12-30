#pragma once
#import "ABTrial.h"

// One runner per checkout. Live edits publish a new immutable waiting list
// while the renderer keeps its own trial lock.
@interface ABQueue : NSObject
// Keys: jobs (array), completed (first unfinished index), state (ready,
// running, paused, failed, finished), message. Each job has id (trial
// folder UUID), digest, scene, shader, baseline, roughness, local, uhd.
+ (NSDictionary *)snapshot;
+ (void)enqueue:(studio::ABTrial)trial;
// The target is another waiting job, or nil for the end of the list.
+ (void)moveJob:(NSString *)identifier beforeJob:(NSString *)target;
+ (NSUInteger)firstWaiting:(NSDictionary *)snapshot;
+ (void)removeJob:(NSString *)identifier;
+ (void)clearCompleted;
+ (std::filesystem::path)directory:(NSDictionary *)job;
// Use one instance per execution. Blocks the calling worker. When automatic
// is YES, run only a previously running queue. Pause and stop can be called
// from the UI thread. Exceptions report failures, including lock contention.
- (void)runAutomatic:(BOOL)automatic progress:(void (^)(NSUInteger index,NSString *status))progress;
- (void)pause;
- (BOOL)stopJob:(NSString *)identifier;
@end
