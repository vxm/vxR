#import "ABCanvas.h"
#include "ABPixels.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
using namespace studio;
constexpr CGFloat strip=25;
constexpr double limit=.05;
constexpr size_t radius=4;
constexpr ABRGB neutral={46,51,61}, negative={81,198,251}, positive={255,184,67};

NSColor *color(const ABRGB &rgb) {
    return [NSColor colorWithSRGBRed:rgb[0]/255 green:rgb[1]/255 blue:rgb[2]/255 alpha:1];
}
void caption(NSString *text, CGFloat x, CGFloat y, NSColor *ink, double align=0) {
    auto attrs=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightMedium],
                 NSForegroundColorAttributeName:ink};
    NSSize s=[text sizeWithAttributes:attrs];
    [text drawAtPoint:NSMakePoint(round(x-align*s.width),round(y-s.height/2)) withAttributes:attrs];
}
double luminance(const ABRGB &c) { return .2126*c[0]+.7152*c[1]+.0722*c[2]; }
NSImage *imageFrom(NSBitmapImageRep *rep) {
    auto image=[[NSImage alloc] initWithSize:NSMakeSize(rep.pixelsWide,rep.pixelsHigh)];
    [image addRepresentation:rep];
    return image;
}
NSImage *preview(NSString *path,const ABPixels &pixels) {
    NSData *bytes=[NSData dataWithContentsOfFile:path];
    auto rep=bytes.length ? [[NSBitmapImageRep alloc] initWithData:bytes] : nil;
    if (!rep || !rep.bitmapData)
        throw std::runtime_error("Cannot read preview "+std::string(path.lastPathComponent.UTF8String));
    if (size_t(rep.pixelsWide)!=pixels.width || size_t(rep.pixelsHigh)!=pixels.height)
        throw std::runtime_error("PNG dimensions do not match the RGB64 master.");
    return imageFrom(rep);
}
NSImage *difference(const ABPixels &pixels) {
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
        pixelsWide:pixels.width pixelsHigh:pixels.height bitsPerSample:8 samplesPerPixel:3
        hasAlpha:NO isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:24];
    if (!rep.bitmapData) throw std::runtime_error("Cannot allocate the difference image.");
    // A fixed scale lets the same color mean the same change between trials.
    for (size_t y=0;y<pixels.height;++y) {
        auto dst=rep.bitmapData+y*rep.bytesPerRow;
        for (size_t x=0;x<pixels.width;++x) {
            double value=luminance(pixels.delta(x,y));
            const auto &ink=value<0 ? negative : positive;
            double t=std::min(std::abs(value)/limit,1.);
            for (int c=0;c<3;++c) *dst++=std::lround(neutral[c]+t*(ink[c]-neutral[c]));
        }
    }
    return imageFrom([rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep);
}
std::filesystem::path master(NSString *png) {
    return [png.stringByDeletingPathExtension stringByAppendingPathExtension:@"npy"].fileSystemRepresentation;
}
}

@implementation ABCanvas {
    studio::ABPixels _pixels;
    NSImage *_a, *_b, *_delta;
    CGFloat _split;
    BOOL _dragging, _blinking;
    NSTrackingArea *_tracking;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if ((self=[super initWithFrame:frame])) {
        _split=.5;
        _points=@[];
        self.accessibilityLabel=@"Render comparison";
    }
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }

- (void)clear {
    _a=_b=_delta=nil;
    _pixels=studio::ABPixels{};
    _blinking=_dragging=NO;
    _split=.5;
    if (_readout) _readout(@"");
    self.needsDisplay=YES;
}
- (BOOL)loadA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error {
    [self clear];
    try {
        if (!aPNG.length || !bPNG.length) throw std::runtime_error("Missing preview path.");
        _pixels=studio::ABPixels::load(master(aPNG),master(bPNG));
        _a=preview(aPNG,_pixels);
        if (![aPNG isEqualToString:bPNG]) {
            _b=preview(bPNG,_pixels);
            _delta=difference(_pixels);
        }
    } catch (const std::exception &e) {
        [self clear];
        if (error) *error=[NSString stringWithUTF8String:e.what()] ?: @"Cannot load comparison.";
        return NO;
    }
    [self summary];
    return YES;
}
- (void)setMode:(NSInteger)value {
    _mode=value;
    _blinking=_dragging=NO;
    self.needsDisplay=YES;
}
- (void)setPoints:(NSArray<NSArray<NSNumber *> *> *)points {
    NSMutableArray *clean=[NSMutableArray array];
    for (NSArray *p in points) {
        if (![p isKindOfClass:NSArray.class] || p.count!=2 ||
            ![p[0] isKindOfClass:NSNumber.class] || ![p[1] isKindOfClass:NSNumber.class]) continue;
        [clean addObject:@[p[0],p[1]]];
        if (clean.count==3) break;
    }
    _points=clean.copy;
    self.needsDisplay=YES;
}
- (NSRect)imageRect {
    CGFloat width=NSWidth(self.bounds), height=NSHeight(self.bounds);
    if (!_a || width<=0 || height<=2*strip) return NSZeroRect;
    double scale=std::min({1.,width/_pixels.width,(height-2*strip)/_pixels.height});
    double w=scale*_pixels.width,h=scale*_pixels.height;
    return NSMakeRect(floor((width-w)/2),floor((height-h)/2),w,h);
}
- (void)drawMarks:(NSRect)r {
    CGFloat scale=NSWidth(r)/_pixels.width;
    CGFloat span=NSWidth(r)/3;
    for (NSUInteger i=0;i<_points.count;++i) {
        size_t x=_points[i][0].unsignedIntegerValue,y=_points[i][1].unsignedIntegerValue;
        if (x>=_pixels.width || y>=_pixels.height) continue;
        NSRect region=NSMakeRect(NSMinX(r)+(double(x)-radius)*scale,NSMinY(r)+(double(y)-radius)*scale,
                                 (2*radius+1)*scale,(2*radius+1)*scale);
        region=NSIntersectionRect(region,r);
        [NSColor.blackColor set]; NSFrameRectWithWidth(NSInsetRect(region,-1,-1),1);
        [NSColor.whiteColor set]; NSFrameRectWithWidth(region,1);
        CGFloat cx=NSMidX(region)+(x+26<_pixels.width ? 14 : -14);
        CGFloat cy=NSMidY(region)+(y>26 ? -14 : 14);
        [[NSColor colorWithWhite:.05 alpha:.92] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx-8,cy-8,16,16)] fill];
        caption([NSString stringWithFormat:@"%lu",i+1],cx,cy,NSColor.whiteColor,.5);
        double mean=luminance(_b ? _pixels.meanDelta(x,y,radius) : _pixels.meanA(x,y,radius));
        auto text=[NSString stringWithFormat:@"%lu   (%zu, %zu)   %@ %+.4g",i+1,x,y,_b?@"ΔY":@"Y",mean];
        caption(text,NSMinX(r)+(i+.5)*span,NSMaxY(r)+strip/2,
                !_b || !mean ? NSColor.whiteColor : color(mean<0?negative:positive),.5);
    }
}
- (void)drawRect:(NSRect)dirty {
    // AppKit can pass the enclosing window's damage rect on recent SDKs.
    NSRectClip(self.bounds);
    [color({21,24,30}) setFill]; NSRectFill(NSIntersectionRect(dirty,self.bounds));
    const auto soft=color({182,193,208});
    if (!_a) {
        caption(@"Waiting for a render",NSMidX(self.bounds),NSMidY(self.bounds),soft,.5);
        return;
    }
    NSRect r=self.imageRect;
    if (NSIsEmptyRect(r)) return;
    NSInteger mode=!_b ? 1 : _blinking ? (_mode==2 ? 1 : 2) : _mode;
    CGFloat top=NSMinY(r)-strip/2;
    CGFloat cut=round(NSMinX(r)+NSWidth(r)*_split);
    auto draw=[&](NSImage *image,NSRect clip) {
        if (NSIsEmptyRect(clip)) return;
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext.imageInterpolation=NSImageInterpolationNone;
        NSRectClip(clip);
        [image drawInRect:r fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
                 fraction:1 respectFlipped:YES hints:nil];
        [NSGraphicsContext restoreGraphicsState];
    };
    if (mode==0) {
        draw(_a,NSMakeRect(NSMinX(r),NSMinY(r),cut-NSMinX(r),NSHeight(r)));
        draw(_b,NSMakeRect(cut,NSMinY(r),NSMaxX(r)-cut,NSHeight(r)));
        [NSColor.blackColor setFill]; NSRectFill(NSMakeRect(cut-1,NSMinY(r),2,NSHeight(r)));
        [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(cut,NSMinY(r),1,NSHeight(r)));
        caption(@"A",NSMinX(r),top,NSColor.whiteColor);
        caption(@"Drag to wipe",NSMidX(r),top,soft,.5);
        caption(@"B",NSMaxX(r),top,NSColor.whiteColor,1);
    } else if (mode==3) {
        draw(_delta,r);
        caption([NSString stringWithFormat:@"≤ −%.2f    Darker",limit],NSMinX(r),top,color(negative));
        caption(@"Linear ΔY    B − A    Gray = 0",NSMidX(r),top,soft,.5);
        caption([NSString stringWithFormat:@"Brighter    ≥ +%.2f",limit],NSMaxX(r),top,color(positive),1);
    } else {
        draw(mode==1 ? _a : _b,r);
        caption(mode==1 ? @"A" : @"B",NSMinX(r),top,NSColor.whiteColor);
        caption(@"Display PNG",NSMaxX(r),top,soft,1);
    }
    if (_points.count) [self drawMarks:r];
    else caption(@"Shift-click to mark up to three 9 × 9 patches",NSMidX(r),NSMaxY(r)+strip/2,soft,.5);
}

