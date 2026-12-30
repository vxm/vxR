#import "SweepCanvas.h"
#import "StudioIO.h"
#include "SweepView.h"
#include "PixelIO.h"
#include <charconv>
#include <iomanip>
#include <sstream>

using namespace studio;
namespace fs=std::filesystem;

@implementation SweepFrame
- (instancetype)initWithFolder:(const fs::path &)folder leg:(const char *)leg {
    if (!(self=[super init])) return nil;
    pixels=std::make_unique<SweepPixels>(folder/(std::string(leg)+".npy"));
    auto path=ns((folder/(std::string(leg)+".png")).string());
    auto data=[NSData dataWithContentsOfFile:path];
    bitmap=data?[[NSBitmapImageRep alloc] initWithData:data]:nil;
    if (!bitmap || !bitmap.bitmapData || size_t(bitmap.pixelsWide)!=pixels->width() ||
        size_t(bitmap.pixelsHigh)!=pixels->height())
        throw std::runtime_error("Display image does not match the RGB64 master.");
    return self;
}
@end

namespace {
NSColor *ink(unsigned hex) {
    return [NSColor colorWithSRGBRed:((hex>>16)&255)/255. green:((hex>>8)&255)/255. blue:(hex&255)/255. alpha:1];
}
NSRect rect(SweepView::Rect r) { return NSMakeRect(r.x,r.y,r.width,r.height); }
void fill(NSRect r,unsigned color) { [ink(color) setFill]; NSRectFill(r); }
void label(NSString *s,CGFloat x,CGFloat y,unsigned color,CGFloat size=11,double align=0,BOOL bold=NO) {
    auto attrs=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:size
        weight:bold?NSFontWeightSemibold:NSFontWeightRegular],NSForegroundColorAttributeName:ink(color)};
    auto sz=[s sizeWithAttributes:attrs];
    [s drawAtPoint:NSMakePoint(x-align*sz.width,y-sz.height*.5) withAttributes:attrs];
}
NSString *value(double n) {
    char buf[64];
    auto v=std::to_chars(buf,buf+sizeof buf,n);
    return ns(std::string(buf,v.ptr));
}
struct Tile {
    SweepFrame *frame=nil;
    NSImage *image=nil;
    NSString *name=nil,*status=@"Waiting";
    double roughness=0;
    ABRGB sample{};
};
}

