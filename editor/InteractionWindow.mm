#import "InteractionWindow.h"
#import "InteractionMoment.h"
#import "InteractionSeries.h"
#import "MeetingPlayer.h"
#import "StudioIO.h"
#include "IntentPolicy.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <cmath>

using namespace studio;

namespace {
constexpr unsigned white=0xeaf1fa, grey=0xa6b7c8, teal=0x78e2c6, orange=0xffb16e;
// Four performances where the original anticipation policy lost the notice.
// Use the loaded recording, with the same timing, lengths and synthetic seed.
struct MissedNotice { MeetingTiming timing; SpeechLengths speech; bool request; };
constexpr MissedNotice misses[]={
    {{1250,1250,500,900},{2100,1600,98500064},true},
    {{600,250,500,1000},{1200,3000,99500042},false},
    {{600,250,500,1000},{2100,3000,99500073},true},
    {{1250,1250,500,900},{1550,3000,100500057},false}
};
NSColor *ink(unsigned color,double alpha=1) {
    return [NSColor colorWithSRGBRed:(color>>16)/255.0 green:((color>>8)&255)/255.0
                               blue:(color&255)/255.0 alpha:alpha];
}
NSFont *font(double size,bool bold=false) {
    return [NSFont monospacedDigitSystemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
}
void caption(NSString *s, NSPoint p, double size, unsigned color, bool bold=false) {
    auto attrs=@{NSFontAttributeName:font(size,bold), NSForegroundColorAttributeName:ink(color)};
    auto box=[s sizeWithAttributes:attrs];
    [s drawAtPoint:NSMakePoint(round(p.x-box.width/2),round(p.y-box.height/2)) withAttributes:attrs];
}
NSBezierPath *disk(NSPoint p,double r) {
    return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x-r,p.y-r,2*r,2*r)];
}
struct Plan {
    NSPoint centre;
    double scale;
    Plan(NSRect r):centre{NSMidX(r),NSMidY(r)},
        scale(std::min((r.size.height-116)/2.6,(r.size.width-225)/2.2)) {}
    NSPoint at(double x,double z) const { return {centre.x+scale*x,centre.y-scale*z}; }
    NSPoint at(const StageSeat &seat) const { return at(seat.x,seat.z); }
};
}

@interface InteractionMap : NSView
@property(nonatomic,strong) InteractionMoment *moment;
@property(nonatomic,copy) void (^pick)(NSUInteger seat);
// Nil displays the inspected snapshot. An empty array is a live quiet gap.
@property(nonatomic,copy) NSArray<NSString *> *voices;
@property(nonatomic) BOOL audioPaused;
@property(nonatomic,copy) NSString *audioListener;
@property(nonatomic) BOOL bypassDivider;
@end

@implementation InteractionMap
- (void)mouseDown:(NSEvent *)event {
    if (!_moment) return;
    Plan plan(self.bounds);
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    const auto &stage=_moment.stage;
    for (int i=0;i<int(stage.seats.size());++i) {
        auto c=plan.at(stage.seats[i]);
        if (i!=stage.speaker && std::hypot(p.x-c.x,p.y-c.y)<32) { self.pick(i); return; }
    }
}
- (void)drawRect:(NSRect)dirty {
    auto rect=self.bounds;
    [ink(0x101922) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:12 yRadius:12] fill];
    if (!_moment) return;
    const auto &stage=_moment.stage;
    const auto &sight=_moment.sight;
    Plan plan(rect);
    auto centre=plan.centre;
    [ink(0x1e343f) setFill]; [disk(centre,.875*plan.scale) fill];
    [ink(grey,.32) setStroke]; [disk(centre,.875*plan.scale) stroke];
    [ink(grey,.13) setStroke]; [disk(centre,.78*plan.scale) stroke];
    if (stage.dividerCm) {
        double w=stageScreenHalfWidth*plan.scale,h=stageScreenHalfDepth*plan.scale;
        [ink(0x79a8b0,_voices && _bypassDivider ? 0.25 : 1.) setFill];
        NSRectFill(NSMakeRect(centre.x-w,centre.y-h,2*w,2*h));
    }
    if (_voices) {
        caption(_audioPaused?@"PAUSED":@"PLAYING",{49,NSMaxY(rect)-19},11,_audioPaused?orange:teal,true);
        if (_audioListener)
            caption([NSString stringWithFormat:@"HEARING AS %@",_audioListener.uppercaseString],
                    {NSMaxX(rect)-81,NSMaxY(rect)-19},11,teal,true);
    } else {
        auto eye=plan.at(stage.seats[_moment.listener]);
        for (const auto &ray:sight.equator) {
            auto line=[NSBezierPath bezierPath];
            [line moveToPoint:eye]; [line lineToPoint:plan.at(ray.x,ray.z)];
            bool middle=&ray==&sight.centre();
            [ink(ray.hit==stage.speaker?teal:orange,middle?1:.21) setStroke];
            line.lineWidth=middle?2:1;
            [line stroke];
        }
        if (sight.centre().hit==SightRay::divider) {
            [ink(orange) setFill]; [disk(plan.at(sight.centre().x,sight.centre().z),4) fill];
        }
    }
    for (int i=0;i<int(stage.seats.size());++i) {
        const auto &seat=stage.seats[i];
        auto p=plan.at(seat);
        auto name=_moment.trace.names[i];
        bool speaking=_voices?[_voices containsObject:name]:(i==stage.speaker && !stage.silent) || i==stage.concurrent;
        bool listening=_voices?[name isEqual:_audioListener]:i==int(_moment.listener);
        NSDictionary *input=_moment.event[@"listeners"][name];
        bool heard=[input[@"heard"] boolValue], seen=[input[@"seen"] boolValue];
        if (speaking || listening) {
            auto ring=disk(p,26);
            [ink(speaking?seat.color:teal) setStroke]; ring.lineWidth=2; [ring stroke];
            if (speaking && listening) {
                auto outer=disk(p,30);
                [ink(teal) setStroke]; outer.lineWidth=2; [outer stroke];
            }
        }
        [ink(seat.color) setFill]; [disk(p,20) fill];
        caption([name substringToIndex:1],p,17,0x0c1924,true);
        const double x=p.x+(seat.x>0?66:seat.x<0?-66:0);
        const double y=p.y+(seat.z>0?-39:seat.z<0?39:0);
        caption(name,{x,y+(seat.z?0.:9.)},14,white,true);
        if (_voices && !speaking) continue;
        NSString *status=speaking?(_audioPaused?@"Paused":@"Speaking"):stage.silent?(i==stage.speaker?@"Too late":@"—"):
            [input[@"reception"] isEqual:@"interrupted"]?@"Masked":heard?(seen?@"Both":@"Heard"):(seen?@"Saw":@"Neither");
        auto color=speaking?seat.color:(heard?teal:orange);
        if (seat.z) caption(status,{p.x+78,p.y},12,color);
        else caption(status,{x,y-10},12,color);
    }
}
@end

@interface InteractionWindow () <NSWindowDelegate>
@end

