#pragma once
#import <AppKit/AppKit.h>
#include "Gizmo.h"

namespace studio { using PlacementEdits=std::vector<std::pair<std::size_t,Matrix>>; }

@protocol ViewportDelegate <NSObject>
- (void)pick:(NSInteger)node extending:(BOOL)extending;
- (void)selectGeometry:(id)sender;
- (void)chooseTool:(studio::Tool)tool;
- (void)toggleSolo:(id)sender;
- (void)commitTransforms:(const studio::PlacementEdits &)placements tool:(studio::Tool)tool;
- (void)storeCamera:(const studio::Matrix &)pose;
- (void)pickFocus:(id)sender;
- (void)focusOn:(studio::Vec)world node:(NSUInteger)node;
@end

@interface Viewport : NSOpenGLView
@property(nonatomic, weak) id<ViewportDelegate> editor;
@property(nonatomic,copy) NSIndexSet *selectionIndexes;
- (BOOL)canGroup:(NSUInteger)node;
- (studio::Vec)groupPivot;
- (BOOL)uniformGroup;
- (void)translateSelection:(studio::Vec)delta;
@property(nonatomic) studio::Tool tool;
@property(nonatomic) BOOL pickingFocus;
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