@implementation SweepCanvas {
    NSArray<NSDictionary *> *_jobs;
    std::vector<Tile> _tiles;
    SweepView _view;
    size_t _w,_h,_x,_y,_selected;
    BOOL _patch,_pinned,_tracking,_dragging;
    SweepView::Point _start,_last;
    NSTrackingArea *_area;
    NSString *_error;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)clear {
    _tiles.clear();
    _jobs=nil;
    _view=SweepView{};
}
- (void)configure:(NSArray<NSDictionary *> *)jobs {
    _jobs=jobs;
    _w=[jobs.firstObject[@"uhd"] boolValue]?3840:640;
    _h=_w*9/16;
    _tiles.clear();
    _tiles.resize(jobs.count+1);
    for (size_t i=0;i<_tiles.size();++i) {
        auto &tile=_tiles[i];
        tile.name=i?[NSString stringWithFormat:@"B%02zu",i]:@"A";
        tile.roughness=i?[jobs[i-1][@"roughness"] doubleValue]:[jobs[0][@"baseline"] doubleValue];
    }
    _x=_w/2; _y=_h/2; _selected=1;
    _pinned=_tracking=_dragging=NO;
    _error=nil;
    _view.image(_w,_h);
    _view.resize(self.bounds.size.width,self.bounds.size.height,_tiles.size());
    [self fit];
}
- (void)status:(NSString *)message at:(NSUInteger)index {
    auto &tile=_tiles.at(index);
    if (tile.frame || [tile.status isEqual:message]) return;
    tile.status=message;
    self.needsDisplay=YES;
}
- (void)install:(SweepFrame *)frame at:(NSUInteger)index {
    auto &tile=_tiles.at(index);
    if (tile.frame) return;
    tile.frame=frame;
    tile.image=[[NSImage alloc] initWithSize:NSMakeSize(_w,_h)];
    tile.image.cacheMode=NSImageCacheNever;
    [tile.image addRepresentation:frame->bitmap];
    [self measure];
}
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    if (_tiles.empty()) return;
    _view.resize(size.width,size.height,_tiles.size());
    [self changed];
}
- (NSString *)sampleSize {
    const size_t n=_patch?(_w==3840?54:9):1;
    auto area=pixelio::bounds(_w,_h,n,_x,_y);
    return [NSString stringWithFormat:@"%zu × %zu",area.x1-area.x0+1,area.y1-area.y0+1];
}
- (void)changed {
    self.needsDisplay=YES;
    if (!_update || !_view.ready()) return;
    NSString *kind=_patch?[[self sampleSize] stringByAppendingString:@" mean"]:@"Pixel";
    NSString *probe=[NSString stringWithFormat:@"%@   (%zu, %zu)   ·   %@   ·   Linear RGB64",
        _pinned?@"Pinned":@"Probe",_x,_y,kind];
    NSString *zoom=[NSString stringWithFormat:@"%.1f%%",100*_view.scale()];
    bool complete=!_error && std::all_of(_tiles.begin(),_tiles.end(),[](const Tile &tile){return tile.frame!=nil;});
    _update(_error ?: probe,zoom,_selected && _tiles[_selected].frame,complete);
}
- (void)measure {
    _error=nil;
    try {
        for (auto &tile:_tiles) if (tile.frame) {
            auto &p=*tile.frame->pixels;
            tile.sample=_patch?p.mean(_x,_y):p.pixel(_x,_y);
        }
    } catch (const std::exception &e) { _error=ns(e.what()); }
    [self changed];
}
- (void)patch:(BOOL)enabled { _patch=enabled; [self measure]; }
- (void)unpin { _pinned=NO; [self changed]; }
- (void)fit { _view.fit(); [self changed]; }
- (void)actual {
    _view.zoom(1);
    _view.focus({_x+.5,_y+.5});
    [self changed];
}
- (void)zoom:(double)factor { _view.zoom(_view.scale()*factor); [self changed]; }
- (void)reviewSelected {
    if (_selected && _tiles[_selected].frame && _review) _review(_jobs[_selected-1]);
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_area) [self removeTrackingArea:_area];
    _area=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved|
        NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:_area];
}
- (SweepView::Point)point:(NSEvent *)event {
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    return {p.x,p.y};
}
- (void)mouseMoved:(NSEvent *)event {
    size_t i,x,y;
    if (!_pinned && _view.pixel([self point:event],i,x,y) && (x!=_x || y!=_y)) {
        _x=x; _y=y; [self measure];
    }
}
- (void)mouseDown:(NSEvent *)event {
    [self.window makeFirstResponder:self];
    _start=_last=[self point:event];
    int hit=_view.hit(_start);
    if (hit<0) return;
    _selected=hit;
    [self changed];
    if (event.clickCount==2) { [self reviewSelected]; return; }
    size_t i,x,y;
    _tracking=_view.pixel(_start,i,x,y);
    _dragging=NO;
}
- (void)mouseDragged:(NSEvent *)event {
    if (!_tracking) return;
    auto p=[self point:event];
    if (!_dragging && std::hypot(p.x-_start.x,p.y-_start.y)<3) return;
    _dragging=YES;
    _view.pan(p.x-_last.x,p.y-_last.y);
    _last=p;
    [self changed];
}
- (void)mouseUp:(NSEvent *)event {
    size_t i,x,y;
    if (_tracking && !_dragging && _view.pixel([self point:event],i,x,y)) {
        _pinned=YES;
        _x=x; _y=y;
        [self measure];
    }
    _tracking=_dragging=NO;
}
- (void)scrollWheel:(NSEvent *)event {
    double steps=event.scrollingDeltaY/(event.hasPreciseScrollingDeltas?160.:5.);
    _view.zoomAt(_view.scale()*std::exp2(std::clamp(steps,-2.,2.)),[self point:event]);
    [self changed];
    [self mouseMoved:event];
}
- (void)magnifyWithEvent:(NSEvent *)event {
    _view.zoomAt(_view.scale()*(1+event.magnification),[self point:event]);
    [self changed];
    [self mouseMoved:event];
}
- (void)keyDown:(NSEvent *)event {
    auto key=event.charactersIgnoringModifiers;
    if ([key isEqual:@"0"]) [self fit];
    else if ([key isEqual:@"1"]) [self actual];
    else if ([key isEqual:@"-"]) [self zoom:.5];
    else if ([key isEqual:@"+"] || [key isEqual:@"="]) [self zoom:2];
    else if (event.keyCode==53) [self unpin];
    else [super keyDown:event];
}

