#import "InteractionWindow.h"
#import "InteractionMoment.h"
#import "StudioIO.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <cmath>

using namespace studio;

namespace {
constexpr unsigned white=0xeaf1fa, grey=0xa6b7c8, teal=0x78e2c6, orange=0xffb16e;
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
        [ink(0x79a8b0) setFill];
        NSRectFill(NSMakeRect(centre.x-w,centre.y-h,2*w,2*h));
    }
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
    for (int i=0;i<int(stage.seats.size());++i) {
        const auto &seat=stage.seats[i];
        auto p=plan.at(seat);
        auto name=_moment.trace.names[i];
        bool speaking=i==stage.speaker, listening=i==int(_moment.listener);
        bool heard=[_moment.turn[@"heard"] containsObject:name];
        if (speaking || listening) {
            auto ring=disk(p,26);
            [ink(speaking?seat.color:teal) setStroke]; ring.lineWidth=2; [ring stroke];
        }
        [ink(seat.color) setFill]; [disk(p,20) fill];
        caption([name substringToIndex:1],p,17,0x0c1924,true);
        const double x=p.x+(seat.x>0?66:seat.x<0?-66:0);
        const double y=p.y+(seat.z>0?-39:seat.z<0?39:0);
        caption(name,{x,y+(seat.z?0.:9.)},14,white,true);
        NSString *status=speaking?@"Speaking":(heard?@"Heard":@"Missed");
        auto color=speaking?seat.color:(heard?teal:orange);
        if (seat.z) caption(status,{p.x+78,p.y},12,color);
        else caption(status,{x,y-10},12,color);
    }
}
@end

