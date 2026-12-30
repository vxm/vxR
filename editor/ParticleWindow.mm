#import "ParticleWindow.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <charconv>
#include <memory>

using namespace studio;
namespace {
constexpr int seconds=5,lastTick=simulationHz*seconds;
constexpr unsigned mint=0x75dec4,amber=0xffbc78,white=0xecf1f6,muted=0xb6c1d0;

NSColor *ink(unsigned rgb,double alpha=1) {
    return [NSColor colorWithSRGBRed:((rgb>>16)&255)/255. green:((rgb>>8)&255)/255.
                                blue:(rgb&255)/255. alpha:alpha];
}
void fill(NSView *v,unsigned hex) {
    v.wantsLayer=YES;
    v.layer.backgroundColor=ink(hex).CGColor;
}
NSTextField *label(NSView *v,NSString *text,NSRect r,CGFloat size,unsigned color=muted) {
    auto f=[NSTextField labelWithString:text];
    f.frame=r;
    f.font=[NSFont monospacedDigitSystemFontOfSize:size weight:color==muted?NSFontWeightRegular:NSFontWeightSemibold];
    f.lineBreakMode=NSLineBreakByTruncatingTail;
    f.textColor=ink(color);
    [v addSubview:f];
    return f;
}
void line(NSPoint a,NSPoint b,NSColor *color,CGFloat width=1) {
    auto path=[NSBezierPath bezierPath];
    [path moveToPoint:a]; [path lineToPoint:b];
    path.lineWidth=width;
    [color setStroke]; [path stroke];
}

// Fixed oblique view. The same world coordinates stay registered throughout
// playback, independent of how many particles are in the current snapshot.
struct Projection {
    double scale,x,y;
    Projection(NSSize size,double gravity) {
        const double extent=3/std::sqrt(5.)*(seconds+.25);
        const double height=.96*(2+2.5*2.5/(2*gravity));
        scale=std::min((size.width-24)/(2*extent),(size.height-45)/(height+.56*extent));
        x=size.width/2; y=(size.height-scale*height)/2;
    }
    double horizontalDepth(Vec p) const { return (p.x+2*p.z)/std::sqrt(5.); }
    double depth(Vec p) const { return .96*horizontalDepth(p)+.28*p.y; }
    NSPoint point(Vec p) const {
        return {x+scale*(2*p.x-p.z)/std::sqrt(5.),y+scale*(.96*p.y-.28*horizontalDepth(p))};
    }
};
} // namespace

@interface ParticlePreview : NSView {
@public
    std::shared_ptr<const InstanceSnapshot> frameData;
    ParticleEmitter emitter;
}
@end

@implementation ParticlePreview {
    NSGradient *_flight,*_rest,*_background;
}
- (instancetype)initWithFrame:(NSRect)r {
    if (!(self=[super initWithFrame:r])) return nil;
    _flight=[[NSGradient alloc] initWithColors:@[ink(0xffebbc),ink(amber),ink(0xba5c27)]];
    _rest=[[NSGradient alloc] initWithColors:@[ink(0xd3fff6),ink(mint),ink(0x257565)]];
    _background=[[NSGradient alloc] initWithStartingColor:ink(0x10151e) endingColor:ink(0x202c3a)];
    return self;
}
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [_background drawInRect:self.bounds angle:90];
    if (!frameData) return;
    Projection camera(self.bounds.size,emitter.gravity);
    for (int i=-6;i<=6;++i) {
        double q=i;
        auto color=ink(0x768ca7,i?.22:.63);
        line(camera.point({q,0,-6}),camera.point({q,0,6}),color);
        line(camera.point({-6,0,q}),camera.point({6,0,q}),color);
    }
    const auto ground=camera.point({}),origin=camera.point(emitter.origin);
    line(ground,origin,ink(0xc9d4e2,.48));
    auto ring=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(origin.x-14,origin.y-4,28,8)];
    [ink(0xfdedc9,.8) setStroke]; ring.lineWidth=1.5; [ring stroke];

    const double r=camera.scale*emitter.radius;
    std::vector<const EvaluatedInstance *> order;
    order.reserve(frameData->instances.size());
    for (const auto &p:frameData->instances) {
        order.push_back(&p);
        auto contact=camera.point({p.position.x,0,p.position.z});
        [ink(0x000000,.6/(1+2*(p.position.y-emitter.radius))) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(contact.x-r,contact.y-.28*r,2*r,.56*r)] fill];
    }
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b) {
        return camera.depth(a->position)<camera.depth(b->position);
    });
    for (auto p:order) {
        auto center=camera.point(p->position);
        auto disc=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(center.x-r,center.y-r,r*2,r*2)];
        NSGradient *material=p->grounded?_rest:_flight;
        [material drawInBezierPath:disc relativeCenterPosition:NSMakePoint(-.32,.36)];
    }
}
@end