- (void)summary {
    if (!_readout || !_a) return;
    NSString *warning=_pixels.blackA && _pixels.blackB ? @"All black" :
                      _pixels.blackA ? @"A is black" : _pixels.blackB ? @"B is black" : @"";
    NSString *stats=!_b ? @"A only" : _pixels.identical ? @"Identical    Δ = 0" :
        [NSString stringWithFormat:@"RMSE %.5g    Max |Δ| %.5g",_pixels.rmse,_pixels.maxAbs];
    _readout([NSString stringWithFormat:@"%zu × %zu    Linear RGB64    %@    %@",_pixels.width,_pixels.height,stats,warning]);
}
- (BOOL)pixelForEvent:(NSEvent *)event x:(size_t &)x y:(size_t &)y {
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    auto r=self.imageRect;
    if (!NSMouseInRect(p,r,YES)) return NO;
    x=(p.x-NSMinX(r))*_pixels.width/NSWidth(r);
    y=(p.y-NSMinY(r))*_pixels.height/NSHeight(r);
    return x<_pixels.width && y<_pixels.height;
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_tracking) [self removeTrackingArea:_tracking];
    _tracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited |
        NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}
- (void)mouseExited:(NSEvent *)event { [self summary]; }
- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseMoved:(NSEvent *)event {
    if (!_a || !_readout) return;
    size_t x,y;
    if (![self pixelForEvent:event x:x y:y]) { [self summary]; return; }
    auto a=_pixels.a(x,y), b=_pixels.b(x,y), d=_pixels.delta(x,y);
    NSString *left=[NSString stringWithFormat:@"(%zu, %zu)  A  %.4g %.4g %.4g",x,y,a[0],a[1],a[2]];
    _readout(!_b ? left : [left stringByAppendingFormat:@"   B  %.4g %.4g %.4g   Δ  %+.3g %+.3g %+.3g",
                           b[0],b[1],b[2],d[0],d[1],d[2]]);
}
- (void)mouseDown:(NSEvent *)event {
    if (!_a || ![self.window makeFirstResponder:self]) return;
    size_t x,y;
    if (![self pixelForEvent:event x:x y:y]) return;
    _dragging=NO;
    if (event.modifierFlags & NSEventModifierFlagShift) {
        NSMutableArray *marks=_points.mutableCopy;
        NSUInteger i=0;
        for (NSArray<NSNumber *> *point in _points) {
            if (std::abs(point[0].doubleValue-x)<=radius && std::abs(point[1].doubleValue-y)<=radius) break;
            ++i;
        }
        if (i<_points.count) [marks removeObjectAtIndex:i];
        else if (_points.count<3) [marks addObject:@[@(x),@(y)]];
        else { NSBeep(); return; }
        self.points=marks;
        if (_pointsChanged) _pointsChanged(_points);
    } else if (_mode==0 && _b) {
        _dragging=YES;
        [self mouseDragged:event];
    }
}
- (void)mouseDragged:(NSEvent *)event {
    if (!_dragging || NSIsEmptyRect(self.imageRect)) return;
    CGFloat x=[self convertPoint:event.locationInWindow fromView:nil].x;
    _split=std::clamp((x-NSMinX(self.imageRect))/NSWidth(self.imageRect),0.,1.);
    [self mouseMoved:event];
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)event { _dragging=NO; }
- (void)keyDown:(NSEvent *)event {
    if (_b && [event.charactersIgnoringModifiers isEqualToString:@" "]) {
        _blinking=YES;
        self.needsDisplay=YES;
    } else [super keyDown:event];
}
- (void)keyUp:(NSEvent *)event {
    if (_blinking && [event.charactersIgnoringModifiers isEqualToString:@" "]) {
        _blinking=NO;
        self.needsDisplay=YES;
    } else [super keyUp:event];
}
- (BOOL)resignFirstResponder {
    _blinking=_dragging=NO;
    self.needsDisplay=YES;
    return [super resignFirstResponder];
}
@end
