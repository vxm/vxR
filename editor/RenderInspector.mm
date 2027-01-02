#import "RenderInspector.h"
#import "ABCanvas.h"
#import "StudioIO.h"
#include "RenderLayers.h"

using namespace studio;

@implementation RenderInspector {
    ABCanvas *_canvas;
    NSPopUpButton *_layer;
    NSSegmentedControl *_channel,*_mode;
    NSSlider *_exposure;
    NSTextField *_ev,*_info,*_status,*_zoom;
    NSButton *_peakA,*_peakB;
    NSString *_a,*_b,*_loaded,*_origin;
    ABDisplay _presented;
    dispatch_queue_t _queue;
    std::shared_ptr<std::atomic_bool> _cancel;
}
- (instancetype)init {
    constexpr CGFloat width=1080,height=720;
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,width,height)
          styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|
                    NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:w])) return nil;
    _queue=dispatch_queue_create("studio.raw.display",DISPATCH_QUEUE_SERIAL);
    w.title=@"RGB64 Inspector";
    w.contentMinSize=NSMakeSize(960,474);
    w.delegate=self; w.releasedWhenClosed=NO;
    [w center];
    auto v=w.contentView;
    const auto top=NSViewMinYMargin,right=NSViewMinXMargin,grow=NSViewWidthSizable;
    auto place=[&](NSView *item,CGFloat x,CGFloat y,CGFloat wi,CGFloat h=30) {
        item.frame=NSMakeRect(x,y,wi,h);
        item.autoresizingMask=top;
        [v addSubview:item];
    };
    auto label=[&](NSString *title,CGFloat x,CGFloat y,CGFloat wi) {
        auto l=[NSTextField labelWithString:title];
        l.font=[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium];
        l.lineBreakMode=NSLineBreakByTruncatingMiddle;
        place(l,x,y,wi,19);
        return l;
    };
    auto button=[&](NSString *title,int x,int y,int wi,SEL selector) {
        auto b=[NSButton buttonWithTitle:title target:self action:selector];
        place(b,x,y,wi);
        return b;
    };
    auto segments=[&](NSArray *titles,int x,int y,int wi,SEL action) {
        auto s=[NSSegmentedControl segmentedControlWithLabels:titles trackingMode:NSSegmentSwitchTrackingSelectOne
                                                     target:self action:action];
        s.selectedSegment=0;
        place(s,x,y,wi);
        return s;
    };
    auto title=label(@"RGB64    /    LINEAR",17,686,140);
    title.textColor=[NSColor colorWithSRGBRed:.45 green:.88 blue:.77 alpha:1];
    _layer=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _layer.target=self; _layer.action=@selector(layerChanged:);
    _layer.accessibilityLabel=@"Light path";
    place(_layer,157,681,168);
    _channel=segments(@[@"RGB",@"Y",@"R",@"G",@"B"],339,681,238,@selector(remap:));
    _channel.accessibilityLabel=@"Channel";
    _channel.toolTip=@"Luminance and isolated channels appear in grayscale. Numbers always use linear RGB.";
    _ev=label(@"0.00 EV",594,686,79);
    _exposure=[NSSlider sliderWithValue:0 minValue:-24 maxValue:12 target:self action:@selector(remap:)];
    _exposure.continuous=YES;
    _exposure.accessibilityLabel=@"Display exposure in stops";
    _exposure.toolTip=@"Linked quarter-stop increments. Double exposure with +1 EV. The NPY files and signed ΔY stay unchanged.";
    place(_exposure,673,682,295,26); _exposure.autoresizingMask=top|grow;
    auto reset=button(@"Reset",975,681,89,@selector(reset:));
    reset.autoresizingMask=top|right;
    _mode=segments(@[@"Wipe",@"A",@"B",@"Signed Δ",@"Pair"],13,643,307,@selector(modeChanged:));
    _mode.toolTip=@"Signed Δ uses B minus A in scene-linear Y. Blue is darker and amber is brighter.";
    button(@"Fit",332,643,49,@selector(fit:));
    button(@"1:1",382,643,52,@selector(actual:));
    _zoom=label(@"",441,648,61);
    _peakA=button(@"Peak A",504,643,82,@selector(peak:));
    _peakB=button(@"Peak B",587,643,82,@selector(peak:));
    _peakA.toolTip=_peakB.toolTip=@"Jump to the brightest linear Y pixel of the selected layer at 8×.";
    button(@"Clear marks",673,643,115,@selector(clear:));
    button(@"Compare with…",789,643,152,@selector(compare:)).toolTip=@"Keep A and choose a different RGB64 master for B.";
    _canvas=[[ABCanvas alloc] initWithFrame:NSMakeRect(14,64,width-28,height-146)];
    _canvas.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_canvas];
    _info=label(@"",19,37,width-38);
    _info.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    _info.autoresizingMask=grow;
    _status=label(@"",19,11,width-38);
    _status.textColor=NSColor.secondaryLabelColor;
    _status.autoresizingMask=grow;
    __weak NSTextField *info=_info,*zoom=_zoom;
    _canvas.readout=^(NSString *s){ info.stringValue=s; };
    _canvas.zoomChanged=^(NSString *s){ zoom.stringValue=s; };
    return self;
}
- (void)showA:(NSString *)aNPY b:(NSString *)bNPY content:(ABCanvasContent *)content
        marks:(NSArray *)marks origin:(NSString *)origin {
    [self showWindow:nil];
    // Preserve the last good view until *both* proposed masters pass validation.
    [self loadA:aNPY b:bNPY cached:content layer:@"" display:ABDisplay{} install:^{
        [self configureA:aNPY b:bNPY marks:marks origin:origin];
    }];
}
- (void)configureA:(NSString *)aNPY b:(NSString *)bNPY marks:(NSArray *)marks origin:(NSString *)origin {
    const BOOL keepA=[_a isEqual:aNPY];
    _a=aNPY; _b=bNPY; _origin=origin;
    const BOOL pair=![_a isEqual:_b];
    self.window.title=pair?[NSString stringWithFormat:@"RGB64    /    A   %@     ·     B   %@",
         _a.lastPathComponent,_b.lastPathComponent]:[@"RGB64    /    " stringByAppendingString:_a.lastPathComponent];
    _status.toolTip=pair?[_a stringByAppendingFormat:@"\n%@",_b]:_a;
    if (!keepA) [_canvas clear];
    _canvas.points=marks ?: @[];
    _mode.selectedSegment=pair?0:1; _mode.enabled=pair;
    _canvas.mode=_mode.selectedSegment;
    _channel.selectedSegment=0; _exposure.doubleValue=0;
    [_layer removeAllItems];
    [_layer addItemWithTitle:@"Master"]; _layer.lastItem.representedObject=@"";
    for (auto &suffix:commonLayers(str(_a),str(_b))) {
        [_layer addItemWithTitle:ns(suffix).capitalizedString];
        _layer.lastItem.representedObject=ns(suffix);
    }
    _layer.enabled=_layer.numberOfItems>1;
    _layer.toolTip=pair?@"Layers available for both masters":@"Available light-path files next to the master";
}
- (void)windowWillClose:(NSNotification *)note {
    if (_cancel) *_cancel=true;
    [_canvas clear];
}
- (void)compare:(id)sender {
    if (!_a) return;
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"npy"];
    panel.directoryURL=[NSURL fileURLWithPath:_a.stringByDeletingLastPathComponent];
    panel.message=@"Select B with the same dimensions as A.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result==NSModalResponseOK)
            [self showA:self->_a b:panel.URL.path content:nil marks:self->_canvas.points
                 origin:@"Imported    ·    Render settings unverified"];
    }];
}
- (void)layerChanged:(id)sender { [self map:nil]; }
- (void)remap:(id)sender {
    [self map:[_loaded isEqual:_layer.selectedItem.representedObject]?_canvas.content:nil];
}
- (void)reset:(id)sender {
    _channel.selectedSegment=0; _exposure.doubleValue=0;
    [self remap:nil];
}
- (void)map:(ABCanvasContent *)cached {
    if (!_canvas.content) return;
    NSString *suffix=_layer.selectedItem.representedObject;
    NSString *a=ns(layerPath(str(_a),str(suffix)).string()), *b=ns(layerPath(str(_b),str(suffix)).string());
    ABDisplay settings{std::round(_exposure.doubleValue*4.)*.25,static_cast<ABChannel>(_channel.selectedSegment)};
    [self loadA:a b:b cached:cached layer:suffix display:settings install:nil];
}
- (void)loadA:(NSString *)a b:(NSString *)b cached:(ABCanvasContent *)cached layer:(NSString *)suffix
      display:(ABDisplay)settings install:(void (^)(void))install {
    if (_cancel) *_cancel=true;
    auto ticket=_cancel=std::make_shared<std::atomic_bool>(false);
    const auto previous=_canvas.content;
    _ev.stringValue=[NSString stringWithFormat:@"%+.2f EV",settings.ev];
    _status.stringValue=@"Preparing the RGB64 view…";
    _peakA.enabled=_peakB.enabled=NO;
    // Never label the preceding layer as a new one while the disk read runs.
    _canvas.hidden=!previous || (!install && !cached);
    if (_canvas.hidden) _info.stringValue=@"";
    __weak RenderInspector *weak=self;
    dispatch_async(_queue,^{
        @autoreleasepool {
            if (*ticket) return;
            NSString *error=nil;
            ABCanvasContent *image=nil;
            try {
                image=[ABCanvas rawA:a b:b reuse:cached display:settings cancel:*ticket];
                if (image && !install && previous && (image->pixels->width!=previous->pixels->width ||
                    image->pixels->height!=previous->pixels->height)) {
                    image=nil;
                    error=@"The selected layer has different dimensions from its master.";
                }
            } catch(const std::exception &e) { error=ns(e.what()); }
            if (*ticket) return;
            dispatch_async(dispatch_get_main_queue(),^{
                RenderInspector *owner=weak;
                if (!owner || *ticket) return;
                if (!image) {
                    if (previous) {
                        owner->_canvas.hidden=NO;
                        [owner->_layer selectItemAtIndex:[owner->_layer indexOfItemWithRepresentedObject:owner->_loaded]];
                        owner->_channel.selectedSegment=static_cast<NSInteger>(owner->_presented.channel);
                        owner->_exposure.doubleValue=owner->_presented.ev;
                        owner->_ev.stringValue=[NSString stringWithFormat:@"%+.2f EV",owner->_presented.ev];
                        owner->_peakA.enabled=!previous->pixels->blackA;
                        owner->_peakB.enabled=previous->b && !previous->pixels->blackB;
                    }
                    owner->_status.stringValue=error ?: @"Could not map the selected layer.";
                    return;
                }
                if (install) install();
                owner->_presented=settings;
                owner->_loaded=suffix;
                [owner->_canvas present:image];
                owner->_canvas.hidden=NO;
                BOOL same=[owner->_a.lastPathComponent isEqual:owner->_b.lastPathComponent] && image->b;
                auto label=[&](NSString *file) {
                    NSString *s=same?file.stringByDeletingLastPathComponent.lastPathComponent:file.lastPathComponent;
                    if (s.length<=24) return s;
                    return [NSString stringWithFormat:@"%@…%@",[s substringToIndex:10],[s substringFromIndex:s.length-11]];
                };
                owner->_canvas.captionA=[@"A    ·    " stringByAppendingString:label(owner->_a)];
                owner->_canvas.captionB=[@"B    ·    " stringByAppendingString:label(owner->_b)];
                owner->_peakA.enabled=!image->pixels->blackA;
                owner->_peakB.enabled=image->b && !image->pixels->blackB;
                [owner modeChanged:nil];
                if (install || !cached) [owner.window makeFirstResponder:owner->_canvas];
            });
        }
    });
}
- (void)modeChanged:(id)sender {
    _canvas.mode=_mode.selectedSegment;
    if (!_canvas.hidden) {
        _status.stringValue=[_origin stringByAppendingString:_canvas.mode==3?
            @"    ·    Fixed linear ΔY    ·    Exposure and channel affect the images only":
            @"    ·    Filmic sRGB    ·    Scroll to zoom    ·    ⌥ drag to pan    ·    Space to blink"];
        if (sender) [self.window makeFirstResponder:_canvas];
    }
}
- (void)fit:(id)sender { [_canvas fitImage]; }
- (void)actual:(id)sender { [_canvas actualPixels]; }
- (void)clear:(id)sender { _canvas.points=@[]; }
- (void)peak:(id)sender { [_canvas focusPeak:sender==_peakB]; }
@end
