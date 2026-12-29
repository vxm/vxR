#pragma once

#import <AppKit/AppKit.h>

// PNGs are for display only. Measurements use the corresponding RGB64 NPY files.
@interface ABCanvas : NSView
// Passing the same path twice shows A alone while the rest of the trial runs.
- (BOOL)loadA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error;
- (void)clear;
@property(nonatomic) NSInteger mode; // 0 wipe, 1 A, 2 B, 3 signed luminance difference
@property(nonatomic,copy) void (^readout)(NSString *text);
@property(nonatomic,copy) void (^pointsChanged)(NSArray<NSArray<NSNumber *> *> *points);
// Up to three [x,y] integer pixels from the top left. Preserved across loads.
@property(nonatomic,copy) NSArray<NSArray<NSNumber *> *> *points;
@end
