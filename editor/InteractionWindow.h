#pragma once
#import <AppKit/AppKit.h>

@interface InteractionWindow : NSWindowController
@property(nonatomic,copy) void (^renderStage)(NSString *file);
@property(nonatomic,copy) void (^openStage)(NSString *file);
@end
