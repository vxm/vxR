#pragma once
#import <AppKit/AppKit.h>
@class ABCanvasContent;

@interface RenderInspector : NSWindowController <NSWindowDelegate>
- (void)showA:(NSString *)aNPY b:(NSString *)bNPY content:(ABCanvasContent *)content
        marks:(NSArray *)marks origin:(NSString *)origin;
@end
