#pragma once
#import <AppKit/AppKit.h>

// Shared by Render Preview and the current leg of a comparison.
@interface LiveRenderView : NSView
- (void)begin:(NSString *)title;
- (void)refresh:(NSString *)path width:(unsigned)width height:(unsigned)height;
- (void)paused;
- (void)restoring;
- (void)finish:(NSString *)png stopped:(BOOL)stopped;
@end
