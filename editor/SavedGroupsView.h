#pragma once

#import <AppKit/AppKit.h>
#include "Document.h"

@protocol SavedGroupsDelegate <NSObject>
- (void)newGroup:(id)sender;
- (void)recallGroup:(id)sender;
- (void)renameGroup:(id)sender;
- (void)updateGroup:(id)sender;
- (void)deleteGroup:(id)sender;
@end

@interface SavedGroupsView : NSView
- (instancetype)initWithFrame:(NSRect)frame editor:(id<SavedGroupsDelegate>)editor;
- (void)refresh:(const std::vector<studio::SavedGroup> &)groups
       matching:(NSInteger)active canCreate:(BOOL)canCreate;
@end
