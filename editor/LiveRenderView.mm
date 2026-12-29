#import "LiveRenderView.h"
#include "LiveFrame.h"
#include <algorithm>
#include <cstring>

namespace {
// Expand early interleaved samples just for display. Empty blocks outside
// the first pass stay transparent. Statistics always come from the film.
NSImage *thumbnail(studio::LiveFrame &frame) {
    const auto w=frame.previewWidth,h=frame.previewHeight;
    auto bytes=frame.rgba.data();
    auto at=[=](unsigned x,unsigned y) { return bytes+4*(y*w+x); };
    if (frame.completedPixels<std::uint64_t(w)*h) {
        for (unsigned step=2;step<=32;step*=2) {
            bool missing=false;
            for (unsigned y=0;y<h;y+=step) for (unsigned x=0;x<w;x+=step) {
                // Each pass starts in the top left corner of its cell.
                auto sample=at(x,y);
                if (!sample[3]) { missing=true; continue; }
                for (auto j=y;j<std::min(y+step,h);++j)
                    for (auto i=x;i<std::min(x+step,w);++i)
                        if (!at(i,j)[3]) std::memcpy(at(i,j),sample,4);
            }
            if (!missing) break;
        }
    }
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:w pixelsHigh:h
         bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace
         bytesPerRow:w*4 bitsPerPixel:32];
    if (!rep.bitmapData) return nil;
    std::memcpy(rep.bitmapData,bytes,frame.rgba.size());
    auto image=[[NSImage alloc] initWithSize:NSMakeSize(w,h)];
    [image addRepresentation:[rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep];
    return image;
}
}

@implementation LiveRenderView {
    NSImageView *_image;
    NSTextField *_stage,*_values;
    NSProgressIndicator *_bar;
    NSString *_title;
    uint64_t _completed;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    auto w=NSWidth(frame),h=NSHeight(frame);
    self.wantsLayer=YES;
    self.layer.backgroundColor=[NSColor colorWithSRGBRed:.08 green:.095 blue:.12 alpha:1].CGColor;
    auto label=[&](CGFloat y,NSAutoresizingMaskOptions mask) {
        auto field=[NSTextField labelWithString:@""];
        field.frame=NSMakeRect(8,y,w-16,18);
        field.autoresizingMask=NSViewWidthSizable|mask;
        field.textColor=[NSColor colorWithWhite:.9 alpha:1];
        field.alignment=NSTextAlignmentCenter;
        field.font=[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium];
        [self addSubview:field];
        return field;
    };
    _stage=label(h-23,NSViewMinYMargin);
    _stage.textColor=[NSColor colorWithSRGBRed:.47 green:.88 blue:.77 alpha:1];
    _values=label(5,NSViewMaxYMargin);
    _values.toolTip=@"Scene-linear luminance from finished RGB64 pixels before denoising and display mapping. Bright paths may appear late.";
    _bar=[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(10,24,w-20,6)];
    _bar.indeterminate=NO;
    _bar.autoresizingMask=NSViewWidthSizable|NSViewMaxYMargin;
    [self addSubview:_bar];
    _image=[[NSImageView alloc] initWithFrame:NSMakeRect(0,34,w,h-61)];
    _image.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
    _image.imageScaling=NSImageScaleProportionallyUpOrDown;
    [self addSubview:_image];
    return self;
}
- (void)begin:(NSString *)title {
    _title=title;
    _image.image=nil;
    _completed=0;
    _stage.stringValue=[title stringByAppendingString:@"    ·    Preparing scene…"];
    _values.stringValue=@"Waiting for the first pixels";
    _bar.hidden=NO;
    _bar.doubleValue=0;
}
- (void)refresh:(NSString *)path width:(unsigned)width height:(unsigned)height {
    auto frame=studio::LiveFrame::load(path.fileSystemRepresentation,width,height);
    if (!frame || frame->completedPixels<=_completed) return;
    auto image=thumbnail(*frame);
    if (!image) return;
    _image.image=image;
    _completed=frame->completedPixels;
    const auto total=uint64_t(width)*height;
    _bar.doubleValue=100.*_completed/total;
    NSString *state=_completed==total?@"Exporting…":@"Live preview";
    _stage.stringValue=[NSString stringWithFormat:@"%@    ·    %@    ·    %.2f%%    ·    %llu / %llu px",
                        _title,state,_bar.doubleValue,_completed,total];
    _values.stringValue=[NSString stringWithFormat:@"Linear Y    ·    Mean  %.5g    ·    Peak  %.5g    ·    Finished pixels only",
                         frame->meanY,frame->peakY];
}
- (void)showCheckpointState:(NSString *)state {
    _stage.stringValue=[NSString stringWithFormat:@"%@    ·    %@%@",_title,state,
        _completed?[NSString stringWithFormat:@"    ·    %.2f%%",_bar.doubleValue]:@""];
}
- (void)paused {
    [self showCheckpointState:@"Paused"];
    if (!_completed) _values.stringValue=@"Paused before the first preview update";
}
- (void)restoring {
    [self showCheckpointState:@"Restoring…"];
    if (!_completed) _values.stringValue=@"Checking saved pixels and scene files";
}
- (void)finish:(NSString *)png stopped:(BOOL)stopped {
    auto result=png ? [[NSImage alloc] initWithContentsOfFile:png] : nil;
    if (result) _image.image=result;
    _bar.hidden=YES;
    NSString *state=result?@"Saved":stopped?@"Stopped":@"Render failed";
    _stage.stringValue=[NSString stringWithFormat:@"%@    ·    %@%@",_title,state,
        !result && _completed?[NSString stringWithFormat:@" at %.2f%%",_bar.doubleValue]:@""];
    if (!_completed) _values.stringValue=result?@"PNG    ·    EXR    ·    RGB64":@"No preview available";
}
@end
