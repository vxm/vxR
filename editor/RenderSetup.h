#pragma once
#import <AppKit/AppKit.h>
#import "RenderRecipe.h"

enum class SetupAction : NSInteger { cancel, render, node, compare, queue, inspect, graph, sweep };

@interface RenderSetup : NSWindowController <NSTableViewDataSource,NSTableViewDelegate,NSSearchFieldDelegate>
- (instancetype)initWithDocument:(const studio::Document &)doc name:(NSString *)name
                          recipe:(studio::RenderRecipe)recipe;
@property(nonatomic,readonly) studio::RenderRecipe recipe;
@property(nonatomic,readonly) NSInteger nodeIndex;
@end