@implementation InteractionWindow {
    InteractionTrace *_trace;
    InteractionComparison *_comparison;
    InteractionSeries *_series;
    NSString *_logPath;
    InteractionMoment *_moment;
    InteractionMap *_map;
    MeetingPlayer *_player;
    NSButton *_playMeeting,*_pauseMeeting,*_stopMeeting,*_fromTurn;
    NSPopUpButton *_hearAs;
    NSSegmentedControl *_audioRoute;
    NSTextField *_voiceTime,*_voiceNames,*_voiceText;
    NSString *_voiceState;
    NSPopUpButton *_logs,*_listener,*_noise,*_strategy;
    NSPopUpButton *_mara,*_bea,*_ivo,*_nico,*_requestLength,*_relayLength;
    NSPopUpButton *_ivoIntent,*_nicoIntent;
    int _speechSeed;
    NSSegmentedControl *_timeline,*_inspector,*_camera,*_policy;
    NSButton *_divider,*_preview,*_edit,*_trolley,*_copyLog;
    NSSlider *_height;
    NSTextField *_heightValue;
    NSTextField *_heading,*_signal,*_distance,*_status;
    NSTextView *_detail;
    NSSegmentedControl *_sections;
    NSView *_pages[4];
    NSButton *_hearListener,*_remember,*_nextSeed,*_copyMemory,*_freshMemory;
    NSTextField *_memoryState,*_goalHint;
    NSUInteger _preferred;
}
- (instancetype)init {
    constexpr double w=1080,h=718,right=650;
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:window])) return nil;
    window.title=@"Interaction Lab";
    window.delegate=self;
    window.releasedWhenClosed=NO;
    window.contentMinSize=NSMakeSize(1040,668);
    window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.backgroundColor=ink(0x19232e);
    [window center];
    auto v=window.contentView;
    NSView *page=nil;
    constexpr auto top=NSViewMinYMargin, side=NSViewMinXMargin, bottom=NSViewMaxYMargin;
    auto add=[&](NSView *view,double x,double y,double width,double height,NSAutoresizingMaskOptions mask) {
        view.frame=NSMakeRect(x,(page?NSHeight(page.bounds):h)-y-height,width,height);
        view.autoresizingMask=mask;
        [(page ?: v) addSubview:view];
    };
    auto label=[&](NSString *s,double x,double y,double width,double size,unsigned color,NSAutoresizingMaskOptions mask) {
        auto field=[NSTextField labelWithString:s];
        field.font=font(size,color!=grey);
        field.textColor=ink(color);
        field.lineBreakMode=NSLineBreakByTruncatingTail;
        add(field,x,y,width,22,mask);
        return field;
    };
    auto button=[&](NSString *s,SEL action,double x,double y,double width,NSAutoresizingMaskOptions mask) {
        auto b=[NSButton buttonWithTitle:s target:self action:action];
        add(b,x,y,width,32,mask);
        return b;
    };
    auto segments=[&](NSArray *titles,SEL action) {
        auto c=[NSSegmentedControl segmentedControlWithLabels:titles trackingMode:NSSegmentSwitchTrackingSelectOne
                          target:self action:action];
        c.selectedSegment=0;
        c.segmentDistribution=NSSegmentDistributionFillEqually;
        return c;
    };
    label(@"INTERACTION LAB",22,19,160,14,teal,top);
    _logs=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _logs.autoenablesItems=NO;
    _logs.target=self; _logs.action=@selector(changeLog:);
    add(_logs,188,13,308,30,top);
    button(@"Open Log…",@selector(openLog:),500,12,106,top);
    button(@"Missed report",@selector(jump:),right,12,140,top|side).tag=4;
    button(@"Relay",@selector(jump:),right+145,12,90,top|side).tag=7;
    _copyLog=button(@"Copy Log Path",@selector(copyLog:),right+263,12,144,top|side);
    _copyLog.enabled=NO;
    _timeline=segments(@[@"1  Mara",@"2  Ivo",@"3  Bea",@"4  Nico",@"5  Mara",@"6  Ivo",@"7  Bea",@"8  Nico"],@selector(refresh:));
    add(_timeline,18,48,w-36,32,top|NSViewWidthSizable);
    _playMeeting=button(@"Play Meeting",@selector(playMeeting:),18,82,134,top);
    _playMeeting.bezelColor=ink(0x157467);
    _playMeeting.toolTip=@"Hear all four voices on the simulation clock. Short lines follow the combined trial’s actions. Original shows the archived wording.";
    _pauseMeeting=button(@"Pause",@selector(pauseMeeting:),156,82,92,top);
    _pauseMeeting.toolTip=@"Pause or resume the entire mix, including overlapping speakers.";
    _stopMeeting=button(@"Stop",@selector(stopMeeting:),252,82,72,top);
    _stopMeeting.toolTip=@"Stop playback and restore the selected turn’s sight lines.";
    _playMeeting.enabled=_pauseMeeting.enabled=_stopMeeting.enabled=NO;
    _voiceTime=label(@"00.000 s",338,87,77,13,teal,top);
    _voiceTime.toolTip=@"Position in the complete meeting. The selected turn below keeps its own snapshot time.";
    label(@"Hear as",432,87,56,13,white,top);
    _hearAs=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_hearAs addItemWithTitle:@"Source stereo"];
    _hearAs.enabled=NO;
    _hearAs.target=self; _hearAs.action=@selector(audioPerspectiveChanged:);
    _hearAs.accessibilityLabel=@"Hear meeting as";
    _hearAs.toolTip=@"Stay at one seat for all eight turns, including your own voice. Source stereo plays the voices before propagation.";
    add(_hearAs,490,83,152,30,top);
    _audioRoute=segments(@[@"A  ·  Divider",@"B  ·  Bypass divider"],@selector(audioPerspectiveChanged:));
    _audioRoute.enabled=NO;
    _audioRoute.accessibilityLabel=@"Audio divider comparison";
    _audioRoute.toolTip=@"Choose a seat and enable the divider below. A uses the current divider. B removes its acoustic effect only. Both keep the same words, timing and decisions.";
    add(_audioRoute,right,82,w-right-20,32,top|NSViewWidthSizable);
    _voiceNames=label(@"Local voices",22,115,154,13,white,top);
    _voiceText=label(@"",184,115,w-363,12,grey,top|NSViewWidthSizable);
    _fromTurn=[NSButton checkboxWithTitle:@"From selected turn" target:nil action:NULL];
    _fromTurn.toolTip=@"Begin the next playback 150 ms before the selected turn. The saved WAV always contains the full meeting.";
    add(_fromTurn,w-168,114,150,24,top|side);
    _heading=label(@"",22,144,250,16,white,top);
    _hearListener=button(@"Hear listener",@selector(hearListener:),274,139,121,top);
    _hearListener.enabled=NO;
    _hearListener.toolTip=@"Use this seat for the next playback. Changing the inspected turn later keeps the listening seat fixed.";
    _listener=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _listener.target=self; _listener.action=@selector(listen:);
    _listener.toolTip=@"Inspect this seat on the selected turn. Hear as controls audio for the entire meeting.";
    add(_listener,435,140,192,30,top|side);
    _map=[InteractionMap new];
    add(_map,20,174,605,287,NSViewWidthSizable|NSViewHeightSizable);
    _map.toolTip=@"Click a listener. Both means speech was audible and at least half the head was visible.";
    __weak InteractionWindow *weak=self;
    _map.pick=^(NSUInteger seat) { [weak selectSeat:seat]; };
    _player=[MeetingPlayer new];
    _player.status=^(NSString *state,NSString *message,double seconds,NSArray<NSString *> *speakers) {
        [weak audioState:state message:message seconds:seconds speakers:speakers];
    };
    _signal=label(@"",22,473,598,14,white,bottom|NSViewWidthSizable);
    _signal.toolTip=@"The percentage measures the whole projected head. The plan shows rays at eye height only.";
    _distance=label(@"",22,496,598,12,grey,bottom|NSViewWidthSizable);
    _sections=segments(@[@"Room",@"Agents",@"Timing",@"Memory"],@selector(sectionChanged:));
    _sections.accessibilityLabel=@"Meeting setup";
    add(_sections,18,523,588,32,bottom);
    for (int i=0;i<4;++i) {
        _pages[i]=[NSView new];
        add(_pages[i],18,560,588,132,bottom);
        _pages[i].hidden=i!=0;
    }
    page=_pages[0];
    _divider=[NSButton checkboxWithTitle:@"Divider" target:self action:@selector(refresh:)];
    add(_divider,4,5,80,26,top);
    _height=[NSSlider sliderWithValue:178 minValue:90 maxValue:178 target:self action:@selector(heightChanged:)];
    _height.toolTip=@"Release to rerun all eight turns with this top edge above the floor.";
    _height.accessibilityLabel=@"Divider height in centimetres";
    _height.continuous=NO;
    add(_height,87,5,159,26,top);
    _heightValue=label(@"",254,9,59,12,white,top);
    button(@"Eye level",@selector(heightChanged:),314,2,98,top);
    _noise=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (int n=0;n<=24;++n) [_noise addItemWithTitle:[NSString stringWithFormat:@"Noise   +%d dB",n]];
    _noise.target=self; _noise.action=@selector(refresh:);
    _noise.toolTip=@"Increase the noise floor equally for every seat in all four trials.";
    add(_noise,426,3,162,30,top);
    label(@"Bea relays",4,48,100,13,white,top);
    _policy=segments(@[@"On request",@"Scheduled"],@selector(refresh:));
    _policy.toolTip=@"Bea relays a notice she holds on turn 7, either after hearing Mara ask or automatically.";
    add(_policy,104,41,245,32,top);
    _trolley=[NSButton checkboxWithTitle:@"Trolley noise at Mara’s seat" target:self action:@selector(refresh:)];
    _trolley.toolTip=@"Mask Nico’s first report at Mara’s seat with trolley noise.";
    _trolley.state=NSControlStateValueOn;
    add(_trolley,363,44,225,26,top);
    label(@"Select a listener on the map to inspect that seat’s evidence.",4,84,578,12,grey,top);
    label(@"To compare sound paths, enable the divider and choose a seat under Hear as.",4,105,578,12,grey,top);

    page=_pages[1];
    label(@"Floor policy",4,10,106,13,white,top);
    _strategy=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_strategy addItemsWithTitles:@[@"Original rules",@"Learned yielding",@"Learned requests",
                                    @"Both learned",@"Always respond",@"Always yield",
                                    @"Elapsed only",@"Predict endings",@"Give floor back"]];
    _strategy.target=self; _strategy.action=@selector(strategyChanged:);
    _strategy.toolTip=@"Give floor back checks for continuing speech after an early start. Intent shows what each observer infers. Agents shows the assigned goals.";
    _strategy.accessibilityLabel=@"Floor policy";
    add(_strategy,116,3,230,30,top);
    label(@"Private goals",4,49,106,13,white,top);
    auto intent=[&](NSString *name,double x) {
        auto popup=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        for (NSString *goal in @[@"Neutral",@"Protect turn",@"Press ahead"])
            [popup addItemWithTitle:[NSString stringWithFormat:@"%@   ·   %@",name,goal]];
        popup.target=self; popup.action=@selector(strategyChanged:);
        popup.accessibilityLabel=[name stringByAppendingString:@" private goal"];
        popup.toolTip=@"Give floor back only. This private goal changes how long the speaker needs evidence before stopping. Other agents cannot see it.";
        add(popup,x,42,230,30,top);
        return popup;
    };
    _ivoIntent=intent(@"Ivo",116); _nicoIntent=intent(@"Nico",356);
    _goalHint=label(@"",4,84,578,12,grey,top);
    label(@"Use Timing to edit each speaker’s delays, early starts and speech lengths.",4,105,578,12,grey,top);

    page=_pages[2];
    auto timing=[&](NSString *name,double x,double y,bool early) {
        auto popup=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        for (int ms=0;ms<=(early?1000:3000);ms+=50) {
            [popup addItemWithTitle:[NSString stringWithFormat:@"%@ %@   %d ms",name,early?@"early":@"delay",ms]];
            popup.lastItem.tag=ms;
        }
        popup.target=self; popup.action=@selector(timingChanged:);
        popup.toolTip=early?@"Advance the planned start. Yielding moves the entire turn later.":
                           @"Wait after the previous voice finishes at this seat.";
        popup.accessibilityLabel=[name stringByAppendingString:early?@" early start":@" response delay"];
        add(popup,x,y,194,30,top);
        return popup;
    };
    _mara=timing(@"Mara",0,3,false); _bea=timing(@"Bea",197,3,false);
    _ivo=timing(@"Ivo",0,36,true); _nico=timing(@"Nico",197,36,true);
    [self setTiming:MeetingTiming{}];
    button(@"Reset timing",@selector(resetTiming:),401,1,187,top).toolTip=@"Restore response delays and early starts only.";
    auto length=[&](NSString *name,int turn,double x,NSArray<NSNumber *> *durations) {
        auto popup=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        for (NSNumber *ms in durations) {
            [popup addItemWithTitle:[NSString stringWithFormat:@"%@ speaks   %@ ms",name,ms]];
            popup.lastItem.tag=ms.integerValue;
        }
        popup.target=self; popup.action=@selector(timingChanged:);
        popup.toolTip=[NSString stringWithFormat:@"Change %@’s speech length on turn %d while keeping the reaction delay fixed.",name,turn];
        popup.accessibilityLabel=[name stringByAppendingString:@" speech length"];
        add(popup,x,69,194,30,top);
        return popup;
    };
    _requestLength=length(@"Mara",5,0,@[@700,@1000,@1200,@1550,@2100]);
    _relayLength=length(@"Bea",7,197,@[@1100,@1600,@2000,@2350,@3000]);
    [self resetLengths];
    button(@"Reset lengths",@selector(restoreDurations:),401,67,187,top).toolTip=@"Restore both speech lengths and keep the same speech seed.";
    label(@"Turns 5–6 pair Mara with Ivo. Turns 7–8 pair Bea with Nico.",4,105,578,12,grey,top);

    page=_pages[3];
    _remember=button(@"Remember this meeting",@selector(rememberMeeting:),0,1,194,top);
    _remember.bezelColor=ink(0x157467);
    _nextSeed=button(@"Try next speech seed",@selector(nextSeed:),197,1,194,top);
    button(@"Open memory…",@selector(openMemory:),394,1,194,top);
    _copyMemory=button(@"Copy memory path",@selector(copyMemory:),0,40,194,top);
    _freshMemory=button(@"Start fresh memory",@selector(startMemory:),197,40,194,top);
    _freshMemory.toolTip=@"Leave the current series on disk and begin with a fresh prior.";
    _remember.enabled=_nextSeed.enabled=_copyMemory.enabled=_freshMemory.enabled=NO;
    _memoryState=label(@"",4,84,578,12,grey,top);
    label(@"Only Remember this meeting updates the saved series. Each seed counts once.",4,105,578,12,grey,top);

    page=nil;
    _camera=segments(@[@"Overview",@"Eye level"],@selector(refresh:));
    _camera.font=font(12);
    add(_camera,right,630,171,32,side|bottom);
    _edit=button(@"Edit Stage…",@selector(output:),right+172,630,109,side|bottom);
    _preview=button(@"Raytrace Turn",@selector(output:),right+281,630,129,side|bottom);
    _preview.bezelColor=ink(0x157467);
    _preview.toolTip=@"Freeze this turn and render a 640 × 360 preview with two CPU workers.";
    _edit.toolTip=@"Open a separate editable copy in Studio. You can save any current edits first.";
    button(@"Try overlap",@selector(tryOverlap:),right+281,662,129,side|bottom).toolTip=
        @"Use a 142 cm divider, masked report, 600 ms response and 500 ms early interruption. Follow Bea on turn 5.";
    auto replay=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:YES];
    [replay addItemWithTitle:@"Replay missed notice…"];
    for (const auto &miss:misses) {
        auto name=[NSString stringWithFormat:@"%@   ·   %d",miss.request?@"Ivo over Mara":@"Nico over Bea",miss.speech.seed];
        auto item=[replay.menu addItemWithTitle:name action:@selector(replayMiss:) keyEquivalent:@""];
        item.target=self; item.tag=miss.speech.seed;
    }
    [replay.menu addItem:NSMenuItem.separatorItem];
    auto command=[&](NSString *name,SEL action) {
        auto item=[replay.menu addItemWithTitle:name action:action keyEquivalent:@""];
        item.target=self;
    };
    command(@"Mara · Divider A/B",@selector(replayDivider:));
    [replay.menu addItem:NSMenuItem.separatorItem];
    command(@"Remember this meeting",@selector(rememberMeeting:));
    command(@"Try next speech seed",@selector(nextSeed:));
    command(@"Open memory…",@selector(openMemory:));
    command(@"Copy memory path",@selector(copyMemory:));
    command(@"Start fresh memory",@selector(startMemory:));
    replay.toolTip=@"Replay a missed notice or manage a series. Only Remember this meeting updates beliefs. Each speech seed counts once.";
    add(replay,right,663,276,30,side|bottom);
    _status=label(@"",22,696,w-44,12,grey,bottom|NSViewWidthSizable);
    _inspector=segments(@[@"Compare",@"Evidence",@"Original",@"Log",@"Timing",@"Agents",@"Intent"],@selector(inspect:));
    _inspector.font=font(11);
    _inspector.segmentDistribution=NSSegmentDistributionFillProportionally;
    add(_inspector,right,140,w-right-21,30,side|top);
    auto scroll=[NSScrollView new];
    scroll.hasVerticalScroller=YES;
    scroll.autohidesScrollers=YES;
    scroll.borderType=NSNoBorder;
    scroll.backgroundColor=ink(0x101922);
    add(scroll,right,174,w-right-20,450,side|NSViewHeightSizable);
    scroll.wantsLayer=YES;
    scroll.layer.cornerRadius=12;
    _detail=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,scroll.contentSize.width,scroll.contentSize.height)];
    _detail.drawsBackground=NO;
    _detail.editable=NO;
    _detail.textContainerInset=NSMakeSize(12,13);
    _detail.verticallyResizable=YES;
    _detail.autoresizingMask=NSViewWidthSizable;
    _detail.textContainer.widthTracksTextView=YES;
    scroll.documentView=_detail;
    [self populateLogs];
    return self;
}
- (void)selectSection:(NSInteger)section {
    if (section<0 || section>=_sections.segmentCount) return;
    _sections.selectedSegment=section;
    for (NSInteger i=0;i<_sections.segmentCount;++i) _pages[i].hidden=i!=section;
}
- (void)sectionChanged:(id)sender {
    // Navigate the existing report without altering the trial or audio clock.
    static constexpr NSInteger panel[]={0,5,4,6};
    const auto section=_sections.selectedSegment;
    if (section<0 || section>=_sections.segmentCount) return;
    [self selectSection:section];
    _inspector.selectedSegment=panel[section];
    [self inspect:nil];
}
- (void)showSection:(NSInteger)section {
    if (section<0 || section>=_sections.segmentCount) return;
    _sections.selectedSegment=section;
    [self sectionChanged:nil];
    [self showWindow:nil];
}
- (void)hearListener:(id)sender {
    if (!_moment || _hearAs.indexOfSelectedItem==NSInteger(_moment.listener)+1) return;
    [_hearAs selectItemAtIndex:_moment.listener+1];
    [self audioPerspectiveChanged:nil];
}
- (void)updateAudioRoute {
    int cm=_comparison?_comparison.settings.dividerCm:0;
    _audioRoute.enabled=_hearAs.indexOfSelectedItem>0 && cm>0;
    if (!_audioRoute.enabled) _audioRoute.selectedSegment=0;
    [_audioRoute setLabel:cm?[NSString stringWithFormat:@"A  ·  Divider %d cm",cm]:@"A  ·  Divider off" forSegment:0];
}
- (void)audioPerspectiveChanged:(id)sender {
    // Audition a different acoustic path without changing the experiment
    // or the listener attached to the inspected turn.
    [_player stop];
    [self updateAudioRoute];
    [self audioState:@"idle" message:@"" seconds:0 speakers:@[]];
}
- (void)audioState:(NSString *)state message:(NSString *)message seconds:(double)seconds
          speakers:(NSArray<NSString *> *)speakers {
    bool paused=[state isEqual:@"paused"], live=paused || [state isEqual:@"playing"];
    bool preparing=[state isEqual:@"preparing"], failed=[state isEqual:@"error"];
    NSArray *voices=live?(speakers ?: @[]):nil;
    NSString *text=message.length?message:(live?@"":@"Short lines follow the simulation. Original shows the recorded wording.");
    _voiceTime.stringValue=[NSString stringWithFormat:@"%06.3f s",seconds];
    // Avoid redrawing the map or relaying out controls on every audio tick.
    bool changed=_map.voices!=voices && ![_map.voices isEqual:voices];
    if (!changed && [_voiceState isEqual:state] && [_voiceText.toolTip isEqual:text]) return;
    _voiceState=[state copy];
    _playMeeting.enabled=_moment && !live && !preparing;
    _pauseMeeting.enabled=live;
    _pauseMeeting.title=paused?@"Resume":@"Pause";
    _stopMeeting.enabled=live || preparing;
    _voiceNames.stringValue=live?(speakers.count?[speakers componentsJoinedByString:@" + "]:@"Quiet gap"):
        preparing?@"Preparing voices…":failed?@"Audio unavailable":[state isEqual:@"finished"]?@"Finished":
        [state isEqual:@"stopped"]?@"Stopped":@"Local voices";
    _voiceNames.textColor=ink(failed || paused?orange:live?teal:white);
    _voiceText.toolTip=text;
    _voiceText.stringValue=[text stringByReplacingOccurrencesOfString:@"\n" withString:@"   /   "];
    _voiceText.textColor=ink(failed?orange:live?white:grey);
    // The player owns the clock. Changing the inspected turn or listener
    // during playback must not seek audio or overwrite the saved snapshot.
    if (_map.audioPaused!=paused || changed) {
        _map.voices=voices;
        _map.audioPaused=paused;
        _map.audioListener=live && _hearAs.indexOfSelectedItem>0?_hearAs.titleOfSelectedItem:nil;
        _map.bypassDivider=live && _audioRoute.selectedSegment==1;
        _map.toolTip=live?@"The teal listening ring stays at the chosen seat. A dim divider means its sound effect is bypassed. Click a seat to inspect a turn separately.":
            @"Click a listener. Both means speech was audible and at least half the head was visible.";
        _map.needsDisplay=YES;
    }
}
- (void)playMeeting:(id)sender {
    if (_moment && _playMeeting.enabled)
        [_player play:_comparison log:_logPath listener:_hearAs.indexOfSelectedItem-1
              bypassDivider:_audioRoute.selectedSegment==1
              fromTurn:_fromTurn.state==NSControlStateValueOn?_moment.index:0];
}
- (void)pauseMeeting:(id)sender { [_player togglePause]; }
- (void)stopMeeting:(id)sender { [_player stop]; }
- (void)windowWillClose:(NSNotification *)note { [_player stop]; }
- (void)populateLogs {
    auto base=ns((root()/"images/editor/meeting").string());
    auto paths=[[InteractionTrace recentIn:base] arrayByAddingObject:ns((root()/"editor/examples/Meeting.v1.jsonl").string())];
    // Parse only the first usable meeting. Other recordings are opened on demand.
    for (NSString *path in paths) {
        NSString *name=[path.lastPathComponent isEqual:@"Meeting.v1.jsonl"]?@"Meeting excerpt":
            path.stringByDeletingLastPathComponent.lastPathComponent;
        auto item=[[NSMenuItem alloc] initWithTitle:name
                                              action:nil keyEquivalent:@""];
        item.representedObject=path;
        [_logs.menu addItem:item];
        if (!_trace) [self loadLog:path];
    }
}
- (void)loadLog:(NSString *)path {
    NSError *error=nil;
    auto next=[InteractionTrace read:path error:&error];
    if (!next) {
        _status.stringValue=error.localizedDescription;
        if (_trace) [_logs selectItemAtIndex:[_logs indexOfItemWithRepresentedObject:_trace.path]];
        if (!_trace) _preview.enabled=_edit.enabled=NO;
        return;
    }
    _trace=next;
    // Hear as includes the speaker, unlike the turn inspector.
    if (_hearAs.numberOfItems==1) [_hearAs addItemsWithTitles:next.names];
    _hearAs.enabled=YES;
    _series=nil;
    auto i=[_logs indexOfItemWithRepresentedObject:path];
    if (i<0) {
        auto item=[[NSMenuItem alloc] initWithTitle:next.title action:nil keyEquivalent:@""];
        item.representedObject=path;
        [_logs.menu addItem:item];
        i=_logs.numberOfItems-1;
    }
    [_logs itemAtIndex:i].title=next.title;
    [_logs selectItemAtIndex:i];
    _logs.toolTip=path;
    _preview.enabled=_edit.enabled=YES;
    _timeline.selectedSegment=[next.start[@"masked"][@"turn"] intValue]-1;
    _preferred=[next.names indexOfObject:next.start[@"masked"][@"listener"]];
    if (!_comparison) _divider.state=NSControlStateValueOn;
    [self refresh:nil];
}
- (void)copyLog:(id)sender {
    if (!_logPath) return;
    NSPasteboard *board=NSPasteboard.generalPasteboard;
    [board clearContents];
    [board setString:_logPath forType:NSPasteboardTypeString];
    _status.stringValue=@"Copied the path to this comparison’s four-branch JSON log.";
}
- (void)changeLog:(id)sender { [self loadLog:_logs.selectedItem.representedObject]; }
- (void)openLog:(id)sender {
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"jsonl"];
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"images/editor/meeting").string())];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result==NSModalResponseOK) [self loadLog:panel.URL.path];
    }];
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    if (item.action==@selector(rememberMeeting:)) return _remember.enabled;
    if (item.action==@selector(nextSeed:)) return _nextSeed.enabled;
    if (item.action==@selector(copyMemory:) || item.action==@selector(startMemory:))
        return _series.meetings.count>0;
    if (item.action==@selector(openMemory:) || item.action==@selector(replayMiss:) ||
        item.action==@selector(replayDivider:)) return _trace!=nil;
    return YES;
}
- (void)showMemory:(NSString *)message {
    [self selectSection:3];
    _inspector.selectedSegment=6;
    if (_timeline.selectedSegment<4) _timeline.selectedSegment=5;
    [self refresh:nil];
    if (!_moment) return;
    _status.stringValue=message;
    _status.toolTip=_series.path;
}
- (void)rememberMeeting:(id)sender {
    if (!_moment || _comparison.settings.policy!=ConversationMode::repair) return;
    try {
        auto series=_series;
        if (!series) {
            auto folder=root()/"images/editor/interactions/memory";
            auto path=folder/("series-"+str(NSUUID.UUID.UUIDString)+".json");
            series=[[InteractionSeries alloc] initWithTrace:_trace path:ns(path.string())];
        }
        [series remember:_comparison log:_logPath];
        _series=series;
        [self showMemory:[NSString stringWithFormat:@"Remembered seed %d. Choose another replay or try the next speech seed.",_speechSeed]];
    } catch (const std::exception &e) { _status.stringValue=ns(e.what()); }
}
- (void)nextSeed:(id)sender {
    if (!_moment || _comparison.settings.policy!=ConversationMode::repair) return;
    auto used=[NSSet setWithArray:[_series.meetings valueForKey:@"seed"] ?: @[]];
    do { _speechSeed=_speechSeed==1000000000?0:_speechSeed+1; } while ([used containsObject:@(_speechSeed)]);
    [self showMemory:[NSString stringWithFormat:@"Previewing seed %d. Choose Remember this meeting to save it.",_speechSeed]];
}
- (void)openMemory:(id)sender {
    if (!_trace) return;
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"json"];
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"images/editor/interactions/memory").string())];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK) return;
        try {
            self->_series=[[InteractionSeries alloc] initWithTrace:self->_trace path:panel.URL.path];
            [self showMemory:@"Opened saved beliefs. Choose a replay and remember a new speech seed to continue."];
        } catch (const std::exception &e) { self->_status.stringValue=ns(e.what()); }
    }];
}
- (void)copyMemory:(id)sender {
    if (!_series.meetings.count) return;
    auto board=NSPasteboard.generalPasteboard;
    [board clearContents];
    [board setString:_series.path forType:NSPasteboardTypeString];
    _status.stringValue=@"Copied the path to the saved meeting series.";
}
- (void)startMemory:(id)sender {
    _series=nil;
    [self showMemory:@"The previous series stays on disk. Remember this meeting to start a new series."];
}
- (void)selectSeat:(NSUInteger)index { _preferred=index; [self refresh:nil]; }
- (void)heightChanged:(id)sender {
    _divider.state=NSControlStateValueOn;
    _height.intValue=(int)std::lround(sender==_height?_height.doubleValue:stageEyeY*100);
    [self refresh:nil];
}
- (void)listen:(id)sender { [self selectSeat:_listener.selectedItem.tag]; }
- (void)setTiming:(MeetingTiming)t {
    [_mara selectItemWithTag:t.maraMs]; [_bea selectItemWithTag:t.beaMs];
    [_ivo selectItemWithTag:t.ivoEarlyMs]; [_nico selectItemWithTag:t.nicoEarlyMs];
}
- (void)timingChanged:(id)sender {
    _inspector.selectedSegment=4;
    [self refresh:nil];
}
- (void)strategyChanged:(id)sender {
    if (_inspector.selectedSegment!=6 || _strategy.indexOfSelectedItem!=static_cast<NSInteger>(ConversationMode::repair))
        _inspector.selectedSegment=5;
    [self refresh:nil];
}
- (void)resetTiming:(id)sender {
    [self setTiming:MeetingTiming{}];
    [self timingChanged:nil];
}
- (void)setDefaultLengths {
    const SpeechLengths defaults{};
    [_requestLength selectItemWithTag:defaults.requestMs];
    [_relayLength selectItemWithTag:defaults.relayMs];
}
- (void)resetLengths {
    _speechSeed=SpeechLengths{}.seed;
    [self setDefaultLengths];
}
- (void)restoreDurations:(id)sender {
    [self setDefaultLengths];
    [self timingChanged:nil];
}
- (void)replayMiss:(NSMenuItem *)sender { [self replaySeed:sender.tag dividerTest:NO]; }
- (void)replayDivider:(id)sender { [self replaySeed:99500042 dividerTest:YES]; }
- (void)replaySeed:(NSInteger)seed dividerTest:(BOOL)hearing {
    for (const auto &miss:misses) if (miss.speech.seed==seed) {
        [_player stop];
        _fromTurn.state=hearing?NSControlStateValueOn:NSControlStateValueOff;
        _audioRoute.selectedSegment=0;
        if (hearing) [_hearAs selectItemWithTitle:@"Mara"];
        [_strategy selectItemAtIndex:static_cast<NSInteger>(hearing?ConversationMode::anticipate:ConversationMode::repair)];
        [_ivoIntent selectItemAtIndex:0]; [_nicoIntent selectItemAtIndex:0];
        [_noise selectItemAtIndex:0];
        _policy.selectedSegment=hearing?1:0;
        _trolley.state=_divider.state=NSControlStateValueOn;
        _height.intValue=hearing?178:142;
        [self setTiming:miss.timing];
        [_requestLength selectItemWithTag:miss.speech.requestMs];
        [_relayLength selectItemWithTag:miss.speech.relayMs];
        _speechSeed=miss.speech.seed;
        _timeline.selectedSegment=miss.request?4:6;
        _preferred=miss.request?2:0; // Bea hearing the question or Mara hearing the reply.
        [self selectSection:hearing?0:1];
        _inspector.selectedSegment=hearing?0:6;
        [self refresh:nil];
        [self updateAudioRoute];
        return;
    }
}
- (void)tryOverlap:(id)sender {
    [self selectSection:2];
    [_noise selectItemAtIndex:0];
    _policy.selectedSegment=0;
    _trolley.state=_divider.state=NSControlStateValueOn;
    _height.intValue=142;
    _timeline.selectedSegment=4;
    _preferred=2;
    [self setTiming:MeetingTiming{600,250,500,0}];
    [self resetLengths];
    [self timingChanged:nil];
}
- (void)jump:(NSButton *)sender {
    if (!_trace) return;
    _timeline.selectedSegment=sender.tag-1;
    [self selectSeat:[_trace.names indexOfObject:_trace.start[@"masked"][@"listener"]]];
}
- (void)refresh:(id)sender {
    const auto mode=static_cast<ConversationMode>(_strategy.indexOfSelectedItem);
    _ivoIntent.enabled=_nicoIntent.enabled=mode==ConversationMode::repair;
    _goalHint.stringValue=_ivoIntent.enabled?
        @"Agents shows assigned goals. Intent shows what observers infer from the exchange.":
        @"Choose Give floor back to vary how long each interrupter waits for evidence.";
    _copyMemory.enabled=_freshMemory.enabled=_series.meetings.count>0;
    _remember.enabled=_nextSeed.enabled=_hearListener.enabled=NO;
    _memoryState.stringValue=@"Load a meeting to inspect or save beliefs.";
    if (!_trace) return;
    try {
        FloorIntentions goals{};
        if (mode==ConversationMode::repair)
            goals={static_cast<FloorIntent>(_ivoIntent.indexOfSelectedItem),static_cast<FloorIntent>(_nicoIntent.indexOfSelectedItem)};
        InteractionSettings settings{_divider.state==NSControlStateValueOn?_height.intValue:0,
            (int)_noise.indexOfSelectedItem,_policy.selectedSegment==0,_trolley.state==NSControlStateValueOn,
            {(int)_mara.selectedTag,(int)_bea.selectedTag,(int)_ivo.selectedTag,(int)_nico.selectedTag},
            mode,{(int)_requestLength.selectedTag,(int)_relayLength.selectedTag,_speechSeed},goals};
        if (_comparison.trace!=_trace || !(_comparison.settings==settings)) {
            if (_stopMeeting.enabled) [_player stop];
            [self audioState:@"idle" message:@"" seconds:0 speakers:@[]];
            auto next=[[InteractionComparison alloc] initWithTrace:_trace settings:settings];
            _logPath=[next saveLogIn:ns((root()/"images/editor/interactions/logs").string())];
            _comparison=next;
            [self updateAudioRoute];
            _copyLog.toolTip=_logPath;
        }
        _moment=[[InteractionMoment alloc] initWithComparison:_comparison
            index:_timeline.selectedSegment listener:_preferred];
        _playMeeting.enabled=!_stopMeeting.enabled;
        _copyLog.enabled=_preview.enabled=_edit.enabled=YES;
    } catch (const std::exception &e) {
        if (_stopMeeting.enabled) [_player stop];
        _playMeeting.enabled=NO;
        _copyLog.enabled=_preview.enabled=_edit.enabled=NO;
        _map.moment=_moment=nil;
        _map.needsDisplay=YES;
        _signal.stringValue=_distance.stringValue=_detail.string=@"";
        _status.stringValue=ns(e.what());
        return;
    }
    auto m=_moment;
    _hearListener.enabled=YES;
    _hearListener.title=[@"Hear as " stringByAppendingString:m.name];
    const bool recorded=[[_series.meetings valueForKey:@"seed"] containsObject:@(_speechSeed)];
    _nextSeed.enabled=mode==ConversationMode::repair;
    _remember.enabled=_nextSeed.enabled && !recorded;
    _memoryState.stringValue=!_nextSeed.enabled?
        @"Choose Give floor back under Agents or replay a missed notice to record this seed.":
        [NSString stringWithFormat:@"%lu saved meetings    ·    Speech seed %d    ·    %@",
         _series.meetings.count,_speechSeed,recorded?@"Already remembered":@"Preview only"];
    [_listener removeAllItems];
    for (NSUInteger i=0;i<_trace.names.count;++i) {
        if (i==NSUInteger(m.stage.speaker)) continue;
        [_listener addItemWithTitle:[@"Listener  ·  " stringByAppendingString:_trace.names[i]]];
        _listener.lastItem.tag=i;
    }
    [_listener selectItemWithTag:m.listener];
    [_camera setLabel:[NSString stringWithFormat:@"%@’s view",m.name] forSegment:1];
    _map.moment=m;
    _map.needsDisplay=YES;
    _heightValue.stringValue=[NSString stringWithFormat:@"%d cm",_height.intValue];
    _heightValue.textColor=ink(m.stage.dividerCm?white:grey);
    _heading.stringValue=[NSString stringWithFormat:@"T%lu    %@  →  %@     %.3f s",m.index+1,m.turn[@"speaker"],
                          m.name,SimulationClock::seconds(SimulationClock::ticks(m.stageTick))];
    const auto &s=m.sight;
    const auto &ray=s.centre();
    NSDictionary *input=m.event[@"listeners"][m.name];
    bool heard=[input[@"heard"] boolValue];
    bool interrupted=[input[@"reception"] isEqual:@"interrupted"];
    _signal.stringValue=m.stage.silent?@"No speech. The next speaker took the floor before this response.":
        [NSString stringWithFormat:@"Head visible  %.1f%%      ·      %@  %+.2f dB SNR      ·      Rule  %@",
        100.*s.visible/s.samples,heard?@"Heard":interrupted?@"Interrupted":@"Missed",
        [input[@"snrDb"] doubleValue],m.after[@"recommendation"]];
    _distance.stringValue=[NSString stringWithFormat:@"%d of %d rays reach the head. Centre ray hits %@ at %.3f m.",
        s.visible,s.samples,ray.hit==SightRay::divider?@"the divider":_trace.names[ray.hit],ray.distance];
    _status.stringValue=[NSString stringWithFormat:@"120 Hz    ·    Synthetic speech seed %d    ·    Both means heard and seen. Masked means overlap prevented reception.",_speechSeed];
    _status.toolTip=nil;
    [self inspect:nil];
}
- (void)inspect:(id)sender {
    auto m=_moment;
    if (!m) return;
    auto text=[NSMutableAttributedString new];
    auto line=[&](NSString *s,unsigned color=white,double size=13,bool bold=false) {
        auto style=[NSMutableParagraphStyle new];
        style.paragraphSpacing=5;
        style.lineSpacing=2;
        [text appendAttributedString:[[NSAttributedString alloc] initWithString:[s stringByAppendingString:@"\n"]
            attributes:@{NSFontAttributeName:font(size,bold),NSForegroundColorAttributeName:ink(color),
                         NSParagraphStyleAttributeName:style}]];
    };
    auto title=[&](NSString *s) { line(s,teal,12,true); };
    if (_inspector.selectedSegment==6) {
        // Post-exchange estimates only. The experimenter's goal settings
        // and private repair checks belong to the separate Agents panel.
        NSDictionary *branch=_comparison.report[@"branches"][@"both"];
        int turn=m.index<6?6:8;
        NSString *actor=branch[@"turns"][turn-1][@"speaker"];
        NSDictionary *labels=@{@"neutral":@"Neutral",@"protect":@"Protect turn",@"press":@"Press ahead"};
        // Completed meetings are an analyst view, separate from the
        // current preview. No history enters the selected tick or export.
        NSArray *meetings=_series.meetings;
        if (meetings.count && m.index>=4) {
            NSDictionary *last=meetings.lastObject;
            title([NSString stringWithFormat:@"SAVED MEMORY    /    %lu COMPLETED    ·    %@",meetings.count,actor.uppercaseString]);
            line([NSString stringWithFormat:@"Last seed %@    ·    Neutral / Protect / Press",last[@"seed"]],grey,12);
            for (NSDictionary *estimate in last[@"estimates"]) {
                if (![estimate[@"actor"] isEqual:actor]) continue;
                NSString *seat=estimate[@"seat"];
                bool selected=[seat isEqual:m.name];
                NSDictionary *p=estimate[@"posterior"];
                NSString *source=![estimate[@"updated"] boolValue]?@"Prior only":
                    [estimate[@"behavior"] isEqual:@"continued"]?@"Still talking":@"Observed stop";
                line([NSString stringWithFormat:@"%@    %.1f%% / %.1f%% / %.1f%%    ·    %@",seat,
                    100*[p[@"neutral"] doubleValue],100*[p[@"protect"] doubleValue],100*[p[@"press"] doubleValue],
                    source],
                    selected?teal:white,12,selected);
            }
            if (meetings.count>1 && ![actor isEqual:m.name]) {
                auto trail=[NSMutableArray array];
                for (NSUInteger i=meetings.count-std::min<NSUInteger>(4,meetings.count);i<meetings.count;++i) {
                    for (NSDictionary *e in meetings[i][@"estimates"]) {
                        if (![e[@"actor"] isEqual:actor] || ![e[@"seat"] isEqual:m.name]) continue;
                        [trail addObject:[NSString stringWithFormat:@"%@ %.1f%%%@",
                            labels[e[@"choice"]] ?: @"Uncertain",
                            100*[e[@"confidence"] doubleValue], [e[@"updated"] boolValue]?@"":@" (prior)"]];
                    }
                }
                line([NSString stringWithFormat:@"%@’s recent estimates    %@",m.name,[trail componentsJoinedByString:@" → "]],teal,12);
            }
            line(@"A strong belief can carry over from earlier meetings. Still talking gives only a lower bound on the overlap.",grey,12);
        }
        if (_comparison.settings.policy!=ConversationMode::repair || m.index<4) {
            title(@"OBSERVER ESTIMATES");
            line(@"Choose Replay missed notice… to inspect one of the four exchanges.");
            line(@"For a custom test, select Give floor back. Turns 5–6 show estimates about Ivo. Turns 7–8 show estimates about Nico.",grey,12);
        } else {
            NSString *prior=branch[@"turns"][turn-2][@"speaker"];
            title([NSString stringWithFormat:@"AFTER T%d–%d    /    SINGLE MEETING    ·    SEED %d",turn-1,turn,_speechSeed]);
            line([NSString stringWithFormat:@"How did %@ handle %@’s turn?",actor,prior],white,16,true);
            if (!meetings.count)
                line(@"Use Replay missed notice… → Remember this meeting to follow beliefs across meetings.",grey,12);
            NSDictionary *cues=@{@"sight":@"seen",@"voice":@"heard",@"self":@"own voice",@"none":@"no cue"};
            for (NSDictionary *d in branch[@"inferences"]) {
                if ([d[@"turn"] intValue]!=turn) continue;
                NSString *seat=d[@"seat"], *choice=labels[d[@"choice"]];
                bool selected=[seat isEqual:m.name];
                line([NSString stringWithFormat:@"%@    ·    %@    ·    %@ %.1f%%",seat,choice ?: @"Uncertain",
                    choice?@"Confidence":@"Top estimate",100*[d[@"confidence"] doubleValue]],
                    selected?teal:choice?white:orange,14,true);
                NSDictionary *p=d[@"probabilities"];
                line([NSString stringWithFormat:@"Neutral %.1f%%     Protect %.1f%%     Press %.1f%%",
                    100*[p[@"neutral"] doubleValue],100*[p[@"protect"] doubleValue],100*[p[@"press"] doubleValue]],white,12);
                bool enough=![d[@"behavior"] isEqual:@"insufficient"];
                NSString *action=[d[@"behavior"] isEqual:@"stopped"]?@"stopped":@"kept speaking";
                line(enough?[NSString stringWithFormat:@"%.1f ms of overlap    ·    %@ %@",
                      [d[@"overlap"] doubleValue]/SimulationClock::perMs,actor,action]:@"Too little observable overlap to update.",grey,12);
                line([NSString stringWithFormat:@"%@ %@    ·    %@ %@",prior,cues[d[@"incumbentCue"]],actor,cues[d[@"actorCue"]]],grey,12);
            }
            line([NSString stringWithFormat:@"A prediction requires at least %.0f%% confidence and %d training examples for that behavior.",
                100*intent::confidenceThreshold,intent::minimumSupport],grey,12);
            line(@"These observers share one event. Their estimates are correlated. Open Agents to compare with the assigned goal.",grey,12);
        }
    } else if (_inspector.selectedSegment==5) {
        NSDictionary *test=_comparison.report[@"branches"][@"both"];
        const auto mode=_comparison.settings.policy;
        bool repairing=mode==ConversationMode::repair;
        bool predicting=mode==ConversationMode::elapsed || mode==ConversationMode::anticipate;
        NSDictionary *control=_comparison.report[repairing?@"anticipationControl":predicting?@"yieldControl":@"policyControl"];
        auto ms=[](NSNumber *t) {return t.doubleValue/SimulationClock::perMs;};
        title([NSString stringWithFormat:@"%@  →  %@",repairing?@"PREDICT ENDINGS":predicting?@"ALWAYS YIELD":@"ORIGINAL RULES",
               _strategy.titleOfSelectedItem.uppercaseString]);
        for (NSString *name in _trace.names) {
            NSString *a=control[@"turns"][7][@"states"][name][@"recommendation"];
            NSString *b=test[@"turns"][7][@"states"][name][@"recommendation"];
            bool changed=![a isEqual:b];
            line([NSString stringWithFormat:@"%@     %@  →  %@",name,a,b],changed?orange:white,14,changed);
        }
        auto duration=[&](NSDictionary *branch) {
            double end=0;
            for (NSDictionary *turn in branch[@"turns"]) end=std::max(end,ms(turn[@"end"]));
            return end;
        };
        double before=duration(control), after=duration(test);
        line([NSString stringWithFormat:@"Meeting    %.3f → %.3f s    ·    %+.1f ms",before/1000,after/1000,after-before],grey,12);
        if (repairing) {
            title(@"PRIVATE GOALS    /    EXPERIMENTER VIEW");
            line(@"Each speaker knows only their own goal. It sets how long strong evidence must continue before they stop.",grey,12);
            NSDictionary *goals=_comparison.report[@"settings"][@"intentions"];
            NSDictionary *reasons=@{@"noEarlyStart":@"No early start.",@"noLocalCue":@"No continuing cue.",
                @"unconfirmed":@"Continuation unconfirmed.",@"continued":@"Kept speaking.",@"returned":@"Gave the floor back."};
            for (NSDictionary *r in test[@"repairs"]) {
                NSString *seat=r[@"seat"];
                bool gaveBack=[r[@"returned"] boolValue];
                const auto &intents=_comparison.settings.intentions;
                int delay=confirmationMs([seat isEqual:@"Ivo"]?intents.ivo:intents.nico);
                line([NSString stringWithFormat:@"T%@    %@    ·    %@  %d ms    ·    %@",r[@"turn"],seat,goals[seat],delay,reasons[r[@"reason"]]],
                     gaveBack?teal:[r[@"detected"] boolValue]?orange:white,13,true);
                if ([r[@"detected"] boolValue]) {
                    double start=ms(test[@"turns"][[r[@"turn"] intValue]-1][@"start"]);
                    line([NSString stringWithFormat:@"Noticed after %.1f ms    ·    %lu checks",
                          ms(r[@"detectedAt"])-start,[r[@"checks"] count]],grey,12);
                    if (gaveBack)
                        line([NSString stringWithFormat:@"Stopped after %.1f ms    ·    paused %.1f ms",
                              ms(r[@"stoppedAt"])-start,ms(r[@"resumedAt"])-ms(r[@"stoppedAt"])],grey,12);
                }
            }
        }
        NSDictionary *labels=@{@"ask":@"asks for a repeat",@"skip":@"passes on a repeat",@"noCue":@"misses all cues",
            @"scheduled":@"leaves the relay to Bea",@"understood":@"understands directly",@"floorLost":@"loses the floor",
            @"start":@"starts on time",@"yield":@"yields",@"anticipate":@"anticipates the end"};
        for (NSDictionary *d in test[@"decisions"]) {
            NSString *score=d[@"score"]==NSNull.null?@"":[NSString stringWithFormat:@"   %.3f",[d[@"score"] doubleValue]];
            title([NSString stringWithFormat:@"T%@    %@ %@    ·    %@%@",d[@"turn"],d[@"seat"],labels[d[@"choice"]],d[@"controller"],score]);
            NSString *cues=[d[@"audible"] boolValue]?([d[@"visible"] boolValue]?@"Voice and sight":@"Voice only"):
                                                ([d[@"visible"] boolValue]?@"Sight only":@"No cue");
            if ([d[@"kind"] isEqual:@"repeat"])
                line([NSString stringWithFormat:@"%@    ·    %@ of %@ earlier lines understood",cues,d[@"priorHits"],d[@"priorCues"]],white,12);
            else {
                line([NSString stringWithFormat:@"%@    ·    %.0f ms elapsed    ·    %.1f ms wait",cues,ms(d[@"elapsed"]),ms(d[@"waited"])],white,12);
                NSArray *checks=d[@"endingChecks"];
                NSDictionary *last=checks.lastObject;
                if (last) {
                    bool ended=[last[@"endedWithinHorizon"] boolValue];
                    line([NSString stringWithFormat:@"Check %lu    ·    score %.3f    ·    ended within %d ms? %@",
                          checks.count,[last[@"score"] doubleValue],horizonMs,ended?@"Yes":@"No"],
                         [last[@"confirmed"] boolValue] && !ended?orange:grey,12);
                    int prior=[d[@"turn"] intValue]-2;
                    NSString *seat=prior==4?@"Bea":@"Mara";
                    NSDictionary *a=control[@"turns"][prior][@"listeners"][seat], *b=test[@"turns"][prior][@"listeners"][seat];
                    line([NSString stringWithFormat:@"Overlap at %@’s seat    %.1f → %.1f ms",seat,ms(a[@"overlap"]),ms(b[@"overlap"])],
                         [b[@"reception"] isEqual:@"interrupted"]?orange:grey,12);
                }
            }
        }
        title(@"DRILLING NOTICE    /    MARA");
        for (NSDictionary *b in @[control,test]) {
            bool hasNotice=[b[@"turns"][7][@"states"][@"Mara"][@"sources"] containsObject:@"notice"];
            line([NSString stringWithFormat:@"%@    ·    %@    ·    %@",b[@"policy"],
                [b[@"requested"] boolValue]?([b[@"requestReceived"] boolValue]?@"request heard":@"request missed"):@"no request",
                hasNotice?@"notice received":@"notice missing"],hasNotice?white:orange,12);
        }
        if (predicting || repairing)
            line([NSString stringWithFormat:@"After %d ms of speech, the latest two checks must reach %.2f then %.2f, %d ms apart. A falling score keeps the speaker waiting.",
                minimumSpeechMs,endingThreshold,confirmationThreshold,checkIntervalMs],grey,12);
        else line(@"A network score above 0.5 favors acting. Final venue choices use the evidence rules. Archived ballots stay fixed.",grey,12);
    } else if (_inspector.selectedSegment==4) {
        NSDictionary *both=_comparison.report[@"branches"][@"both"];
        NSDictionary *control=_comparison.report[@"timingControl"][@"both"];
        title(@"FINAL RULE CHOICES    /    DEFAULT  →  TEST");
        for (NSString *name in _trace.names) {
            NSString *a=control[@"turns"][7][@"states"][name][@"recommendation"];
            NSString *b=both[@"turns"][7][@"states"][name][@"recommendation"];
            bool changed=![a isEqual:b];
            line([NSString stringWithFormat:@"%@     %@  →  %@",name,a,b],changed?orange:white,14,changed);
        }
        line(@"Same room and relay rule. Default responses take 250 ms and no speaker starts early.",grey,12);
        title([NSString stringWithFormat:@"TURN %lu    /    %@  →  %@",m.index+1,m.turn[@"speaker"],m.name]);
        auto seconds=[](NSNumber *t) {return SimulationClock::seconds(t.longLongValue);};
        NSDictionary *input=m.event[@"listeners"][m.name];
        if (m.stage.silent) {
            line([NSString stringWithFormat:@"Ready at %.3f s. Lost the floor at %.3f s.",
                seconds(m.event[@"ready"]),seconds(m.event[@"deadline"])],orange);
        } else {
            line([NSString stringWithFormat:@"Speech     %.3f – %.3f s      ·      Stage tick %d",
                seconds(m.event[@"start"]),seconds(m.event[@"end"]),m.stageTick]);
            line([NSString stringWithFormat:@"At %@’s seat     %.4f – %.4f s",m.name,
                seconds(input[@"arrival"]),seconds(input[@"lastSound"])]);
            if (m.event[@"pauseStart"]!=NSNull.null)
                line([NSString stringWithFormat:@"Floor returned    %.3f – %.3f s    ·    %.3f s spoken",
                    seconds(m.event[@"pauseStart"]),seconds(m.event[@"resume"]),seconds(m.event[@"spokenUnits"])],teal,12);
            double duration=seconds(m.event[@"spokenUnits"]);
            line([NSString stringWithFormat:@"Clear   %.1f%%      ·      Processed at %.4f s",
                100*seconds(input[@"clear"])/duration,seconds(input[@"perception"])],
                [input[@"heard"] boolValue]?teal:orange);
        }
        title(@"REQUEST AND RELAY    /    TEST");
        for (int i:{4,6}) {
            NSDictionary *event=both[@"turns"][i];
            NSString *target=i==4?@"Bea":@"Mara";
            NSDictionary *ear=event[@"listeners"][target];
            bool sent=[both[i==4?@"requested":@"relayed"] boolValue];
            NSString *state=!sent?([event[@"spoken"] boolValue]?@"not sent":@"lost the floor"):
                [ear[@"heard"] boolValue]?@"heard":[ear[@"reception"] isEqual:@"interrupted"]?@"interrupted":@"too quiet";
            line([NSString stringWithFormat:@"%@  →  %@      %@",event[@"speaker"],target,state],
                 sent && [ear[@"heard"] boolValue]?teal:orange,13,true);
            if (sent && [ear[@"overlap"] longLongValue]) {
                int other=[ear[@"overlapTurn"] intValue]-1;
                line([NSString stringWithFormat:@"%.1f ms of overlap with %@ at %@’s seat",
                    1000*seconds(ear[@"overlap"]),both[@"turns"][other][@"speaker"],target],grey,12);
            }
        }
        line(@"Synthetic speech windows. Each message requires at least 80% clear time.",grey,12);
    } else if (_inspector.selectedSegment==0) {
        NSDictionary *baseline=[_comparison turnAt:m.index branch:@"open"];
        NSDictionary *a=baseline[@"listeners"][m.name], *b=m.event[@"listeners"][m.name];
        title([NSString stringWithFormat:@"TURN %lu    /    OPEN  →  TEST    /    %@",m.index+1,m.name.uppercaseString]);
        line([NSString stringWithFormat:@"%@  →  %@",baseline[@"states"][m.name][@"recommendation"],
            m.after[@"recommendation"]],white,17,true);
        auto fraction=[](NSDictionary *p){return 100.*[p[@"visible"] doubleValue]/[p[@"samples"] intValue];};
        line([NSString stringWithFormat:@"Head     %.1f%%  →  %.1f%%     ·     cue at 50%%",fraction(a),fraction(b)]);
        line(m.stage.silent?@"No speech in this slot.":[NSString stringWithFormat:@"Solo SNR     %+.2f  →  %+.2f dB     ·     cutoff %.1f dB",
            [a[@"snrDb"] doubleValue],[b[@"snrDb"] doubleValue],[_trace.start[@"hearing_threshold_db"] doubleValue]]);
        NSString *route=@{@"direct":@"Direct path",@"side":@"Around the side",@"top":@"Over the top"}[b[@"path"]];
        line([NSString stringWithFormat:@"%@    ·    %.2f dB loss    ·    %.2f ms",
            route,[b[@"lossDb"] doubleValue],[b[@"pathTimeMs"] doubleValue]],grey,12);
        title(@"FINAL RULE CHOICES    /    TURN 8");
        auto row=[&](NSString *s,unsigned color) {
            [text appendAttributedString:[[NSAttributedString alloc] initWithString:[s stringByAppendingString:@"\n"]
                attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular],
                             NSForegroundColorAttributeName:ink(color)}]];
        };
        row(@"           Mara    Ivo     Bea     Nico",grey);
        NSArray *legs=@[@"open",@"soundOnly",@"sightOnly",@"both"];
        NSArray *labels=@[@"Open",@"Sound only",@"Sight only",@"Both"];
        for (NSUInteger i=0;i<legs.count;++i) {
            NSDictionary *end=[_comparison turnAt:_trace.turns.count-1 branch:legs[i]];
            auto result=[NSMutableString stringWithString:[labels[i] stringByPaddingToLength:11 withString:@" " startingAtIndex:0]];
            for (NSString *seat in _trace.names) {
                NSString *choice=end[@"states"][seat][@"recommendation"];
                [result appendString:[choice stringByPaddingToLength:8 withString:@" " startingAtIndex:0]];
            }
            row(result,i==3?teal:white);
        }
        title(@"\nCLARIFICATION    /    BOTH CHANNELS");
        NSDictionary *branch=_comparison.report[@"branches"][@"both"];
        NSString *report=[_comparison turnAt:3 branch:@"both"][@"action"];
        line([report isEqual:@"heardReport"]?@"4    Mara hears Nico directly.":
             [report isEqual:@"noticedMiss"]?@"4    Mara sees Nico speak and misses his words.":
             [report isEqual:@"heardVoice"]?@"4    Mara detects Nico’s voice without catching his words.":
             @"4    Mara misses the words and has no visual cue.");
        line(![branch[@"turns"][4][@"spoken"] boolValue]?@"5    Ivo starts before Mara can respond.":
             [branch[@"requested"] boolValue]?([branch[@"requestReceived"] boolValue]?
             @"5    Mara asks for a repeat. Bea hears her.":@"5    Mara asks, but Bea misses her request."):
             @"5    Mara makes no request.");
        NSString *response=[_comparison turnAt:6 branch:@"both"][@"action"];
        if ([response isEqual:@"relay"]) {
            NSDictionary *receipt=[_comparison turnAt:6 branch:@"both"][@"listeners"][@"Mara"];
            NSString *outcome=@{@"added":@"Mara learns about drilling.",@"duplicate":@"Mara already knows.",
                                @"missed":@"Mara misses it."}[receipt[@"evidence"]];
            line([NSString stringWithFormat:@"7    Bea relays the notice. %@",outcome]);
        } else line([response isEqual:@"floorLost"]?@"7    Nico starts before Bea can respond.":
                    [response isEqual:@"noSource"]?@"7    Bea has no notice to share.":
                    @"7    No request reached Bea. She keeps the notice.");
        line(@"Only the indicated channels use the divider. All trials share the same background noise and relay rule.",grey,12);
    } else if (_inspector.selectedSegment==2) {
        title([NSString stringWithFormat:@"%@    /    RECORDED SPEECH", [m.turn[@"speaker"] uppercaseString]]);
        line([NSString stringWithFormat:@"“%@”",m.turn[@"say"]],white,14);
        NSString *when=@{@"initial":@"initial",@"round1":@"after round 1",@"final":@"final"}[m.ballot];
        line([NSString stringWithFormat:@"%@’s recorded ballot (%@)    %@",m.name,when,m.vote]);
        if (m.unstable) line(@"The two option orders gave different answers.",orange,12);
        line(@"Original model output. The offline trials recompute rule choices from evidence alone.",grey,12);
        title([NSString stringWithFormat:@"%@    /    RECORDED OBSERVATION", [m.turn[@"speaker"] uppercaseString]]);
        line(_trace.requests[m.index][@"observation"]);
    } else if (_inspector.selectedSegment==3) {
        auto data=[NSJSONSerialization dataWithJSONObject:[m recordFromEyes:_camera.selectedSegment==1]
            options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
        auto s=[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        [text appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:@{
            NSFontAttributeName:[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular],
            NSForegroundColorAttributeName:ink(white)}]];
    } else {
        title(@"EVIDENCE    /    BOTH CHANNELS");
        if (![m.event[@"cards"] count]) line(@"No card was shared on this turn.",grey);
        for (NSString *key in m.event[@"cards"]) {
            NSDictionary *source=_trace.start[@"sources"][key];
            NSString *status=m.event[@"listeners"][m.name][@"evidence"];
            bool added=[status isEqual:@"added"];
            line([NSString stringWithFormat:@"%@   ·   %.0f%% reliable   ·   %@",source[@"label"],
                100*[source[@"reliability"] doubleValue],status],added?teal:orange,13,true);
            line(source[@"claim"]);
        }
        title([NSString stringWithFormat:@"%@    /    BEFORE  →  AFTER",m.name.uppercaseString]);
        for (NSString *fact in @[@"guests",@"garden_seats",@"atrium_seats",@"garden_quiet",@"atrium_quiet"]) {
            double a=[m.before[@"probabilities"][fact] doubleValue]*100;
            double b=[m.after[@"probabilities"][fact] doubleValue]*100;
            NSString *label=@{@"guests":@"60 guests",@"garden_seats":@"80 garden seats",@"atrium_seats":@"70 atrium seats",
                         @"garden_quiet":@"Quiet garden",@"atrium_quiet":@"Quiet atrium"}[fact];
            line([NSString stringWithFormat:@"%@     %.1f%%  →  %.1f%%",label,a,b],a==b?grey:teal,13,a!=b);
        }
        line([NSString stringWithFormat:@"Rule at %.0f%%    %@  →  %@",[_trace.start[@"threshold"] doubleValue]*100,
            m.before[@"recommendation"],m.after[@"recommendation"]],white,14,true);
        title(@"SOURCES HELD AFTER THIS TURN");
        for (NSString *key in m.after[@"sources"]) {
            NSDictionary *source=_trace.start[@"sources"][key];
            line([NSString stringWithFormat:@"%@   ·   %.0f%%   ·   %@",source[@"label"],
                 100*[source[@"reliability"] doubleValue],source[@"claim"]],grey,12);
        }
    }
    [_detail.textStorage setAttributedString:text];
    [_detail scrollRangeToVisible:NSMakeRange(0,0)];
}
- (void)output:(NSButton *)sender {
    if (!_moment) return;
    try {
        auto folder=ns((root()/"images/editor/interactions").string());
        auto file=[_moment saveIn:folder fromEyes:_camera.selectedSegment==1];
        _status.stringValue=[NSString stringWithFormat:@"Saved %@  ·  %@",file.lastPathComponent,
                             file.stringByDeletingLastPathComponent.lastPathComponent];
        _status.toolTip=file;
        if (sender==_preview) self.renderStage(file);
        else self.openStage(file);
    } catch (const std::exception &e) { _status.stringValue=ns(e.what()); }
}
@end
