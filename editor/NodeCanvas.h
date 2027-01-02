#pragma once
#import <AppKit/AppKit.h>
#include "Document.h"
namespace studio { struct NodeGraph; }

typedef NS_ENUM(NSInteger, NodeScope) { NodeScopeAll, NodeScopeConnected, NodeScopeShaders };

// Canvas positions are view state. Only a completed connection changes
// the scene, through the same editor owner as inspector edits and undo.
@interface NodeCanvas : NSView
@property(nonatomic,copy) void (^selectNode)(NSUInteger index);
@property(nonatomic,copy) void (^connect)(NSUInteger provider,NSUInteger consumer,NSString *field);
@property(nonatomic,copy) void (^feedback)(NSString *message);
- (void)showDocument:(const studio::Document &)doc selection:(NSInteger)index scope:(NodeScope)scope;
- (const studio::NodeGraph &)graph;
- (NSUInteger)receiver;
- (void)fit;
- (void)resetLayout;
- (void)revealSelection;
- (void)zoom:(double)factor;
@end
