#pragma once
#import <AppKit/AppKit.h>
#include "InstanceSimulation.h"

@interface ParticleWindow : NSWindowController <NSWindowDelegate,NSTextFieldDelegate>
- (instancetype)initWithCrowd:(BOOL)crowd;
@property(nonatomic,copy) BOOL (^bake)(const studio::InstanceSnapshot &,double radius);
- (void)setPrototype:(NSString *)name;
@end
