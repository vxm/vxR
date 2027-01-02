#import "ParticleWindow.h"
#include "CrowdSimulation.h"
#include "CrowdSenses.h"
#include "LabLog.h"
#import "StudioIO.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <charconv>
#include <memory>
#include <cstring>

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

// Both trials share a fixed world-to-screen scale and a common time cursor.
struct DoorView {
    NSRect lane,map;
    double scale;
    DoorView(NSRect bounds,int trial) {
        const auto h=std::floor((NSHeight(bounds)-4)/2);
        lane=NSMakeRect(0,trial==0?h+4:0,NSWidth(bounds),h);
        map=lane;
        map.size.height-=33;
        scale=std::min((NSWidth(map)-24)/10.,(NSHeight(map)-10)/4.);
    }
    NSPoint point(double x,double z) const {
        return NSMakePoint(NSMidX(map)+scale*x,NSMidY(map)-scale*z);
    }
};
} // namespace

@interface LossPlot : NSView
- (void)showRules:(const CrowdSimulation &)a neural:(const CrowdSimulation &)b
            agent:(NSUInteger)agent tick:(int)tick;
@end

@implementation LossPlot {
    NSTextField *_title,*_measure[2],*_legend[2][2],*_range;
    std::optional<LossWindow> _series[2];
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    fill(self,0x232933);
    _title=label(self,@"",NSZeroRect,11,mint);
    for (int j=0;j<2;++j) {
        _measure[j]=label(self,@"",NSZeroRect,12);
        _legend[j][0]=label(self,@"",NSZeroRect,12,white);
        _legend[j][1]=label(self,@"",NSZeroRect,12,mint);
    }
    _range=label(self,@"",NSZeroRect,11);
    self.toolTip=@"Solid bars show solver loss relative to requested movement. Pale extensions show total loss relative to the original desired movement, including braking. The scale is 0–100%.";
    return self;
}
- (void)layout {
    [super layout];
    const double h=NSHeight(self.bounds);
    _title.frame=NSMakeRect(16,h-27,220,18);
    for (int j=0;j<2;++j) {
        const auto y=h-47-j*19;
        _measure[j].frame=NSMakeRect(16,y,61,18);
        _legend[j][0].frame=NSMakeRect(78,y,78,18);
        _legend[j][1].frame=NSMakeRect(160,y,78,18);
    }
    _range.frame=NSMakeRect(16,4,222,18);
}
- (void)showRules:(const CrowdSimulation &)a neural:(const CrowdSimulation &)b
            agent:(NSUInteger)agent tick:(int)tick {
    _title.stringValue=agent?[NSString stringWithFormat:@"100 MS LOSS    /    AGENT %zu",size_t(agent)]:
        @"100 MS LOSS    /    ALL AGENTS";
    _series[0]=a.inspectLoss(agent);
    _series[1]=b.inspectLoss(agent);
    for (int j=0;j<2;++j) {
        _measure[j].stringValue=_series[0]?(j?@"Total":@"Forced"):@"";
        for (int i=0;i<2;++i) {
            double mean=0;
            if (_series[i]) {
                const auto &values=j?_series[i]->total:_series[i]->forced;
                for (double v:values) mean+=v/yieldHorizon;
            }
            _legend[j][i].stringValue=_series[i]?[NSString stringWithFormat:@"%c   %.1f%%",'A'+i,100*mean]:@"";
        }
    }
    _range.stringValue=_series[0]?[NSString stringWithFormat:@"Ticks %d–%d    ·    25%% threshold",tick,tick+yieldHorizon-1]:
        tick?@"Less than 100 ms remaining":@"Step forward to inspect a decision";
    self.needsDisplay=YES;
}
- (void)drawRect:(NSRect)dirty {
    if (!_series[0] || !_series[1]) return;
    const double h=NSHeight(self.bounds)-98,base=26;
    if (h<12) return;
    for (int j=0;j<yieldHorizon;++j) {
        for (int i=0;i<2;++i) {
            const auto x=18+j*18+i*7;
            [ink(i?mint:white,.34) setFill];
            NSRectFill(NSMakeRect(x,base,6,h*_series[i]->total[j]));
            [ink(i?mint:white) setFill];
            NSRectFill(NSMakeRect(x,base,6,h*_series[i]->forced[j]));
        }
    }
    const auto threshold=base+yieldThreshold*h;
    line({16,threshold},{232,threshold},ink(amber,.85));
    line({16,base},{232,base},ink(muted,.65));
}
@end

