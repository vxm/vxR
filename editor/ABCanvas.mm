#import "ABCanvas.h"
#include "ABPixels.h"
#include "ABViewTransform.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
using namespace studio;
constexpr CGFloat strip=25;
constexpr double limit=.05;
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
NSRect reticleRect(NSPoint p) { return NSMakeRect(p.x-8,p.y-8,16,16); }
NSImage *imageFrom(NSBitmapImageRep *rep) {
    auto image=[[NSImage alloc] initWithSize:NSMakeSize(rep.pixelsWide,rep.pixelsHigh)];
    image.cacheMode=NSImageCacheNever; // Never allocate a cache at magnified dimensions.
    [image addRepresentation:rep];
    return image;
}
NSBitmapImageRep *preview(NSString *path,const ABPixels &pixels) {
    NSData *bytes=[NSData dataWithContentsOfFile:path];
    auto rep=bytes.length ? [[NSBitmapImageRep alloc] initWithData:bytes] : nil;
    if (!rep)
        throw std::runtime_error("Cannot read preview "+std::string(path.lastPathComponent.UTF8String));
    if (size_t(rep.pixelsWide)!=pixels.width || size_t(rep.pixelsHigh)!=pixels.height)
        throw std::runtime_error("PNG dimensions do not match the RGB64 master.");
    if (!rep.bitmapData) throw std::runtime_error("Cannot decode preview pixels.");
    return rep;
}
NSBitmapImageRep *difference(const ABPixels &pixels) {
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
    return [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep;
}
std::filesystem::path master(NSString *png) {
    return [png.stringByDeletingPathExtension stringByAppendingPathExtension:@"npy"].fileSystemRepresentation;
}

NSBitmapImageRep *mapped(const ABPixels &image,bool right,ABDisplay display,NSPoint &peak,
                         const std::atomic_bool &cancel) {
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
        pixelsWide:image.width pixelsHigh:image.height bitsPerSample:8 samplesPerPixel:3
        hasAlpha:NO isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:24];
    if (!rep.bitmapData) throw std::runtime_error("Cannot allocate the raw display image.");
    double brightest=-INFINITY;
    for (size_t y=0;y<image.height;++y) {
        if (cancel.load(std::memory_order_relaxed)) return nil;
        auto dst=rep.bitmapData+y*rep.bytesPerRow;
        for (size_t x=0;x<image.width;++x) {
            const auto pixel=right?image.b(x,y):image.a(x,y);
            const auto intensity=luminance(pixel);
            if (intensity>brightest) {
                brightest=intensity;
                peak=NSMakePoint(x,y);
            }
            const auto color=displayRGB(pixel,display);
            for (auto channel:color) *dst++=channel;
        }
    }
    return [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep;
}
}

@implementation ABCanvasContent
@end

