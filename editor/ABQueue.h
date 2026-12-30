#pragma once
#import "ABTrial.h"

// One runner per checkout. Live edits publish a new immutable waiting list
// while the renderer keeps its own trial lock.
@interface ABQueue : NSObject
// Keys: jobs (array), completed (first unfinished index), state (ready,
// running, paused, failed, finished), message. Each job has id (trial
// folder UUID), digest, scene, shader, baseline, roughness, local, uhd.
+ (NSDictionary *)snapshot;
// Returns the saved trial ID. Its position may change before the UI reloads.
+ (NSString *)enqueue:(studio::ABTrial)trial;
// Register a background save before starting expensive asset checks. The
// last comparison waits for registered additions before closing the run.
- (void)scheduleAddition:(dispatch_block_t)save;
// The target is another waiting job, or nil for the end of the list.
+ (void)moveJob:(NSString *)identifier beforeJob:(NSString *)target;
+ (NSUInteger)firstWaiting:(NSDictionary *)snapshot;
+ (studio::ABTrial)draftForJob:(NSDictionary *)job;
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
