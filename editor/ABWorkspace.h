#pragma once
#import <AppKit/AppKit.h>
#import "ABTrial.h"
@class ABCanvasContent;

@protocol ABWorkspaceDelegate
- (BOOL)draftAvailable;
- (BOOL)wranglerRunning;
- (BOOL)trialAvailable;
- (void)renderDidEnd:(BOOL)saved;
- (BOOL)promoteTrial:(const studio::ABTrial &)trial;
- (void)openTrial:(id)sender;
- (void)trialMenu:(NSButton *)sender;
- (void)showWrangler:(id)sender;
- (void)inspectA:(NSString *)a b:(NSString *)b content:(ABCanvasContent *)content
           marks:(NSArray *)marks origin:(NSString *)origin;
- (void)enqueue:(const studio::ABTrial &)trial sweep:(studio::SweepRange)range completion:(void (^)(NSString *,NSUInteger))completion;
@end

@interface ABWorkspace : NSWindowController <NSWindowDelegate,NSTextFieldDelegate>
- (instancetype)initWithTrial:(const studio::ABTrial &)trial editor:(id<ABWorkspaceDelegate>)editor;
@property(nonatomic,readonly) BOOL running;
@property(nonatomic,readonly) BOOL ownsRun;
@property(nonatomic,readonly) BOOL canCompose;
- (void)refreshQueueControls;
- (void)recoverIfInterrupted;
- (void)pause:(id)sender;
- (void)stop;
@end