@implementation ABCanvas {
    ABCanvasContent *_data;
    NSImage *_a, *_b, *_delta;
    studio::ABViewTransform _view;
    CGFloat _split;
    BOOL _dragging, _panning, _blinking;
    NSPoint _last, _reticle;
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

+ (ABCanvasContent *)prepareA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error {
    try {
        if (!aPNG.length || !bPNG.length) throw std::runtime_error("Missing preview path.");
        auto data=[ABCanvasContent new];
        data->pixels=std::make_shared<ABPixels>(ABPixels::load(master(aPNG),master(bPNG)));
        data->a=preview(aPNG,*data->pixels);
        if (![aPNG isEqualToString:bPNG]) {
            data->b=preview(bPNG,*data->pixels);
            data->delta=difference(*data->pixels);
        }
        return data;
    } catch (const std::exception &e) {
        if (error) *error=[NSString stringWithUTF8String:e.what()] ?: @"Cannot load comparison.";
        return nil;
    }
}

+ (ABCanvasContent *)rawA:(NSString *)aNPY b:(NSString *)bNPY reuse:(ABCanvasContent *)source
                  display:(ABDisplay)settings cancel:(const std::atomic_bool &)cancel {
    auto data=[ABCanvasContent new];
    data->pixels=source?source->pixels:std::make_shared<ABPixels>(
        ABPixels::load(aNPY.fileSystemRepresentation,bNPY.fileSystemRepresentation));
    data->rawLabel=[NSString stringWithFormat:@"RGB64    ·    %+.2f EV",settings.ev];
    data->a=mapped(*data->pixels,false,settings,data->peakA,cancel);
    if (!data->a) return nil;
    if (![aNPY isEqual:bNPY]) {
        data->b=mapped(*data->pixels,true,settings,data->peakB,cancel);
        if (!data->b) return nil;
        data->delta=source?source->delta:difference(*data->pixels);
    }
    return data;
}
- (ABCanvasContent *)content { return _data; }
- (void)focusPeak:(BOOL)second {
    if (!_data || !_data->rawLabel || (second && !_b)) return;
    const auto point=second?_data->peakB:_data->peakA;
    _view.zoomAt(8,_view.middle());
    _view.focus({point.x+.5,point.y+.5});
    [self zoomUpdated];
    const auto pixel=second?_data->pixels->b(point.x,point.y):_data->pixels->a(point.x,point.y);
    if (_readout) _readout([NSString stringWithFormat:@"%@ peak Y  %.7g   (%.0f, %.0f)    RGB  %.6g  %.6g  %.6g",
                            second?@"B":@"A",luminance(pixel),point.x,point.y,pixel[0],pixel[1],pixel[2]]);
}
- (void)present:(ABCanvasContent *)content {
    _captionA=_captionB=nil;
    _data=content;
    _a=content ? imageFrom(content->a) : nil;
    _b=content && content->b ? imageFrom(content->b) : nil;
    _delta=content && content->delta ? imageFrom(content->delta) : nil;
    _blinking=_dragging=_panning=NO;
    if (_data) {
        // Receiving B for a frame already being inspected must not reset A's view.
        _view.image(_data->pixels->width,_data->pixels->height);
        [self summary];
    } else {
        _view.image(0,0);
        _split=.5;
        if (_readout) _readout(@"");
    }
    [self.window invalidateCursorRectsForView:self];
    [self layoutImage];
}

- (void)clear { [self present:nil]; }
- (BOOL)loadA:(NSString *)aPNG b:(NSString *)bPNG error:(NSString **)error {
    auto data=[ABCanvas prepareA:aPNG b:bPNG error:error];
    [self present:data];
    return data!=nil;
}
- (const studio::ABPixels *)comparison { return _b ? _data->pixels.get() : nullptr; }
- (void)setMode:(NSInteger)value {
    _mode=value;
    _blinking=_dragging=_panning=NO;
    [self summary];
    [self layoutImage];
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
    [self.window invalidateCursorRectsForView:self];
    self.needsDisplay=YES;
}

- (NSRect)viewport {
    return NSMakeRect(0,strip,NSWidth(self.bounds),std::max(0.,NSHeight(self.bounds)-2*strip));
}
- (NSRect)imageRect {
    if (!_view.ready()) return NSZeroRect;
    const auto r=_view.frame();
    return NSMakeRect(r.x,r.y+strip,r.width,r.height);
}
- (void)zoomUpdated {
    _reticle=NSZeroPoint;
    if (_zoomChanged) {
        const double percent=100*_view.scale();
        _zoomChanged(!_a ? @"—" : [NSString stringWithFormat:percent<100?@"%.1f%%":@"%.0f%%",percent]);
    }
    self.needsDisplay=YES;
}
- (void)layoutImage {
    const auto viewport=self.viewport;
    _view.resize(NSWidth(viewport),NSHeight(viewport),_mode==4 && _b);
    [self zoomUpdated];
}
- (void)setFrameSize:(NSSize)newSize {
    [super setFrameSize:newSize];
    [self layoutImage];
}
- (void)fitImage { _view.fit(); [self zoomUpdated]; [self summary]; }
- (void)actualPixels { _view.zoomAt(1,_view.middle()); [self zoomUpdated]; [self summary]; }
- (void)zoomIn { _view.zoomAt(_view.scale()*2,_view.middle()); [self zoomUpdated]; [self summary]; }
- (void)zoomOut { _view.zoomAt(_view.scale()/2,_view.middle()); [self zoomUpdated]; [self summary]; }

- (NSRect)readoutRect:(NSUInteger)index {
    const auto width=NSWidth(self.bounds)/3;
    return NSMakeRect(index*width,NSMaxY(self.bounds)-strip,width,strip);
}
- (void)resetCursorRects {
    [super resetCursorRects];
    if (_a) for (NSUInteger i=0;i<_points.count;++i)
        [self addCursorRect:[self readoutRect:i] cursor:NSCursor.pointingHandCursor];
}
- (void)drawMarks:(NSRect)r visible:(NSRect)visible {
    const auto &pixels=*_data->pixels;
    const auto size=pixels.patchSize();
    const auto scale=_view.scale();
    for (NSUInteger i=0;i<_points.count;++i) {
        size_t x=_points[i][0].unsignedIntegerValue,y=_points[i][1].unsignedIntegerValue;
        if (x>=pixels.width || y>=pixels.height) continue;
        NSRect region=NSMakeRect(NSMinX(r)+(double(x)-size/2)*scale,NSMinY(r)+(double(y)-size/2)*scale,
                                 size*scale,size*scale);
        region=NSIntersectionRect(region,r);
        for (int pane=0;pane<(_view.rightX()>0?2:1);++pane) {
            if (!NSIntersectsRect(region,visible)) break;
            const CGFloat offset=pane*_view.rightX();
            [NSGraphicsContext saveGraphicsState];
            NSRectClip(NSOffsetRect(visible,offset,0));
            const auto displayed=NSOffsetRect(region,offset,0);
            [NSColor.blackColor set]; NSFrameRectWithWidth(NSInsetRect(displayed,-1,-1),1);
            [NSColor.whiteColor set]; NSFrameRectWithWidth(displayed,1);
            const auto part=NSIntersectionRect(visible,region);
            CGFloat cx=NSMaxX(part)+18<=NSMaxX(visible) ? NSMaxX(part)+9 : NSMinX(part)-9;
            CGFloat cy=NSMinY(part)-18>=NSMinY(visible) ? NSMinY(part)-9 : NSMaxY(part)+9;
            cx=offset+std::max(NSMinX(visible)+8,std::min(cx,NSMaxX(visible)-8));
            cy=std::max(NSMinY(visible)+8,std::min(cy,NSMaxY(visible)-8));
            [[NSColor colorWithWhite:.05 alpha:.92] setFill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx-8,cy-8,16,16)] fill];
            caption([NSString stringWithFormat:@"%lu",i+1],cx,cy,NSColor.whiteColor,.5);
            [NSGraphicsContext restoreGraphicsState];
        }
        // Measurements remain accessible even when their region is outside the view.
        double mean=luminance(_b ? pixels.meanDelta(x,y) : pixels.meanA(x,y));
        auto text=[NSString stringWithFormat:@"%lu   (%zu, %zu)   %@ %+.4g",i+1,x,y,_b?@"ΔY":@"Y",mean];
        const auto label=[self readoutRect:i];
        caption(text,NSMidX(label),NSMidY(label),!_b || !mean ? NSColor.whiteColor : color(mean<0?negative:positive),.5);
    }
}
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [color({21,24,30}) setFill]; NSRectFill(NSIntersectionRect(dirty,self.bounds));
    const auto soft=color({182,193,208});
    if (!_a) {
        caption(@"Waiting for a render",NSMidX(self.bounds),NSMidY(self.bounds),soft,.5);
        return;
    }
    const auto r=self.imageRect;
    auto pane=self.viewport;
    pane.size.width=_view.paneWidth();
    const auto visible=NSIntersectionRect(r,pane);
    if (NSIsEmptyRect(visible)) return;
    NSInteger mode=!_b ? 1 : (_blinking && _mode!=4) ? (_mode==2 ? 1 : 2) : _mode;
    CGFloat cut=std::clamp(round(NSMinX(visible)+NSWidth(visible)*_split),NSMinX(visible),NSMaxX(visible));
    auto draw=[&](NSImage *image,NSRect clip,CGFloat offset=0) {
        if (NSIsEmptyRect(clip)) return;
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext.imageInterpolation=_view.scale()<1 ? NSImageInterpolationHigh : NSImageInterpolationNone;
        NSRectClip(NSOffsetRect(clip,offset,0));
        // NSImage's source coordinates are bottom-up, irrespective of this flipped view.
        const auto scale=_view.scale();
        const NSRect source=NSMakeRect((NSMinX(visible)-NSMinX(r))/scale,(NSMaxY(r)-NSMaxY(visible))/scale,
                                      NSWidth(visible)/scale,NSHeight(visible)/scale);
        [image drawInRect:NSOffsetRect(visible,offset,0) fromRect:source operation:NSCompositingOperationSourceOver
                 fraction:1 respectFlipped:YES hints:nil];
        [NSGraphicsContext restoreGraphicsState];
    };
    const CGFloat left=14,mid=NSMidX(self.bounds),right=NSMaxX(self.bounds)-14,top=strip*.5;
    NSString *a=_captionA ?: @"A", *b=_captionB ?: @"B";
    if (mode==4) {
        draw(_blinking ? _b : _a,visible);
        draw(_blinking ? _a : _b,visible,_view.rightX());
        caption(_blinking ? b : a,NSMidX(pane),top,NSColor.whiteColor,.5);
        caption(_blinking ? a : b,_view.rightX()+NSMidX(pane),top,NSColor.whiteColor,.5);
    } else if (mode==0) {
        draw(_a,NSMakeRect(NSMinX(visible),NSMinY(visible),cut-NSMinX(visible),NSHeight(visible)));
        draw(_b,NSMakeRect(cut,NSMinY(visible),NSMaxX(visible)-cut,NSHeight(visible)));
        [NSColor.blackColor setFill]; NSRectFill(NSMakeRect(cut-1,NSMinY(visible),2,NSHeight(visible)));
        [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(cut,NSMinY(visible),1,NSHeight(visible)));
        caption(a,left,top,NSColor.whiteColor);
        caption(@"Drag to wipe",mid,top,soft,.5);
        caption(b,right,top,NSColor.whiteColor,1);
    } else if (mode==3) {
        draw(_delta,visible);
        caption([NSString stringWithFormat:@"≤ −%.2f    Darker",limit],left,top,color(negative));
        caption(@"Linear ΔY    B − A    Gray = 0",mid,top,soft,.5);
        caption([NSString stringWithFormat:@"Brighter    ≥ +%.2f",limit],right,top,color(positive),1);
    } else {
        draw(mode==1 ? _a : _b,visible);
        caption(mode==1 ? a : b,left,top,NSColor.whiteColor);
        caption(_data->rawLabel ?: @"Display PNG",right,top,soft,1);
    }
    if (_points.count) [self drawMarks:r visible:visible];
    else {
        auto n=_data->pixels->patchSize();
        caption([NSString stringWithFormat:@"Shift-click to mark up to three %zu × %zu patches",n,n],
                mid,NSMaxY(self.bounds)-strip/2,soft,.5);
    }
    if (mode==4 && _reticle.y>=strip && NSIntersectsRect(dirty,reticleRect(_reticle))) {
        [NSGraphicsContext saveGraphicsState];
        NSRectClip(NSOffsetRect(visible,_reticle.x>=_view.rightX() ? _view.rightX() : 0,0));
        // Leave the exact counterpart visible through the unfilled center.
        auto ring=[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(reticleRect(_reticle),3,3)];
        [[NSColor colorWithWhite:0 alpha:.7] setStroke]; ring.lineWidth=2.5; [ring stroke];
        [[NSColor colorWithWhite:1 alpha:.95] setStroke]; ring.lineWidth=1; [ring stroke];
        [NSGraphicsContext restoreGraphicsState];
    }
}

