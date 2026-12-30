#pragma once
#import <AppKit/AppKit.h>
#include "Document.h"

// Canvas positions are view state. Only a completed connection changes
// the scene, through the same editor owner as inspector edits and undo.
@interface NodeCanvas : NSView
@property(nonatomic,copy) void (^selectNode)(NSUInteger index);
@property(nonatomic,copy) void (^connect)(NSUInteger provider,NSUInteger consumer,NSString *field);
@property(nonatomic,copy) void (^feedback)(NSString *message);
- (void)showDocument:(const studio::Document &)doc selection:(NSInteger)index focused:(BOOL)focused;
- (void)fit;
- (void)resetLayout;
- (void)revealSelection;
- (void)zoom:(double)factor;
@end