@implementation ParticleWindow {
    ParticlePreview *_preview;
    NSString *_prototype;
    NSTextField *_name,*_status,*_counts[2],*_readout[4],*_time,*_seed;
    NSSlider *_timeline,*_controls[4];
    NSSegmentedControl *_mode;
    NSButton *_play,*_place;
    NSTimer *_timer;
    int _tick,_startTick;
    double _started;
    BOOL _badSeed;
}
- (instancetype)init {
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,988,644)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:w])) return nil;
    w.title=@"vxR Studio    /    Particle lab";
    w.releasedWhenClosed=NO;
    w.delegate=self;
    w.contentMinSize=NSMakeSize(988,644);
    w.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    [w center];
    [self build];
    _tick=2*simulationHz;
    [self setPrototype:nil];
    return self;
}
- (void)showWindow:(id)sender {
    [self evaluate];
    [super showWindow:sender];
}
- (void)build {
    NSView *v=self.window.contentView;
    fill(v,0x1c2027);
    constexpr auto top=NSViewMinYMargin,right=NSViewMinXMargin,grow=NSViewWidthSizable;
    auto button=[&](NSView *view,NSString *title,NSRect r,SEL action) {
        auto b=[NSButton buttonWithTitle:title target:self action:action];
        b.frame=r;
        [view addSubview:b]; return b;
    };
    label(v,@"Particle lab",NSMakeRect(20,597,167,31),22,mint).autoresizingMask=top;
    _name=label(v,@"",NSMakeRect(195,599,580,23),14,white);
    _name.autoresizingMask=top|grow;
    _place=button(v,@"Bake instances",NSMakeRect(802,592,173,35),@selector(place:));
    _place.autoresizingMask=top|right;
    _place.toolTip=@"Add the visible particles as static placements at this tick. No simulation is written.";

    auto side=[[NSView alloc] initWithFrame:NSMakeRect(16,108,248,472)];
    fill(side,0x232933);
    side.autoresizingMask=top;
    [v addSubview:side];
    label(side,@"EMISSION",NSMakeRect(17,436,213,19),11,mint);
    _mode=[NSSegmentedControl segmentedControlWithLabels:@[@"Stream",@"Burst"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(change:)];
    _mode.selectedSegment=0;
    _mode.frame=NSMakeRect(12,397,224,32);
    _mode.toolTip=@"Stream emits 60 per second. Burst emits the full count at tick zero.";
    [side addSubview:_mode];

    _preview=[[ParticlePreview alloc] initWithFrame:NSMakeRect(278,108,694,472)];
    _preview.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_preview];
    auto &e=_preview->emitter;
    auto control=[&](int i,NSString *text,double lo,double hi,double initial) {
        const double y=358-i*67;
        label(side,text,NSMakeRect(17,y,120,21),13,white);
        auto f=label(side,@"",NSMakeRect(136,y,95,21),13,amber);
        f.alignment=NSTextAlignmentRight;
        _readout[i]=f;
        auto s=[NSSlider sliderWithValue:initial minValue:lo maxValue:hi target:self action:@selector(change:)];
        s.continuous=YES;
        s.frame=NSMakeRect(15,y-29,218,24);
        s.accessibilityLabel=text;
        [side addSubview:s];
        _controls[i]=s;
    };
    control(0,@"Count",1,240,e.count);
    control(1,@"Gravity",1,24,e.gravity);
    control(2,@"Restitution",0,1,e.restitution);
    control(3,@"Proxy radius",.03,.25,e.radius);
    _controls[1].toolTip=@"Downward acceleration in scene units per second squared.";
    _controls[2].toolTip=@"Fraction of vertical speed retained after a floor impact.";
    _controls[3].toolTip=@"Radius of the collision sphere in scene units.";
    label(side,@"Seed",NSMakeRect(17,93,200,20),13,white);
    _seed=[NSTextField textFieldWithString:@(e.seed).stringValue];
    _seed.delegate=self;
    _seed.accessibilityLabel=@"Emission seed";
    _seed.frame=NSMakeRect(17,61,141,25);
    [side addSubview:_seed];
    button(side,@"Next",NSMakeRect(160,56,76,34),@selector(nextSeed:)).toolTip=@"Increase the seed by one.";
    label(side,@"Floor  y = 0    ·    Emitter  y = 2",NSMakeRect(17,15,220,23),12);

    label(v,@"SPHERE PROXIES",NSMakeRect(295,544,150,20),11,white).autoresizingMask=top;
    _counts[0]=label(v,@"",NSMakeRect(657,544,142,20),12,amber);
    _counts[1]=label(v,@"",NSMakeRect(803,544,150,20),12,mint);
    for (auto f:_counts) {
        f.autoresizingMask=top|right;
        f.alignment=NSTextAlignmentRight;
    }
    _play=button(v,@"Play",NSMakeRect(11,55,85,35),@selector(play:));
    button(v,@"Reset",NSMakeRect(96,55,80,35),@selector(reset:));
    button(v,@"−1",NSMakeRect(178,55,49,35),@selector(step:)).tag=-1;
    button(v,@"+1",NSMakeRect(227,55,49,35),@selector(step:)).tag=1;
    _timeline=[NSSlider sliderWithValue:0 minValue:0 maxValue:lastTick target:self action:@selector(scrub:)];
    _timeline.frame=NSMakeRect(287,61,454,24);
    _timeline.autoresizingMask=grow;
    _timeline.continuous=YES;
    _timeline.accessibilityLabel=@"Simulation tick";
    [v addSubview:_timeline];
    _time=label(v,@"",NSMakeRect(746,61,223,23),13,white);
    _time.alignment=NSTextAlignmentRight;
    _time.autoresizingMask=right;
    _status=label(v,@"",NSMakeRect(21,14,949,23),12);
    _status.autoresizingMask=grow;
}