- (NSRect)source {
    auto f=rect(_view.frame(0));
    auto v=NSIntersectionRect(f,rect(_view.pane(0)));
    double k=_view.scale();
    return NSMakeRect((NSMinX(v)-NSMinX(f))/k,(NSMinY(v)-NSMinY(f))/k,v.size.width/k,v.size.height/k);
}
- (void)drawGrid:(const SweepView &)grid exporting:(BOOL)exporting {
    const auto crop=[self source];
    if (NSIsEmptyRect(crop)) return;
    const auto source=NSMakeRect(crop.origin.x,_h-NSMaxY(crop),crop.size.width,crop.size.height);
    constexpr unsigned mint=0x75dec4,white=0xf2f5fa,muted=0xbac5d4,amber=0xffbf83;
    for (size_t i=0;i<_tiles.size();++i) {
        const auto &tile=_tiles[i];
        NSRect outer=rect(grid.tile(i)),pane=rect(grid.pane(i));
        auto left=NSMinX(outer)+10,right=NSMaxX(outer)-10,top=NSMinY(outer)+13;
        auto accent=i?amber:mint;
        fill(outer,0x222a35);
        fill(pane,0x11151b);
        label(tile.name,left,top,accent,12,0,YES);
        label([NSString stringWithFormat:@"Roughness  %@",value(tile.roughness)],right,top,white,12,1,YES);
        if (tile.image) {
            const double scale=std::min(pane.size.width/crop.size.width,pane.size.height/crop.size.height);
            const double w=scale*crop.size.width,h=scale*crop.size.height;
            NSRect dest=NSMakeRect(NSMidX(pane)-w/2,NSMidY(pane)-h/2,w,h);
            [NSGraphicsContext saveGraphicsState];
            NSRectClip(dest);
            NSGraphicsContext.currentContext.imageInterpolation=scale<1 || exporting?NSImageInterpolationHigh:NSImageInterpolationNone;
            [tile.image drawInRect:dest fromRect:source operation:NSCompositingOperationCopy fraction:1
                       respectFlipped:YES hints:nil];
            if (!exporting || _pinned) {
                double n=_patch?tile.frame->pixels->patchSize():1;
                double x=dest.origin.x+(_x-std::floor(n/2)-crop.origin.x)*scale;
                double y=dest.origin.y+(_y-std::floor(n/2)-crop.origin.y)*scale;
                double edge=std::max(n*scale,7.);
                auto box=NSMakeRect(x+(n*scale-edge)/2,y+(n*scale-edge)/2,edge,edge);
                [ink(0x161c25) set]; NSFrameRectWithWidth(NSInsetRect(box,-1,-1),2);
                [ink(_pinned?mint:white) set]; NSFrameRectWithWidth(box,1);
            }
            [NSGraphicsContext restoreGraphicsState];
            if (_error) continue;
            auto rgb=tile.sample;
            const double y=luminance(rgb),delta=y-luminance(_tiles[0].sample);
            CGFloat row=NSMaxY(pane)+12;
            label([NSString stringWithFormat:@"RGB    %.5g    %.5g    %.5g",rgb[0],rgb[1],rgb[2]],left,row,white);
            label([NSString stringWithFormat:@"Y   %.5g",y],left,row+17,muted);
            if (i) {
                label([NSString stringWithFormat:@"ΔY  %+.4g",delta],NSMidX(outer)-4,row+17,delta>=0?amber:0x86cfee,11,.5);
                label([NSString stringWithFormat:@"RMSE  %.4g",tile.frame->rmse],right,row+17,muted,10,1);
            } else label(@"Pinned baseline",right,row+17,mint,11,1,YES);
        } else label(tile.status,NSMidX(pane),NSMidY(pane),muted,12,.5);
        if (!exporting && i==_selected) {
            [ink(accent) set];
            NSFrameRectWithWidth(outer,1);
        }
    }
}
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    fill(dirty,0x181d25);
    if (_view.ready()) [self drawGrid:_view exporting:NO];
}

