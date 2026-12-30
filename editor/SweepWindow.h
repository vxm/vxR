#pragma once
#import <AppKit/AppKit.h>
@protocol WranglerDelegate;
@interface SweepWindow : NSWindowController <NSWindowDelegate>
- (instancetype)initWithEditor:(id<WranglerDelegate>)editor;
- (void)showSweep:(NSString *)identifier;
@end