- (void)setPrototype:(NSString *)name {
    _prototype=name.length?[name copy]:nil;
    _name.stringValue=_prototype?[NSString stringWithFormat:@"Prototype    /    %@",_prototype]:
        @"Preview only    /    Select one mesh prototype to bake";
    _name.toolTip=_name.stringValue;
    _preview->emitter.prototype=(_prototype ?: @"Proxy").UTF8String;
    [self evaluate];
}
- (void)evaluate {
    auto &e=_preview->emitter;
    _readout[0].stringValue=@(e.count).stringValue;
    _readout[1].stringValue=[NSString stringWithFormat:@"%.2f  u/s²",e.gravity];
    _readout[2].stringValue=[NSString stringWithFormat:@"%.2f",e.restitution];
    _readout[3].stringValue=[NSString stringWithFormat:@"%.2f  u",e.radius];
    _timeline.integerValue=_tick;
    _time.stringValue=[NSString stringWithFormat:@"Tick %d / %d     %.3f s",_tick,lastTick,double(_tick)/simulationHz];
    try {
        _preview->frameData=std::make_shared<const InstanceSnapshot>(evaluateParticles(e,_tick));
    } catch (const std::exception &error) {
        [self pause];
        _preview->frameData.reset();
        _preview.needsDisplay=YES;
        _counts[0].stringValue=_counts[1].stringValue=@"";
        _place.enabled=NO;
        _status.stringValue=[NSString stringWithUTF8String:error.what()];
        return;
    }
    const auto &particles=_preview->frameData->instances;
    const auto grounded=std::count_if(particles.begin(),particles.end(),[](const auto &p){return p.grounded;});
    _counts[0].stringValue=[NSString stringWithFormat:@"%zu in flight",particles.size()-grounded];
    _counts[1].stringValue=[NSString stringWithFormat:@"%zu grounded",size_t(grounded)];
    _preview.needsDisplay=YES;
    _place.enabled=_prototype && !_badSeed && _bake;
    _status.textColor=ink(_badSeed?amber:muted);
    _status.stringValue=_badSeed?@"Use a whole-number seed from 0 to 18446744073709551615.":
        @"120 ticks/s    ·    Frictionless floor    ·    Particles pass through each other    ·    Bake saves static placements at the current tick.";
}
- (void)change:(id)sender {
    auto &e=_preview->emitter;
    e.intervalTicks=_mode.selectedSegment==0?2:0;
    e.count=std::lround(_controls[0].doubleValue);
    e.gravity=std::round(100*_controls[1].doubleValue)/100;
    e.restitution=std::round(100*_controls[2].doubleValue)/100;
    e.radius=std::round(100*_controls[3].doubleValue)/100;
    [self evaluate];
}
- (void)controlTextDidChange:(NSNotification *)notification {
    NSString *text=_seed.stringValue;
    const char *s=text.UTF8String;
    const char *end=s+[text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    std::uint64_t value=0;
    auto parsed=std::from_chars(s,end,value);
    _badSeed=parsed.ec!=std::errc{} || parsed.ptr!=end;
    if (!_badSeed) _preview->emitter.seed=value;
    [self evaluate];
}
- (void)nextSeed:(id)sender {
    [self.window makeFirstResponder:nil];
    _badSeed=NO;
    _seed.stringValue=@(++_preview->emitter.seed).stringValue;
    [self evaluate];
}
- (void)pause {
    [_timer invalidate]; _timer=nil;
    _play.title=@"Play";
}
- (void)play:(id)sender {
    if (_timer) { [self pause]; return; }
    if (_tick==lastTick) _tick=0;
    _startTick=_tick;
    _started=NSProcessInfo.processInfo.systemUptime;
    _play.title=@"Pause";
    _timer=[NSTimer timerWithTimeInterval:1./30 target:self selector:@selector(advance:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
    [self evaluate];
}
- (void)advance:(NSTimer *)timer {
    const double elapsed=NSProcessInfo.processInfo.systemUptime-_started;
    _tick=std::min(lastTick,_startTick+int(std::min(elapsed,double(seconds))*simulationHz));
    if (_tick==lastTick) [self pause];
    [self evaluate];
}
- (void)scrub:(NSSlider *)sender {
    [self pause];
    _tick=std::lround(sender.doubleValue);
    [self evaluate];
}
- (void)step:(NSButton *)sender {
    [self pause];
    _tick=std::clamp(_tick+int(sender.tag),0,lastTick);
    [self evaluate];
}
- (void)reset:(id)sender {
    [self pause]; _tick=0;
    [self evaluate];
}
- (void)place:(id)sender {
    [self pause];
    // Baking can change the document selection and refresh the preview.
    auto snapshot=_preview->frameData;
    if (!_prototype || !_bake || _badSeed || !snapshot) return;
    if (_bake(*snapshot,_preview->emitter.radius)) {
        _status.textColor=ink(mint);
        _status.stringValue=[NSString stringWithFormat:@"Baked %zu static placements at tick %d.",
                             snapshot->instances.size(),snapshot->tick];
    }
}
- (void)windowWillClose:(NSNotification *)note { [self pause]; }
- (void)windowWillMiniaturize:(NSNotification *)note { [self pause]; }
@end
