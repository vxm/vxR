#pragma once
#import <AppKit/AppKit.h>
#include "SweepPixels.h"

// Decode and validate on a serial worker. The displayed bitmap and linear
// reader stay together even when rendering finishes out of sweep order.
@interface SweepFrame : NSObject {
@public
    std::unique_ptr<studio::SweepPixels> pixels;
    NSBitmapImageRep *bitmap;
    double rmse;
}
- (instancetype)initWithFolder:(const std::filesystem::path &)folder leg:(const char *)leg;
@end

@interface SweepCanvas : NSView
@property(nonatomic,copy) void (^update)(NSString *probe,NSString *zoom,BOOL canReview,BOOL canExport);
@property(nonatomic,copy) void (^review)(NSDictionary *job);
- (void)configure:(NSArray<NSDictionary *> *)jobs;
- (void)clear;
- (void)status:(NSString *)message at:(NSUInteger)index;
- (void)install:(SweepFrame *)frame at:(NSUInteger)index;
- (void)patch:(BOOL)enabled;
- (void)fit;
- (void)actual;
- (void)zoom:(double)factor;
- (void)unpin;
- (void)reviewSelected;
- (std::filesystem::path)saveSheet;
@end
