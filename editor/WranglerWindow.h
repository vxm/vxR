#pragma once
#import <AppKit/AppKit.h>
#import "ABQueue.h"

@protocol WranglerDelegate
- (void)openSweep:(NSString *)identifier;
- (void)showWrangler:(id)sender;
- (void)composeComparison:(id)sender;
- (BOOL)draftAvailable;
- (void)presentTrial:(const studio::ABTrial &)trial;
- (BOOL)trialAvailable;
- (void)reviewTrial:(NSString *)path;
- (void)renderDidEnd:(BOOL)saved;
@end

@interface WranglerWindow : NSWindowController <NSTableViewDelegate,NSTableViewDataSource>
- (instancetype)initWithEditor:(id<WranglerDelegate>)editor;
@property(nonatomic,readonly) BOOL running;
@property(nonatomic,readonly) BOOL adding;
- (BOOL)recover;
- (void)enqueue:(const studio::ABTrial &)trial sweep:(studio::SweepRange)range completion:(void (^)(NSString *error,NSUInteger count))completion;
- (void)pause:(id)sender;
@end