@implementation InteractionWindow {
    InteractionTrace *_trace;
    InteractionMoment *_moment;
    InteractionMap *_map;
    NSPopUpButton *_logs,*_listener;
    NSSegmentedControl *_timeline,*_inspector,*_camera;
    NSButton *_divider,*_preview,*_edit;
    NSSlider *_height;
    NSTextField *_heightValue;
    NSTextField *_heading,*_signal,*_distance,*_status;
    NSTextView *_detail;
    NSUInteger _preferred;
}
- (instancetype)init {
    constexpr double w=1080,h=676,right=650;
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:window])) return nil;
    window.title=@"Interaction Lab";
    window.releasedWhenClosed=NO;
    window.contentMinSize=NSMakeSize(1040,626);
    window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.backgroundColor=ink(0x19232e);
    [window center];
    auto v=window.contentView;
    constexpr auto top=NSViewMinYMargin, side=NSViewMinXMargin, bottom=NSViewMaxYMargin;
    auto add=[&](NSView *view,double x,double y,double width,double height,NSAutoresizingMaskOptions mask) {
        view.frame=NSMakeRect(x,h-y-height,width,height);
        view.autoresizingMask=mask;
        [v addSubview:view];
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
    label(@"INTERACTION LAB",22,19,180,14,teal,top);
    _logs=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _logs.autoenablesItems=NO;
    _logs.target=self; _logs.action=@selector(changeLog:);
    add(_logs,188,13,318,30,top);
    button(@"Open Log…",@selector(openLog:),510,12,106,top);
    button(@"Missed report",@selector(jump:),right,12,140,top|side).tag=4;
    button(@"Relay",@selector(jump:),right+145,12,90,top|side).tag=7;
    label(@"Offline replay",right+286,20,118,12,grey,top|side);
    _timeline=segments(@[@"1  Mara",@"2  Ivo",@"3  Bea",@"4  Nico",@"5  Mara",@"6  Ivo",@"7  Bea",@"8  Nico"],@selector(refresh:));
    add(_timeline,18,56,w-36,32,top|NSViewWidthSizable);
    _heading=label(@"",22,106,354,17,white,top);
    _listener=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _listener.target=self; _listener.action=@selector(listen:);
    add(_listener,435,101,192,30,top|side);
    _map=[InteractionMap new];
    add(_map,20,139,605,355,NSViewWidthSizable|NSViewHeightSizable);
    _map.toolTip=@"Click any listener to inspect their experience of this turn.";
    __weak InteractionWindow *weak=self;
    _map.pick=^(NSUInteger seat) { [weak selectSeat:seat]; };
    _signal=label(@"",22,506,598,14,white,bottom|NSViewWidthSizable);
    _signal.toolTip=@"The percentage measures the whole projected head. The plan shows rays at eye height only.";
    _distance=label(@"",22,529,598,12,grey,bottom|NSViewWidthSizable);
    _divider=[NSButton checkboxWithTitle:@"Divider" target:self action:@selector(refresh:)];
    add(_divider,22,560,86,26,bottom);
    _height=[NSSlider sliderWithValue:178 minValue:90 maxValue:178 target:self action:@selector(heightChanged:)];
    _height.toolTip=@"Top edge above the floor in centimetres. Hearing and votes stay fixed.";
    add(_height,110,560,166,26,bottom);
    _heightValue=label(@"",284,564,61,12,white,bottom);
    button(@"Eye level",@selector(heightChanged:),348,557,90,bottom);
    label(@"Sound and votes stay fixed.",445,564,180,12,grey,bottom);
    _camera=segments(@[@"Overview",@"Eye level"],@selector(refresh:));
    add(_camera,18,596,227,32,bottom);
    _edit=button(@"Edit Stage…",@selector(output:),263,595,135,bottom);
    _preview=button(@"Raytrace Turn",@selector(output:),404,595,178,bottom);
    _preview.bezelColor=ink(0x157467);
    _preview.toolTip=@"Freeze this turn and render a 640 × 360 preview with two CPU workers.";
    _edit.toolTip=@"Open a separate editable copy in Studio. You can save any current edits first.";
    _status=label(@"",22,638,w-50,12,grey,bottom|NSViewWidthSizable);
    _inspector=segments(@[@"Evidence",@"Speaker input",@"Event log"],@selector(inspect:));
    add(_inspector,right,101,w-right-21,30,side|top);
    auto scroll=[NSScrollView new];
    scroll.hasVerticalScroller=YES;
    scroll.autohidesScrollers=YES;
    scroll.borderType=NSNoBorder;
    scroll.backgroundColor=ink(0x101922);
    add(scroll,right,139,w-right-20,485,side|NSViewHeightSizable);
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
    _divider.state=NSControlStateValueOff;
    [self refresh:nil];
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
- (void)selectSeat:(NSUInteger)index { _preferred=index; [self refresh:nil]; }
- (void)heightChanged:(id)sender {
    _divider.state=NSControlStateValueOn;
    _height.intValue=(int)std::lround(sender==_height?_height.doubleValue:stageEyeY*100);
    [self refresh:nil];
}
- (void)listen:(id)sender { [self selectSeat:_listener.selectedItem.tag]; }
- (void)jump:(NSButton *)sender {
    if (!_trace) return;
    _timeline.selectedSegment=sender.tag-1;
    [self selectSeat:[_trace.names indexOfObject:_trace.start[@"masked"][@"listener"]]];
}
- (void)refresh:(id)sender {
    if (!_trace) return;
    try {
        _moment=[[InteractionMoment alloc] initWithTrace:_trace index:_timeline.selectedSegment
            listener:_preferred dividerCm:_divider.state==NSControlStateValueOn?_height.intValue:0];
    } catch (const std::exception &e) {
        _status.stringValue=ns(e.what());
        return;
    }
    auto m=_moment;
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
    _heading.stringValue=[NSString stringWithFormat:@"Turn %lu    %@   →   %@",m.index+1,m.turn[@"speaker"],m.name];
    const auto &s=m.sight;
    const auto &ray=s.centre();
    bool heard=[m.turn[@"heard"] containsObject:m.name];
    _signal.stringValue=[NSString stringWithFormat:@"Head visible  %.1f%%      ·      %@  %+.2f dB SNR      ·      Rule  %@",
        100.*s.visible/s.samples,heard?@"Heard":@"Missed",[m.turn[@"levels"][m.name] doubleValue],m.after[@"recommendation"]];
    _distance.stringValue=[NSString stringWithFormat:@"%d of %d rays reach the head. Centre ray hits %@ at %.3f m.",
        s.visible,s.samples,ray.hit==SightRay::divider?@"the divider":_trace.names[ray.hit],ray.distance];
    _status.stringValue=@"Click a listener to change seats. The plan shows eye-height rays. The percentage measures the whole head.";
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
    auto say=[&]() {
        title([NSString stringWithFormat:@"%@    /    GENERATED SPEECH", [m.turn[@"speaker"] uppercaseString]]);
        line([NSString stringWithFormat:@"“%@”",m.turn[@"say"]],white,14);
    };
    if (_inspector.selectedSegment==1) {
        title([NSString stringWithFormat:@"%@    /    RECORDED OBSERVATION", [m.turn[@"speaker"] uppercaseString]]);
        line(_trace.requests[m.index][@"observation"]);
        say();
    } else if (_inspector.selectedSegment==2) {
        auto data=[NSJSONSerialization dataWithJSONObject:[m recordFromEyes:_camera.selectedSegment==1]
            options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
        auto s=[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        [text appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:@{
            NSFontAttributeName:[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular],
            NSForegroundColorAttributeName:ink(white)}]];
    } else {
        say();
        title(@"EVIDENCE    /    SEPARATE FROM SPEECH");
        if (![m.turn[@"updates"] count]) line(@"No card was shared on this turn.",grey);
        for (NSDictionary *update in m.turn[@"updates"]) if ([update[@"agent"] isEqual:m.name]) {
            NSDictionary *source=_trace.start[@"sources"][update[@"source"]];
            bool added=[update[@"status"] isEqual:@"added"];
            line([NSString stringWithFormat:@"%@   ·   %.0f%% reliable   ·   %@",source[@"label"],
                100*[source[@"reliability"] doubleValue],update[@"status"]],added?teal:orange,13,true);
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
        NSString *when=@{@"initial":@"initial",@"round1":@"after round 1",@"final":@"final"}[m.ballot];
        line([NSString stringWithFormat:@"Model ballot (%@)    %@",when,m.vote]);
        if (m.unstable) line(@"The two option orders gave different answers.",orange,12);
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