// Export the same source rectangle for every tile. Rasterize the layout at
// UHD from the full-resolution display files, independent of screen density.
- (fs::path)saveSheet {
    [self measure];
    if (_error || !_view.ready() || std::any_of(_tiles.begin(),_tiles.end(),[](const Tile &t){return !t.frame;}))
        throw std::runtime_error("Wait for all RGB64 masters to pass verification.");
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:3840 pixelsHigh:2160
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    if (!rep) throw std::runtime_error("Cannot allocate export bitmap.");
    rep=[rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace];
    auto context=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    if (!context) throw std::runtime_error("Cannot create sheet graphics context.");
    [NSGraphicsContext saveGraphicsState];
    auto cg=context.CGContext;
    CGContextTranslateCTM(cg,0,2160);
    CGContextScaleCTM(cg,3840./1440.,-2160./810.);
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES];
    fill(NSMakeRect(0,0,1440,810),0x181d25);
    NSDictionary *first=_jobs.firstObject;
    label(@"vxR   /   Roughness sweep",24,32,0x75dec4,20,0,YES);
    label([NSString stringWithFormat:@"%@    ·    %@",first[@"scene"],first[@"shader"]],1416,32,0xf2f5fa,16,1,YES);
    label([NSString stringWithFormat:@"%zu × %zu   /   16 spp   /   Seed 271828   /   %@",_w,_h,
           [first[@"local"] boolValue]?@"Local copy":@"Shared shader"],24,61,0xbac5d4,12);
    NSUInteger n=_patch?_tiles[0].frame->pixels->patchSize():1;
    label([NSString stringWithFormat:@"Linear RGB64    ·    (%zu, %zu)    ·    %@",_x,_y,[self sampleSize]],1416,61,0xf2f5fa,12,1);
    SweepView grid;
    grid.resize(1392,680,_tiles.size());
    CGContextTranslateCTM(cg,24,82);
    [self drawGrid:grid exporting:YES];
    label(@"Y   Linear luminance      /      ΔY   Change from A      /      RMSE   Full-frame RGB difference from A",0,23+680,0xbac5d4,12);
    label([NSString stringWithFormat:@"%zu variants",_tiles.size()-1],1392,23+680,0x75dec4,12,1,YES);
    [NSGraphicsContext restoreGraphicsState];
    auto png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!png) throw std::runtime_error("Cannot encode contact sheet.");
    auto folder=root()/"images/editor/sweeps"/str(first[@"sweep"])/str(NSUUID.UUID.UUIDString);
    fs::create_directories(folder);
    std::ostringstream csv;
    csv<<std::setprecision(17)<<"tile,roughness,x,y,patch,linear_R,linear_G,linear_B,Y,deltaY,frame_RGB64_RMSE,trial_id\n";
    for (size_t i=0;i<_tiles.size();++i) {
        const auto &t=_tiles[i];
        auto rgb=t.sample;
        double y=luminance(rgb);
        csv<<str(t.name)<<','<<t.roughness<<','<<_x<<','<<_y<<','<<n<<','<<rgb[0]<<','<<rgb[1]<<','<<rgb[2]
           <<','<<y<<','<<y-luminance(_tiles[0].sample)<<','<<t.frame->rmse<<','<<str(_jobs[i?i-1:0][@"id"])<<'\n';
    }
    writeFile(folder/"measurements.csv",csv.str());
    NSError *error=nil;
    if (![png writeToFile:ns((folder/"sheet.png").string()) options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    return folder;
}
@end
