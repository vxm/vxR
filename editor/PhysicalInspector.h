#pragma once
#import <AppKit/AppKit.h>
#include "PhysicalControls.h"

@class PhysicalInspector;
@protocol PhysicalInspectorDelegate <NSObject>
- (BOOL)inspector:(PhysicalInspector *)view edit:(NSString *)field value:(NSString *)value;
- (void)pickFocus:(id)sender;
- (void)localMaterial:(id)sender;
@end

@interface PhysicalInspector : NSView <NSTextFieldDelegate>
@property(nonatomic,readonly) NSUInteger node;
- (instancetype)initWithWidth:(CGFloat)width controls:(const studio::PhysicalControls &)controls
                       editor:(id<PhysicalInspectorDelegate>)editor;
@end
