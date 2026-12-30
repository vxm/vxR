#pragma once
#import <AppKit/AppKit.h>
#include "InstanceSimulation.h"

@interface ParticleWindow : NSWindowController <NSWindowDelegate,NSTextFieldDelegate>
@property(nonatomic,copy) BOOL (^bake)(const studio::InstanceSnapshot &,double radius);
- (void)setPrototype:(NSString *)name;
@end