@interface ParticlePreview : NSView {
@public
    std::shared_ptr<const InstanceSnapshot> frameData;
    ParticleEmitter emitter;
    std::optional<CrowdSettings> crowd;
    std::shared_ptr<const InstanceSnapshot> alternative;
    std::unique_ptr<CrowdSimulation> trials[2];
    NSTextField *summary[2];
    NSUInteger selected;
    BOOL vectors;
}
@property(nonatomic,copy) void (^inspect)(NSUInteger);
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
- (void)layout {
    [super layout];
    if (!crowd) return;
    for (int i=0;i<2;++i) {
        auto lane=DoorView(self.bounds,i).lane;
        summary[i].frame=NSMakeRect(14,NSMaxY(lane)-29,NSWidth(lane)-28,21);
    }
}
- (void)mouseDown:(NSEvent *)event {
    if (!crowd || !frameData || !alternative) { [super mouseDown:event]; return; }
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    const int trial=p.y<NSMidY(self.bounds);
    DoorView view(self.bounds,trial);
    auto &frame=trial?alternative:frameData;
    double best=std::max(9.,view.scale*crowd->radius+3);
    NSUInteger id=0;
    for (const auto &agent:frame->instances) {
        auto q=view.point(agent.position.x,agent.position.z);
        auto distance=std::hypot(p.x-q.x,p.y-q.y);
        if (distance<best) { best=distance; id=agent.id; }
    }
    if (_inspect) _inspect(id);
}
- (void)drawTrial:(int)trial {
    DoorView view(self.bounds,trial);
    [NSGraphicsContext saveGraphicsState];
    [ink(0x25313f) setFill]; NSRectFill(view.lane);
    NSRectClip(view.map);
    [_background drawInRect:view.map angle:90];
    const double s=view.scale;
    auto point=[&](double x,double z){ return view.point(x,z); };
    for (int i=-5;i<=5;++i) {
        line(point(i,-3),point(i,3),ink(muted,.14));
        line(point(-5,i),point(5,i),ink(muted,.14));
    }
    for (double side:{-1.,1.}) {
        auto jamb=point(0,side*crowd->gap/2);
        line(jamb,point(0,side*5),ink(0xb3bed1),3);
        line({jamb.x-5,jamb.y},{jamb.x+5,jamb.y},ink(white),3);
    }
    double r=crowd->radius*s;
    const auto &frame=trial?alternative:frameData;
    const auto &decisions=trials[trial]->decisions();
    for (auto &p:frame->instances) {
        auto q=point(p.position.x,p.position.z);
        const auto brake=decisions[p.id-1].brake;
        const auto dir=crowd->direction(p.id);
        auto color=brake>0?0xff878c:dir*p.position.x>=crowd->radius?mint:dir<0?0x83b9ff:amber;
        auto disc=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(q.x-r,q.y-r,2*r,2*r)];
        [ink(color,.9) setFill]; [disc fill];
        [ink(0x12171e) setStroke]; [disc stroke];
        if (vectors) {
            auto tip=p.position+p.velocity*.3;
            line(q,point(tip.x,tip.z),ink(white,p.id==selected?1.:.68),1.25);
        } else {
            auto idText=@(p.id).stringValue;
            auto attrs=@{NSForegroundColorAttributeName:ink(0x151c24),
                NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:std::min(11.,r*1.1) weight:NSFontWeightSemibold]};
            auto size=[idText sizeWithAttributes:attrs];
            [idText drawAtPoint:{q.x-size.width/2,q.y-size.height/2} withAttributes:attrs];
        }
    }
    if (selected && selected<=frame->instances.size()) {
        const auto &p=frame->instances[selected-1].position;
        auto q=point(p.x,p.z);
        auto ring=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(q.x-r-3,q.y-r-3,2*r+6,2*r+6)];
        [ink(white) setStroke]; ring.lineWidth=2; [ring stroke];
    }
    if (trial && !trials[trial]->choices().empty()) {
        const auto &o=trials[trial]->choices().back().selected;
        if (o.actor && frame->tick<o.tick+brakeTicks) {
            auto pos=[&](std::size_t id){
                auto p=frame->instances[id-1].position;
                return point(p.x,p.z);
            };
            const auto q=pos(o.other);
            auto link=[NSBezierPath bezierPath];
            [link moveToPoint:pos(o.actor)]; [link lineToPoint:q];
            CGFloat dash[]={3,4};
            [link setLineDash:dash count:2 phase:0];
            [ink(mint) setStroke]; link.lineWidth=2; [link stroke];
            auto ring=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(q.x-r-3,q.y-r-3,2*r+6,2*r+6)];
            ring.lineWidth=2; [ring stroke];
        }
    }
    [NSGraphicsContext restoreGraphicsState];
}
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [_background drawInRect:self.bounds angle:90];
    if (!frameData) return;
    if (crowd) { [self drawTrial:0]; [self drawTrial:1]; return; }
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
    LossPlot *_plot;
    NSString *_prototype;
    NSTextField *_name,*_status,*_counts[2],*_readout[4],*_time,*_seed;
    NSSlider *_timeline,*_controls[4];
    NSSegmentedControl *_mode;
    NSPopUpButton *_model,*_agent;
    NSButton *_play,*_place,*_placeB,*_find,*_opposing,*_run,*_logButton,*_eye;
    std::unique_ptr<LabLog> _log;
    NSTask *_planner;
    // Keep one small replay per oMLX mode, independent of model lifetime.
    NSString *_planKeys[2],*_planInfo[2],*_planLogs[2];
    std::vector<int> _actions[2];
    NSPanel *_observer;
    NSImageView *_image;
    NSTextField *_hearing,*_observerTitle;
    CrowdSenses _senses;
    NSSound *_sound;
    NSTimer *_timer;
    int _tick,_startTick;
    double _started;
    BOOL _badSeed;
    BOOL _crowd;
}
- (instancetype)initWithCrowd:(BOOL)crowd {
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,988,644)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:w])) return nil;
    _crowd=crowd;
    _log=std::make_unique<LabLog>(root()/"images/editor/simulations",crowd);
    w.title=crowd?@"vxR Studio    /    Crowd lab":@"vxR Studio    /    Particle lab";
    w.releasedWhenClosed=NO;
    w.delegate=self;
    w.contentMinSize=NSMakeSize(988,644);
    w.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    [w center];
    [self build];
    if (crowd) {
        const auto space=w.screen.visibleFrame.size;
        [w setContentSize:NSMakeSize(std::clamp(space.width-60.,988.,1240.),
                                     std::clamp(space.height-60.,644.,820.))];
        [w center];
        [self layoutPlot];
    }
    _tick=2*simulationHz;
    [self setPrototype:nil];
    return self;
}
- (void)showWindow:(id)sender {
    [self evaluate];
    [super showWindow:sender];
}
- (void)layoutPlot {
    const auto height=NSHeight(self.window.contentView.bounds)-644;
    _plot.hidden=height<100;
    _plot.frame=NSMakeRect(16,108,248,std::max(90.,height-10));
}
- (void)windowDidResize:(NSNotification *)note {
    if (_crowd && _plot) [self layoutPlot];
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
    label(v,_crowd?@"Crowd lab":@"Particle lab",NSMakeRect(20,597,167,31),22,mint).autoresizingMask=top;
    _name=label(v,@"",NSMakeRect(_crowd?147:195,599,_crowd?100:490,23),14,white);
    _name.autoresizingMask=top|grow;
    _place=button(v,_crowd?@"Bake A":@"Bake instances",
                  _crowd?NSMakeRect(796,592,87,35):NSMakeRect(802,592,173,35),@selector(place:));
    _place.autoresizingMask=top|right;
    _place.toolTip=@"Add the current snapshot as static placements. No simulation is written.";
    _logButton=button(v,@"Log",NSMakeRect(_crowd?481:710,592,67,35),@selector(showLog:));
    _logButton.autoresizingMask=top|right;
    _logButton.toolTip=@"Reveal this session’s decision log and observations in Finder.";
    if (_crowd) {
        _opposing=[NSButton checkboxWithTitle:@"Opposing" target:self action:@selector(change:)];
        _opposing.frame=NSMakeRect(254,595,105,28);
        [v addSubview:_opposing];
        _eye=button(v,@"Agent view",NSMakeRect(360,592,115,35),@selector(agentView:));
        _eye.toolTip=@"Inspect the selected agent in B and hear the simulated footsteps.";
        auto presets=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(551,594,115,31) pullsDown:YES];
        [presets addItemWithTitle:@"Presets"];
        auto preset=[&](NSString *title,NSInteger tag) {
            auto item=[presets.menu addItemWithTitle:title action:@selector(trafficPreset:) keyEquivalent:@""];
            item.target=self; item.tag=tag;
        };
        preset(@"Bottleneck · 64 one way",0);
        preset(@"Crossing · 64 opposing",1);
        preset(@"Wide door · 64 opposing",2);
        preset(@"Light flow · 16 one way",3);
        presets.toolTip=@"Reset the crowd, steering, and seed to compare a reproducible traffic setup at two seconds.";
        presets.accessibilityLabel=@"Crowd presets";
        [v addSubview:presets];
        _find=button(v,@"Find yield",NSMakeRect(667,592,111,35),@selector(findYield:));
        _find.toolTip=@"Locate the first cooperative action, or the first early brake in a slowdown trial.";
        _placeB=button(v,@"Bake B",NSMakeRect(886,592,89,35),@selector(place:));
        _opposing.autoresizingMask=_eye.autoresizingMask=top|right;
        presets.autoresizingMask=_find.autoresizingMask=_placeB.autoresizingMask=top|right;
        _place.toolTip=@"Place the A (rules) agents as static instances, without the wall.";
        _placeB.toolTip=@"Place the B (neural) agents as static instances, without the wall.";
    }

    auto side=[[NSView alloc] initWithFrame:NSMakeRect(16,108,248,472)];
    fill(side,0x232933);
    side.autoresizingMask=top;
    [v addSubview:side];
    label(side,_crowd?@"INSPECT":@"EMISSION",NSMakeRect(17,436,75,19),11,mint);
    if (_crowd) {
        _agent=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(87,431,149,30) pullsDown:NO];
        _agent.target=self;
        _agent.action=@selector(agentChanged:);
        _agent.accessibilityLabel=@"Inspect agent in both trials";
        _agent.toolTip=@"Choose a stable ID in both trials or select All agents for the aggregate loss plot.";
        [side addSubview:_agent];
    }
    _mode=[NSSegmentedControl segmentedControlWithLabels:_crowd?@[@"Velocity",@"Agent IDs"]:@[@"Stream",@"Burst"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(change:)];
    _mode.selectedSegment=0;
    _mode.accessibilityLabel=_crowd?@"Agent overlay":@"Emission mode";
    _mode.frame=NSMakeRect(12,397,224,32);
    _mode.toolTip=_crowd?@"Show velocity scaled by 0.3 seconds or each agent’s stable ID.":
        @"Stream emits 60 per second. Burst emits the full count at tick zero.";
    [side addSubview:_mode];

    _preview=[[ParticlePreview alloc] initWithFrame:NSMakeRect(278,108,694,472)];
    _preview.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_preview];
    auto &e=_preview->emitter;
    auto control=[&](int i,NSString *text,double lo,double hi,double initial) {
        const double y=358-i*(_crowd?55:67);
        label(side,text,NSMakeRect(17,y,110,21),13,white);
        auto f=[NSTextField textFieldWithString:@""];
        f.frame=NSMakeRect(131,y,64,23);
        f.font=[NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium];
        f.textColor=ink(amber);
        f.delegate=self;
        f.tag=i;
        f.accessibilityLabel=text;
        f.alignment=NSTextAlignmentRight;
        f.toolTip=[NSString stringWithFormat:@"%@   ·   %g to %g   ·   %@",text,lo,hi,
                   i?@"Up to two decimal places":@"Whole numbers"];
        [side addSubview:f];
        NSString *unit=_crowd?@[@"",@"u/s",@"u",@"u"][i]:@[@"",@"u/s²",@"",@"u"][i];
        label(side,unit,NSMakeRect(200,y,39,21),12);
        _readout[i]=f;
        auto s=[NSSlider sliderWithValue:initial minValue:lo maxValue:hi target:self action:@selector(change:)];
        s.continuous=YES;
        s.frame=NSMakeRect(15,y-29,218,24);
        s.accessibilityLabel=text;
        [side addSubview:s];
        _controls[i]=s;
    };
    if (_crowd) {
        auto &c=_preview->crowd.emplace();
        _preview->vectors=YES;
        __weak ParticleWindow *weak=self;
        _preview.inspect=^(NSUInteger agent){ [weak inspectAgent:agent]; };
        control(0,@"Agents",1,64,c.count);
        control(1,@"Walking speed",.7,2.2,c.speed);
        control(2,@"Door width",.9,3.4,c.gap);
        control(3,@"Agent radius",.1,.18,c.radius);
        _controls[1].toolTip=@"Preferred speed in scene units per second.";
        _controls[2].toolTip=@"Width of the opening in the test wall at x = 0.";
        _controls[3].toolTip=@"Separation uses discs with this radius.";
    } else {
        control(0,@"Count",1,240,e.count);
        control(1,@"Gravity",1,24,e.gravity);
        control(2,@"Restitution",0,1,e.restitution);
        control(3,@"Proxy radius",.03,.25,e.radius);
        _controls[1].toolTip=@"Downward acceleration in scene units per second squared.";
        _controls[2].toolTip=@"Fraction of vertical speed retained after a floor impact.";
        _controls[3].toolTip=@"Radius of the collision sphere in scene units.";
    }
    const double seedY=_crowd?137:93;
    label(side,@"Seed",NSMakeRect(17,seedY,200,20),13,white);
    _seed=[NSTextField textFieldWithString:@(e.seed).stringValue];
    _seed.delegate=self;
    _seed.accessibilityLabel=_crowd?@"Crowd seed":@"Emission seed";
    _seed.frame=NSMakeRect(17,seedY-32,141,25);
    [side addSubview:_seed];
    button(side,@"Next",NSMakeRect(160,seedY-37,76,34),@selector(nextSeed:)).toolTip=@"Increase the seed by one.";
    if (_crowd) {
        label(side,@"B    /    STEERING",NSMakeRect(17,65,132,19),11,mint);
        _model=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(12,19,224,32) pullsDown:NO];
        [_model addItemsWithTitles:@[@"Slowdown · With history",@"Slowdown · No history",
            @"Cooperate",@"oMLX · Group",@"oMLX · Eyes + ears"]];
        _model.accessibilityLabel=@"Trial B steering";
        _model.target=self;
        _model.action=@selector(change:);
        [side addSubview:_model];
        _run=button(side,@"Plan",NSMakeRect(147,58,89,35),@selector(plan:));
        _run.toolTip=@"Ask oMLX locally, then replay recorded actions without further model calls.";
        _plot=[[LossPlot alloc] initWithFrame:NSMakeRect(16,108,248,130)];
        [v addSubview:_plot];
        for (int i=0;i<2;++i) {
            auto f=label(_preview,@"",NSZeroRect,13,i?mint:white);
            _preview->summary[i]=_counts[i]=f;
            f.toolTip=@"Mean cumulative correction distance and time below 10% of walking speed per agent before clearing the door.";
        }
        _preview.needsLayout=YES;
    } else {
        label(side,@"Floor  y = 0    ·    Emitter  y = 2",NSMakeRect(17,15,220,23),12);
        label(v,@"SPHERE PROXIES",NSMakeRect(295,544,193,20),11,white).autoresizingMask=top;
        _counts[0]=label(v,@"",NSMakeRect(657,544,142,20),12,amber);
        _counts[1]=label(v,@"",NSMakeRect(803,544,150,20),12,mint);
        for (auto f:_counts) {
            f.autoresizingMask=top|right;
            f.alignment=NSTextAlignmentRight;
        }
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
    _name.stringValue=_crowd?(_prototype?:@"Preview only"):
        _prototype?[NSString stringWithFormat:@"Prototype    /    %@",_prototype]:
        @"Preview only    /    Select one mesh prototype to bake";
    _name.toolTip=_name.stringValue;
    _preview->emitter.prototype=(_prototype ?: @"Proxy").UTF8String;
    if (_crowd && _preview->crowd->prototype!=_preview->emitter.prototype) {
        _preview->crowd->prototype=_preview->emitter.prototype;
        for (auto &trial:_preview->trials) trial.reset();
    }
    [self evaluate];
}
- (NSArray<NSString *> *)recipe {
    const auto &c=*_preview->crowd;
    return @[@(c.count).stringValue,@(c.radius).stringValue,@(c.speed).stringValue,
             @(c.gap).stringValue,@(c.seed).stringValue,c.opposing?@"1":@"0"];
}
- (NSString *)planKey {
    return [NSString stringWithFormat:@"%ld/%@",(long)_model.indexOfSelectedItem,[[self recipe] componentsJoinedByString:@"/"]];
}
- (int)planSlot { return _model.indexOfSelectedItem==4?1:0; }
- (CrowdPolicy)learnedPolicy {
    switch (_model.indexOfSelectedItem) {
        case 0: return CrowdPolicy::Neural;
        case 1: return CrowdPolicy::NoHistory;
        case 2: return CrowdPolicy::Cooperative;
        default: return [_planKeys[[self planSlot]] isEqualToString:[self planKey]]?CrowdPolicy::Planned:CrowdPolicy::Rules;
    }
}
- (BOOL)needsPlan {
    return _crowd && _model.indexOfSelectedItem>=3 && [self learnedPolicy]==CrowdPolicy::Rules;
}
- (void)showLog:(id)sender {
    if (!_log->path().empty())
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:ns(_log->path().string())]]];
}
- (void)plan:(id)sender {
    if (_planner || _badSeed || !_log->ok()) return;
    [self pause];
    NSString *key=[self planKey];
    auto args=[self recipe];
    const std::filesystem::path build=str(NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent);
    auto folder=_log->path().parent_path();
    auto history=folder/("plan-"+str(NSUUID.UUID.UUIDString)+".jsonl");
    auto command=[NSMutableArray arrayWithObjects:@"-B",ns((root()/"editor/omlx_crowd.py").string()),
        @"--engine",ns((build/"crowd_cooperate").string()),@"--log",ns(history.string()),nil];
    NSArray *keys=@[@"--count",@"--radius",@"--speed",@"--gap",@"--seed",@"--opposing"];
    for (NSUInteger i=0;i<args.count;++i) {
        [command addObject:keys[i]]; [command addObject:args[i]];
    }
    if (_model.indexOfSelectedItem==4) [command addObject:@"--vision"];
    const auto models=build/"omlx-models";
    if ([NSFileManager.defaultManager fileExistsAtPath:ns(models.string())]) {
        [command addObject:@"--isolated-models"]; [command addObject:ns(models.string())];
    }
    _log->note("plan_started",history.filename().string());
    auto reader=[NSPipe pipe];
    auto task=[NSTask new];
    task.executableURL=[NSURL fileURLWithPath:@"/usr/bin/python3"];
    task.arguments=command;
    task.standardOutput=reader;
    task.standardError=NSFileHandle.fileHandleWithNullDevice;
    __weak ParticleWindow *weak=self;
    task.terminationHandler=^(NSTask *finished){
        NSData *data=[reader.fileHandleForReading readDataToEndOfFile];
        id reply=finished.terminationStatus==0 && data.length?
            [NSJSONSerialization JSONObjectWithData:data options:0 error:nil]:nil;
        dispatch_async(dispatch_get_main_queue(),^{
            [weak finishPlan:reply key:key task:finished log:ns(history.filename().string())];
        });
    };
    NSError *error=nil;
    if (![task launchAndReturnError:&error]) {
        _log->note("plan_failed","launch");
        _status.stringValue=error.localizedDescription;
        return;
    }
    _planner=task;
    [self evaluate];
}
- (void)finishPlan:(NSDictionary *)reply key:(NSString *)key task:(NSTask *)task log:(NSString *)log {
    if (task!=_planner) return;
    _planner=nil;
    [self pause];
    NSArray *ids=[reply isKindOfClass:NSDictionary.class]?reply[@"actions"]:nil;
    std::vector<int> plan;
    if ([ids isKindOfClass:NSArray.class] && ids.count==offerCount) {
        for (NSNumber *actor in ids) {
            if (![actor isKindOfClass:NSNumber.class] || actor.intValue<0 || actor.intValue>64) break;
            plan.push_back(actor.intValue);
        }
    }
    if (![key isEqualToString:[self planKey]] || _badSeed || plan.size()!=offerCount) {
        _log->note("plan_discarded",plan.size()==offerCount?"changed settings":"planner failed");
        [self evaluate];
        _status.stringValue=plan.size()==offerCount?@"Settings changed. Run Plan again for the current layout.":
            @"Local planner failed. Check the oMLX server or model folder and open the session log.";
        return;
    }
    auto slot=[self planSlot];
    _planLogs[slot]=log;
    const auto chosen=std::count_if(plan.begin(),plan.end(),[](int id){return id>0;});
    _actions[slot]=std::move(plan); _planKeys[slot]=key;
    _planInfo[slot]=[NSString stringWithFormat:@"oMLX    ·    %@    ·    %@ / %@ valid replies    ·    %zu yields in five seconds    ·    Replay is offline",
        reply[@"model"],reply[@"valid"],reply[@"calls"],size_t(chosen)];
    _log->note("plan_ready",str(_planInfo[slot]));
    _preview->trials[1].reset();
    _preview->selected=0;
    [self evaluate];
    if (chosen && _preview->alternative) [self findYield:nil];
}
- (void)agentView:(id)sender {
    [self pause];
    if (!_preview->selected) [self inspectAgent:1];
    if (!_observer) {
        _observer=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,476,392)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskUtilityWindow
            backing:NSBackingStoreBuffered defer:NO];
        _observer.releasedWhenClosed=NO;
        _observer.title=@"Crowd Lab   /   Agent view";
        _observer.floatingPanel=YES;
        _observer.appearance=self.window.appearance;
        NSView *v=_observer.contentView;
        fill(v,0x1c2027);
        _observerTitle=label(v,@"",NSMakeRect(14,354,300,23),14,mint);
        _image=[[NSImageView alloc] initWithFrame:NSMakeRect(14,65,448,280)];
        _image.imageScaling=NSImageScaleProportionallyUpOrDown;
        [v addSubview:_image];
        _hearing=label(v,@"",NSMakeRect(14,34,448,22),12,white);
        label(v,@"Blue approaches from ahead   ·   Amber moves your way   ·   B only",NSMakeRect(14,9,448,20),12);
        auto listen=[NSButton buttonWithTitle:@"Hear footsteps" target:self action:@selector(listen:)];
        listen.frame=NSMakeRect(323,349,144,33);
        [v addSubview:listen];
        auto rect=self.window.frame;
        [_observer setFrameTopLeftPoint:NSMakePoint(NSMaxX(rect)-475,NSMaxY(rect)-92)];
    }
    [self updateObserver];
    [_observer makeKeyAndOrderFront:nil];
}
- (void)updateObserver {
    if (!_preview->alternative) return;
    const auto observerID=_preview->selected?_preview->selected:1;
    _senses=senseCrowd(*_preview->crowd,*_preview->alternative,observerID);
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:_senses.width
        pixelsHigh:_senses.height bitsPerSample:8 samplesPerPixel:3 hasAlpha:NO isPlanar:NO
        colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:_senses.width*3 bitsPerPixel:24];
    std::memcpy(rep.bitmapData,_senses.rgb.data(),_senses.rgb.size());
    auto picture=[[NSImage alloc] initWithSize:NSMakeSize(_senses.width,_senses.height)];
    [picture addRepresentation:rep]; _image.image=picture;
    _observerTitle.stringValue=[NSString stringWithFormat:@"Agent %zu   ·   Tick %d   ·   Trial B",size_t(observerID),_tick];
    _hearing.stringValue=ns(_senses.summary());
    _log->note("agent_view",str(_observerTitle.stringValue)+" "+_senses.summary());
}
- (void)listen:(id)sender {
    [self pause]; [_sound stop];
    auto pcm=_senses.stereo();
    // macOS targets are little-endian. PCM16 is only the listening copy.
    const auto bytes=std::uint32_t(pcm.size()*sizeof(pcm[0]));
    auto wave=[NSMutableData data];
    auto put=[&](std::uint32_t value){[wave appendBytes:&value length:4];};
    [wave appendBytes:"RIFF" length:4]; put(36+bytes);
    [wave appendBytes:"WAVEfmt " length:8]; put(16); put(0x00020001);
    put(_senses.sampleRate); put(4*_senses.sampleRate); put(0x00100004);
    [wave appendBytes:"data" length:4]; put(bytes);
    [wave appendBytes:pcm.data() length:bytes];
    _sound=[[NSSound alloc] initWithData:wave];
    BOOL playing=[_sound play];
    _log->note("listen",playing?"stereo preview started":"audio unavailable");
}
- (void)inspectAgent:(NSUInteger)agent {
    [self pause];
    _preview->selected=agent;
    [self evaluate];
}
- (void)agentChanged:(NSPopUpButton *)sender {
    if (sender.indexOfSelectedItem>=0) [self inspectAgent:sender.indexOfSelectedItem];
}
- (void)trafficPreset:(NSMenuItem *)sender {
    [self.window makeFirstResponder:nil];
    [self pause];
    _badSeed=NO;
    _preview->emitter.seed=271828;
    _seed.stringValue=@(_preview->emitter.seed).stringValue;
    const bool opposing=sender.tag==1 || sender.tag==2;
    _opposing.state=opposing?NSControlStateValueOn:NSControlStateValueOff;
    [_model selectItemAtIndex:opposing?2:0];
    _controls[0].doubleValue=sender.tag==3?16:64;
    _controls[1].doubleValue=1.4;
    _controls[2].doubleValue=sender.tag==2?2.8:sender.tag==3?1.6:opposing?1.05:.9;
    _controls[3].doubleValue=.14;
    _preview->selected=0;
    _tick=2*simulationHz;
    _log->note("preset",str(sender.title));
    [self change:sender];
}
- (void)findYield:(id)sender {
    [self pause];
    if (_badSeed || !_preview->alternative) return;
    if ([self needsPlan]) return;
    const auto policy=[self learnedPolicy];
    CrowdSimulation scan(*_preview->crowd,policy,policy==CrowdPolicy::Planned?_actions[[self planSlot]]:std::vector<int>{});
    if (_model.indexOfSelectedItem>=2) {
        scan.evaluate(lastTick);
        for (const auto &c:scan.choices()) if (c.selected.actor) {
            _tick=c.tick;
            [self inspectAgent:c.selected.actor];
            return;
        }
        _status.stringValue=policy==CrowdPolicy::Planned?_planInfo[[self planSlot]]:
            @"No cooperative yield in this run. Choose Crossing under Presets.";
        return;
    }
    for (int t=1;t<=lastTick;++t) {
        scan.evaluate(t);
        const auto &steps=scan.decisions();
        for (size_t i=0;i<steps.size();++i) {
            if (steps[i].brake>=.10 && steps[i].forcedLoss<.01) {
                _tick=t;
                [self inspectAgent:i+1];
                return;
            }
        }
    }
    _status.stringValue=@"No early yield in five seconds. Choose Bottleneck under Presets or narrow the door.";
}
- (void)evaluateTrials {
    auto &c=*_preview->crowd;
    if (_preview->selected>c.count) _preview->selected=0;
    if (!_preview->selected && _observer.visible) {
        [_sound stop];
        [_observer orderOut:nil];
    }
    if (NSUInteger(_agent.numberOfItems)!=c.count+1) {
        [_agent removeAllItems];
        [_agent addItemWithTitle:@"All agents"];
        for (std::size_t i=1;i<=c.count;++i)
            [_agent addItemWithTitle:[NSString stringWithFormat:@"Agent %zu",i]];
    }
    if (NSUInteger(_agent.indexOfSelectedItem)!=_preview->selected)
        [_agent selectItemAtIndex:_preview->selected];
    if (c.seed!=_preview->emitter.seed) {
        c.seed=_preview->emitter.seed;
        for (auto &trial:_preview->trials) trial.reset();
    }
    for (int i=0;i<2;++i) {
        auto &trial=_preview->trials[i];
        auto policy=i?[self learnedPolicy]:CrowdPolicy::Rules;
        if (!trial) trial=std::make_unique<CrowdSimulation>(c,policy,policy==CrowdPolicy::Planned?_actions[[self planSlot]]:std::vector<int>{});
        auto &snapshot=i?_preview->alternative:_preview->frameData;
        snapshot=std::make_shared<const InstanceSnapshot>(trial->evaluate(_tick));
        const auto &m=trial->metrics();
        NSString *title=i?([self needsPlan]?@"B   Unplanned":@[@"B   Neural",@"B   No history",@"B   Cooperate",
            @"B   Group",@"B   Eyes + ears"][_model.indexOfSelectedItem]):@"A   Rules";
        const auto &d=trial->decisions();
        const size_t braking=std::count_if(d.begin(),d.end(),[](const auto &step){return step.brake>0;});
        NSString *split=c.opposing?[NSString stringWithFormat:@"  (→ %zu   ← %zu)",m.right,m.left]:@"";
        _counts[i].stringValue=[NSString stringWithFormat:@"%@    %zu/%zu through%@   ·   %.3f u correction/agent   ·   %.3f s wait   ·   %zu yielding",
            title,m.through,c.count,split,m.correctionDistance/c.count,m.waitSeconds/c.count,braking];
    }
    [_plot showRules:*_preview->trials[0] neural:*_preview->trials[1] agent:_preview->selected tick:_tick];
}
- (NSString *)inspection {
    const auto id=_preview->selected;
    if (_planner) return @"Planning locally with oMLX…    ·    One request at a time. Playback uses recorded actions.";
    if ([self needsPlan]) return @"Click Plan to ask oMLX about this layout. B shows the rules until the plan is ready.";
    if (_model.indexOfSelectedItem>=2) {
        auto &choices=_preview->trials[1]->choices();
        for (auto it=choices.rbegin();it!=choices.rend();++it) {
            const auto &o=it->selected;
            if (!o.actor || (id && id!=o.actor && id!=o.other)) continue;
            return [NSString stringWithFormat:@"Tick %d  ·  #%zu yields   →   #%zu clears %d ticks earlier   ·   Actor delay %+d ticks   ·   Net %+d person-ticks   ·   %d helped / %d delayed   ·   0.75 s test",
                o.tick,o.actor,o.other,o.gain,o.cost,o.net,o.helped,o.hurt];
        }
        if (!id && [self learnedPolicy]==CrowdPolicy::Planned) return _planInfo[[self planSlot]];
        if (!id) return @"Find yield highlights the actor in white and the largest observed gain in mint. Only verified gains qualify.";
    }
    if (!id) return @"Select an agent in either view to compare its decisions    ·    Amber approaches    /    Coral yields    /    Mint clears the door    ·    1 unit per cell";
    if (!_tick) return [NSString stringWithFormat:@"Agent %zu     ·     Starting layout. Step forward to compare decisions.",size_t(id)];
    const auto &a=_preview->trials[0]->decisions()[id-1];
    const auto &b=_preview->trials[1]->decisions()[id-1];
    auto speed=[](Vec d){return simulationHz*std::hypot(d.x,d.z);};
    NSString *signal=b.fallback?@"Rules fallback":!b.eligible?@"Door cleared":_model.indexOfSelectedItem>=2?@"Keep walking":
        [NSString stringWithFormat:@"Slowdown score %.1f%%    ·    Brake %.1f%%",100*b.probability,100*b.brake];
    return [NSString stringWithFormat:@"Agent %zu   ·   %@   ·   u/s   desired → requested → actual    A   %.2f → %.2f → %.2f    B   %.2f → %.2f → %.2f   ·   B loss %.1f%%",
        size_t(id),signal,speed(a.desired),speed(a.requested),speed(a.accepted),
        speed(b.desired),speed(b.requested),speed(b.accepted),100*b.forcedLoss];
}
- (void)evaluate {
    auto &e=_preview->emitter;
    for (int i=0;i<4;++i) if (!_readout[i].currentEditor)
        _readout[i].stringValue=[self parameterText:i];
    _timeline.integerValue=_tick;
    _time.stringValue=[NSString stringWithFormat:@"Tick %d / %d     %.3f s",_tick,lastTick,double(_tick)/simulationHz];
    try {
        if (_crowd) [self evaluateTrials];
        else {
            _preview->frameData=std::make_shared<const InstanceSnapshot>(evaluateParticles(e,_tick));
            const auto &particles=_preview->frameData->instances;
            auto n=std::count_if(particles.begin(),particles.end(),[](const auto &p){ return p.grounded; });
            _counts[0].stringValue=[NSString stringWithFormat:@"%zu in flight",particles.size()-n];
            _counts[1].stringValue=[NSString stringWithFormat:@"%zu grounded",size_t(n)];
        }
    } catch (const std::exception &error) {
        [self pause];
        _preview->frameData.reset();
        _preview->alternative.reset();
        _preview.needsDisplay=YES;
        _counts[0].stringValue=_counts[1].stringValue=@"";
        _find.enabled=_placeB.enabled=_place.enabled=NO;
        _status.stringValue=[NSString stringWithUTF8String:error.what()];
        return;
    }
    _preview.needsDisplay=YES;
    _find.enabled=!_badSeed && ![self needsPlan];
    _eye.enabled=!_badSeed;
    _run.hidden=_model.indexOfSelectedItem<3;
    _run.enabled=!_planner && !_badSeed;
    _run.title=_planner?@"Running…":[self needsPlan]?@"Plan":@"Replan";
    _place.enabled=_prototype && !_badSeed && _bake;
    _placeB.enabled=_place.enabled && ![self needsPlan];
    _status.textColor=ink(_badSeed?amber:muted);
    _status.stringValue=_badSeed?@"Use a whole-number seed from 0 to 18446744073709551615.":
        _crowd?[self inspection]:
        @"120 ticks/s    ·    Frictionless floor    ·    Particles pass through each other    ·    Bake saves static placements at the current tick.";
    const char *event=_badSeed?"invalid_seed":_timer?"play":"inspect";
    if (_crowd) {
        const auto policy=[self learnedPolicy];
        _log->crowd(*_preview->crowd,policy,*_preview->frameData,*_preview->trials[0],
                    *_preview->alternative,*_preview->trials[1],_preview->selected,event,
                    policy==CrowdPolicy::Planned?str(_planLogs[[self planSlot]]):std::string{});
        if (_observer.visible) [self updateObserver];
    } else _log->particles(e,*_preview->frameData,event);
    if (!_log->ok()) {
        [self pause];
        _logButton.title=@"Log !";
        _status.stringValue=@"Session log unavailable or full. Playback stopped.";
        _status.textColor=ink(amber);
        _play.enabled=_run.enabled=_place.enabled=_placeB.enabled=NO;
    }
}
- (void)change:(id)sender {
    if (_crowd) {
        _preview->vectors=_mode.selectedSegment==0;
        if (sender==_opposing) {
            if (_opposing.state && _model.indexOfSelectedItem<2) [_model selectItemAtIndex:2];
        }
        if (sender==_model) _preview->trials[1].reset();
        else if (sender!=_mode) {
            auto &c=*_preview->crowd;
            c.opposing=_opposing.state==NSControlStateValueOn;
            c.count=std::lround(_controls[0].doubleValue);
            c.speed=std::round(100*_controls[1].doubleValue)/100;
            c.gap=std::round(100*_controls[2].doubleValue)/100;
            c.radius=std::round(100*_controls[3].doubleValue)/100;
            for (auto &trial:_preview->trials) trial.reset();
        }
        [self evaluate];
        return;
    }
    auto &e=_preview->emitter;
    e.intervalTicks=_mode.selectedSegment==0?2:0;
    e.count=std::lround(_controls[0].doubleValue);
    e.gravity=std::round(100*_controls[1].doubleValue)/100;
    e.restitution=std::round(100*_controls[2].doubleValue)/100;
    e.radius=std::round(100*_controls[3].doubleValue)/100;
    [self evaluate];
}
- (NSString *)parameterText:(NSInteger)i {
    const double x=_controls[i].doubleValue;
    return i?[NSString stringWithFormat:@"%.2f",std::round(100*x)/100]:@(std::lround(x)).stringValue;
}
- (void)controlTextDidBeginEditing:(NSNotification *)notification {
    [self pause];
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
    NSTextField *field=notification.object;
    if (field==_seed) return;
    const NSInteger i=field.tag;
    if (i<0 || i>=4 || field!=_readout[i]) return;
    auto slider=_controls[i];
    // Keep the same hundredth-unit resolution as slider edits. A partial or
    // invalid value must never change the simulation, its seed or the log.
    NSString *text=[field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([text isEqualToString:[self parameterText:i]]) return;
    auto scanner=[NSScanner scannerWithString:[text stringByReplacingOccurrencesOfString:@"," withString:@"."]];
    double x=0;
    const double factor=i?100.:1.;
    if ([scanner scanDouble:&x] && scanner.atEnd && std::isfinite(x) &&
        x>=slider.minValue && x<=slider.maxValue && std::abs(x*factor-std::round(x*factor))<1e-9) {
        slider.doubleValue=x;
        [self change:slider];
    } else {
        _status.textColor=ink(amber);
        _status.stringValue=field.toolTip;
    }
    field.stringValue=[self parameterText:i];
}
- (void)controlTextDidChange:(NSNotification *)notification {
    if (notification.object!=_seed) return;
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
    auto snapshot=_crowd && sender==_placeB?_preview->alternative:_preview->frameData;
    if (!_prototype || !_bake || _badSeed || !snapshot) return;
    if (_bake(*snapshot,_crowd?_preview->crowd->radius:_preview->emitter.radius)) {
        _log->note("bake",sender==_placeB?"B":"A");
        _status.textColor=ink(mint);
        _status.stringValue=[NSString stringWithFormat:@"Baked %zu static placements at tick %d.",
                             snapshot->instances.size(),snapshot->tick];
    }
}
- (void)windowWillClose:(NSNotification *)note {
    [self pause]; [_observer orderOut:nil]; [_sound stop];
    if (_planner.running) [_planner terminate];
    _log->note("close","session window closed");
}
- (void)windowWillMiniaturize:(NSNotification *)note { [self pause]; }
@end
