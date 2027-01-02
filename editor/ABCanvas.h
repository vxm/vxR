#pragma once

#import <AppKit/AppKit.h>
#include "ABDisplay.h"
#include <atomic>
#include <memory>

// Both the PNG comparison and the raw inspector can hold the same immutable
// masters. Remapping exposure only replaces the small display bitmaps.
@interface ABCanvasContent : NSObject {
@public
    std::shared_ptr<const studio::ABPixels> pixels;
    NSBitmapImageRep *a,*b,*delta;
    NSPoint peakA,peakB;
    NSString *rawLabel;
}
@end

// Display bitmaps never enter the measurements.
@interface ABCanvas : NSView
// Decode immutable render data on a worker, then present it on the main thread.
+ (ABCanvasContent *)prepareA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error;
+ (ABCanvasContent *)rawA:(NSString *)aNPY b:(NSString *)bNPY reuse:(ABCanvasContent *)source
                  display:(studio::ABDisplay)settings cancel:(const std::atomic_bool &)cancel;
@property(nonatomic,readonly) ABCanvasContent *content;
- (void)focusPeak:(BOOL)second;
- (void)present:(ABCanvasContent *)content;
// Passing the same path twice shows A alone while the rest of the trial runs.
- (BOOL)loadA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error;
// Valid until clear/present. Incomplete comparisons return nullptr.
- (const studio::ABPixels *)comparison;
- (void)clear;
- (void)fitImage;
- (void)actualPixels;
- (void)zoomIn;
- (void)zoomOut;
@property(nonatomic,copy) void (^zoomChanged)(NSString *label);
// Labels describe the displayed pixels and follow them when blinking.
@property(nonatomic,copy) NSString *captionA;
@property(nonatomic,copy) NSString *captionB;
@property(nonatomic) NSInteger mode; // 0 wipe, 1 A, 2 B, 3 signed luminance difference, 4 pair
@property(nonatomic,copy) void (^readout)(NSString *text);
@property(nonatomic,copy) void (^pointsChanged)(NSArray<NSArray<NSNumber *> *> *points);
// Up to three [x,y] integer pixels from the top left. Preserved across loads.
@property(nonatomic,copy) NSArray<NSArray<NSNumber *> *> *points;
@end
