#pragma once
#import <AppKit/AppKit.h>
#import "ABTrial.h"

@protocol ABWorkspaceDelegate
- (BOOL)trialAvailable;
- (void)renderDidEnd:(BOOL)saved;
- (BOOL)promoteTrial:(const studio::ABTrial &)trial;
- (void)openTrial:(id)sender;
- (void)trialMenu:(NSButton *)sender;
@end

@interface ABWorkspace : NSWindowController <NSWindowDelegate,NSTextFieldDelegate>
- (instancetype)initWithTrial:(const studio::ABTrial &)trial editor:(id<ABWorkspaceDelegate>)editor;
@property(nonatomic,readonly) BOOL running;
@property(nonatomic,readonly) BOOL ownsRun;
- (void)recoverIfInterrupted;
- (void)pause:(id)sender;
- (void)stop;
@end
