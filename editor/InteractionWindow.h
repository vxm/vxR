#pragma once
#import <AppKit/AppKit.h>

@interface InteractionWindow : NSWindowController
// Room, Agents, Timing, Memory. Navigation does not start playback or a trial.
- (void)showSection:(NSInteger)section;
@property(nonatomic,copy) void (^renderStage)(NSString *file);
@property(nonatomic,copy) void (^openStage)(NSString *file);
@end
