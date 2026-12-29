#pragma once
#import <AppKit/AppKit.h>
#include "Gizmo.h"

// A transparent sibling of the GL surface. Never participates in ID picking,
// scene captures, ray tracing or mouse event dispatch.
@interface GizmoOverlay : NSView {
@public
    studio::Gizmo widget;
    studio::Handle highlight;
    NSString *readout;
}
- (void)hover:(studio::Handle)handle;
@end