- (void)summary {
    if (!_readout || !_a) return;
    const auto &pixels=*_data->pixels;
    NSString *warning=pixels.blackA && pixels.blackB ? @"All black" :
                      pixels.blackA ? @"A is black" : pixels.blackB ? @"B is black" : @"";
    NSString *stats=!_b ? @"A only" : pixels.identical ? @"Identical    Δ = 0" :
        [NSString stringWithFormat:@"RMSE %.5g    Max |Δ| %.5g",pixels.rmse,pixels.maxAbs];
    _readout([NSString stringWithFormat:@"%zu × %zu    Linear RGB64    %@    %@",pixels.width,pixels.height,stats,warning]);
}
- (BOOL)pixelForEvent:(NSEvent *)event x:(size_t &)x y:(size_t &)y {
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    return _view.pixel(_view.inPane({p.x,p.y-strip}),x,y);
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_tracking) [self removeTrackingArea:_tracking];
    _tracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited |
        NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}
- (void)hideReticle {
    if (_reticle.y>=strip) [self setNeedsDisplayInRect:reticleRect(_reticle)];
    _reticle=NSZeroPoint;
}
- (void)mouseExited:(NSEvent *)event { [self hideReticle]; [self summary]; }
- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseMoved:(NSEvent *)event {
    [self hideReticle];
    if (!_a) return;
    size_t x,y;
    if (![self pixelForEvent:event x:x y:y]) { [self summary]; return; }
    if (_view.rightX()>0) {
        _reticle=[self convertPoint:event.locationInWindow fromView:nil];
        _reticle.x+=_reticle.x>=_view.rightX() ? -_view.rightX() : _view.rightX();
        [self setNeedsDisplayInRect:reticleRect(_reticle)];
    }
    if (!_readout) return;
    const auto &pixels=*_data->pixels;
    auto a=pixels.a(x,y), b=pixels.b(x,y), d=pixels.delta(x,y);
    NSString *left=[NSString stringWithFormat:@"(%zu, %zu)  A  %.4g %.4g %.4g",x,y,a[0],a[1],a[2]];
    _readout(!_b ? left : [left stringByAppendingFormat:@"   B  %.4g %.4g %.4g   Δ  %+.3g %+.3g %+.3g",
                           b[0],b[1],b[2],d[0],d[1],d[2]]);
}
- (void)zoomBy:(double)factor event:(NSEvent *)event {
    if (!_a) return;
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    if (!NSMouseInRect(p,self.viewport,YES)) return;
    auto anchor=_view.inPane({p.x,p.y-strip});
    if (anchor.x>=_view.paneWidth()) return;
    [self.window makeFirstResponder:self];
    _view.zoomAt(_view.scale()*factor,anchor);
    [self zoomUpdated];
    [self mouseMoved:event];
}
- (void)scrollWheel:(NSEvent *)event {
    double steps=event.scrollingDeltaY/(event.hasPreciseScrollingDeltas?160.:5.);
    [self zoomBy:std::exp2(std::clamp(steps,-2.,2.)) event:event];
}
- (void)magnifyWithEvent:(NSEvent *)event { [self zoomBy:1+event.magnification event:event]; }
- (void)mouseDown:(NSEvent *)event {
    if (!_a || ![self.window makeFirstResponder:self]) return;
    _dragging=_panning=NO;
    _last=[self convertPoint:event.locationInWindow fromView:nil];
    const auto &pixels=*_data->pixels;
    for (NSUInteger i=0;i<_points.count;++i) {
        if (!NSMouseInRect(_last,[self readoutRect:i],YES)) continue;
        // Center on the measured area, whose center is between pixels for a 54-wide box.
        const double offset=(pixels.patchSize()%2)*.5;
        _view.focus({[_points[i][0] doubleValue]+offset,[_points[i][1] doubleValue]+offset});
        [self zoomUpdated];
        [self summary];
        return;
    }
    size_t x,y;
    if (![self pixelForEvent:event x:x y:y]) return;
    if (event.modifierFlags & NSEventModifierFlagShift) {
        NSMutableArray *marks=_points.mutableCopy;
        NSUInteger i=0;
        const auto size=pixels.patchSize();
        auto inside=[size](double delta){ return delta>=-double(size/2) && delta<double(size-size/2); };
        for (NSArray<NSNumber *> *point in _points) {
            if (inside(x-point[0].doubleValue) && inside(y-point[1].doubleValue)) break;
            ++i;
        }
        if (i<_points.count) [marks removeObjectAtIndex:i];
        else if (_points.count<3) [marks addObject:@[@(x),@(y)]];
        else { NSBeep(); return; }
        self.points=marks;
        if (_pointsChanged) _pointsChanged(_points);
    } else if ((event.modifierFlags & NSEventModifierFlagOption) || _mode!=0 || !_b) {
        _panning=YES;
    } else {
        _dragging=YES;
        [self mouseDragged:event];
    }
}
- (void)mouseDragged:(NSEvent *)event {
    if (!_dragging && !_panning) return;
    const auto visible=NSIntersectionRect(self.imageRect,self.viewport);
    if (NSIsEmptyRect(visible)) return;
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    if (_panning) {
        _view.pan(p.x-_last.x,p.y-_last.y);
        _last=p;
    } else _split=std::clamp((p.x-NSMinX(visible))/NSWidth(visible),0.,1.);
    [self mouseMoved:event];
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)event { _dragging=_panning=NO; }
- (void)keyDown:(NSEvent *)event {
    NSString *key=event.charactersIgnoringModifiers;
    if (_b && [key isEqualToString:@" "]) {
        _blinking=YES;
        self.needsDisplay=YES;
    } else if ([key isEqualToString:@"+"] || [key isEqualToString:@"="]) [self zoomIn];
    else if ([key isEqualToString:@"-"]) [self zoomOut];
    else if ([key isEqualToString:@"0"]) [self fitImage];
    else if ([key isEqualToString:@"1"]) [self actualPixels];
    else [super keyDown:event];
}
- (void)keyUp:(NSEvent *)event {
    if (_blinking && [event.charactersIgnoringModifiers isEqualToString:@" "]) {
        _blinking=NO;
        self.needsDisplay=YES;
    } else [super keyUp:event];
}
- (BOOL)resignFirstResponder {
    _blinking=_dragging=_panning=NO;
    [self hideReticle];
    self.needsDisplay=YES;
    return [super resignFirstResponder];
}
@end
