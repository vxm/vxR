#pragma once
#import <AppKit/AppKit.h>
#include "Document.h"
@protocol NodeEditorDelegate
- (void)selectGraphNode:(NSUInteger)index;
- (void)connectOutput:(NSUInteger)provider input:(NSUInteger)consumer field:(NSString *)field;
- (void)inspectGraphNode:(id)sender;
- (void)showMaterialInspector:(id)sender;
- (void)undo:(id)sender;
- (void)redo:(id)sender;
@end
@interface NodeWindow : NSWindowController
- (instancetype)initWithEditor:(id<NodeEditorDelegate>)editor;
- (void)refresh:(const studio::Document &)doc selection:(NSInteger)index;
- (void)message:(NSString *)message;
@end
