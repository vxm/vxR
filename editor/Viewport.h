#pragma once
#import <AppKit/AppKit.h>
#include "Gizmo.h"

@protocol ViewportDelegate <NSObject>
- (void)pick:(NSInteger)node;
- (void)moveSelection:(studio::Vec)shift;
- (void)chooseTool:(studio::Tool)tool;
- (void)toggleSolo:(id)sender;
- (void)commitTransform:(const studio::Matrix &)model tool:(studio::Tool)tool;
- (void)storeCamera:(const studio::Matrix &)pose;
@end

@interface Viewport : NSOpenGLView
@property(nonatomic, weak) id<ViewportDelegate> editor;
@property(nonatomic) NSInteger selected;
@property(nonatomic) studio::Tool tool;
@property(nonatomic) BOOL solo;
@property(nonatomic, readonly) BOOL canSolo;
- (BOOL)handleShortcut:(NSEvent *)event;
- (void)attachOverlay;
- (studio::Vec)selectionCenter;
@property(nonatomic) BOOL wireframe;
@property(nonatomic, readonly) NSString *summary;
- (void)load:(const studio::Document &)doc directory:(const std::filesystem::path &)dir reset:(BOOL)reset;
- (void)frameSelection:(id)sender;
- (void)cameraView:(id)sender;
- (void)applyView:(id)sender;
- (BOOL)snapshot:(NSString *)path;
@end
