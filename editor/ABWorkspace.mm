#import "ABWorkspace.h"
#import "ABCanvas.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>

using namespace studio;
namespace {
NSColor *ink(unsigned hex) {
    return [NSColor colorWithSRGBRed:((hex>>16)&255)/255. green:((hex>>8)&255)/255.
                                blue:(hex&255)/255. alpha:1];
}
void fill(NSView *v,unsigned hex) {
    v.wantsLayer=YES;
    v.layer.backgroundColor=ink(hex).CGColor;
}
NSTextField *text(NSView *v,NSString *value,NSRect rect,CGFloat size=12,bool bold=false) {
    auto l=[NSTextField labelWithString:value];
    l.frame=rect;
    l.font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
    l.textColor=ink(bold?0xeceff3:0xb6c1d0);
    l.lineBreakMode=NSLineBreakByTruncatingTail;
    [v addSubview:l];
    return l;
}
NSButton *button(NSView *view,NSString *title,NSRect frame,id target,SEL action) {
    auto b=[NSButton buttonWithTitle:title target:target action:action];
    b.frame=frame;
    b.font=[NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    [view addSubview:b];
    return b;
}
NSString *stringFromValue(double value) {
    char s[64];
    auto result=std::to_chars(s,s+sizeof(s),value);
    return ns(std::string(s,result.ptr));
}
NSString *selectionName(const ABTrial &trial) {
    const auto &groups=trial.scene.groups();
    for (size_t i=0;i<groups.size();++i)
        if (groups[i].members.size()==trial.material.targets.size() &&
            trial.scene.groupIndices(i)==trial.material.targets) return ns(groups[i].name);
    if (trial.material.targets.size()==1)
        return ns(trial.scene.nodes()[trial.material.targets.front()].name);
    return [NSString stringWithFormat:@"%zu objects",trial.material.targets.size()];
}
}

@implementation ABWorkspace {
    __weak id<ABWorkspaceDelegate> _editor;
    ABTrial _trial;
    ABRunner *_runner;
    ABCanvas *_canvas;
    NSButton *_run,*_apply,*_reveal,*_keep,*_open;
    NSSegmentedControl *_scope,*_mode;
    NSTextField *_amount,*_prediction,*_status,*_readout,*_scopeLabel,*_warning,*_imageTitle,*_timings;
    NSScrollView *_users;
    NSSlider *_slider;
    BOOL _complete;
}
- (instancetype)initWithTrial:(const ABTrial &)trial editor:(id<ABWorkspaceDelegate>)editor {
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1064,636)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:w])) return nil;
    w.releasedWhenClosed=NO;
    w.delegate=self;
    w.title=@"vxR Studio    /    A/B workspace";
    _trial=trial;
    _editor=editor;
    [self build];
    [self updateScope];
    [self setBusy:NO];
    [w center];
    if (!trial.directory.empty()) {
        try {
            trial.verifyResults();
            [self finishComparison];
        } catch (const std::exception &e) { [self issue:ns(e.what())]; }
    }
    return self;
}

- (void)build {
    auto v=self.window.contentView;
    fill(v,0x1c2027);
    auto lhs=[[NSView alloc] initWithFrame:NSMakeRect(0,62,302,514)];
    fill(lhs,0x232933); [v addSubview:lhs];
    text(v,@"A/B",NSMakeRect(20,592,55,30),22,true).textColor=ink(0x75dec4);
    text(v,[NSString stringWithFormat:@"%@    /    %@",ns(_trial.source.stem().string()),selectionName(_trial)],
        NSMakeRect(80,593,475,24),16,true);
    text(v,@"640 × 360    ·    16 spp    ·    Seed 271828    ·    2 workers",
        NSMakeRect(568,593,350,22),12).alignment=NSTextAlignmentRight;
    _open=button(v,@"Open Trial…",NSMakeRect(936,588,110,32),_editor,@selector(openTrial:));

    auto shader=ns(_trial.scene.nodes()[_trial.material.shader].name);
    text(lhs,@"A     PINNED",NSMakeRect(20,473,200,20),11,true).textColor=ink(0x75dec4);
    text(lhs,shader,NSMakeRect(20,441,260,29),20,true).toolTip=shader;
    text(lhs,@"Base roughness",NSMakeRect(20,414,160,22),13);
    text(lhs,stringFromValue(_trial.material.roughness),NSMakeRect(179,414,100,22),14,true).alignment=NSTextAlignmentRight;
    text(lhs,@"B     VARIANT",NSMakeRect(20,370,220,20),11,true).textColor=ink(0xffbc78);
    text(lhs,@"Roughness",NSMakeRect(20,337,130,22),13);
    _amount=[NSTextField textFieldWithString:stringFromValue(_trial.roughness)];
    _amount.frame=NSMakeRect(154,337,126,25);
    _amount.alignment=NSTextAlignmentRight;
    _amount.delegate=self;
    [lhs addSubview:_amount];
    _slider=[NSSlider sliderWithValue:_trial.roughness minValue:0 maxValue:1 target:self action:@selector(slide:)];
    _slider.frame=NSMakeRect(18,301,265,24);
    [lhs addSubview:_slider];
    _scope=[NSSegmentedControl segmentedControlWithLabels:@[@"Local copy",@"Shared shader"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(scope:)];
    _scope.frame=NSMakeRect(16,255,270,32);
    _scope.selectedSegment=_trial.local?0:1;
    [lhs addSubview:_scope];
    _scopeLabel=text(lhs,@"",NSMakeRect(20,224,263,21),11,true);
    _users=[[NSScrollView alloc] initWithFrame:NSMakeRect(20,137,262,82)];
    _users.hasVerticalScroller=YES;
    _users.drawsBackground=NO;
    [lhs addSubview:_users];
    _timings=text(lhs,@"",NSMakeRect(20,103,264,21),12,true);
    _timings.toolTip=@"Elapsed seconds per renderer process, including scene loading and output.";
    _warning=text(lhs,@"",NSMakeRect(20,12,264,83),12);
    _warning.usesSingleLineMode=NO;
    _warning.lineBreakMode=NSLineBreakByWordWrapping;

    _imageTitle=text(v,@"COMPARE",NSMakeRect(324,538,220,21),11,true);
    _mode=[NSSegmentedControl segmentedControlWithLabels:@[@"Wipe",@"A",@"B",@"Signed Δ"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(changeMode:)];
    _mode.frame=NSMakeRect(547,534,275,30); _mode.selectedSegment=0;
    [v addSubview:_mode];
    button(v,@"Clear marks",NSMakeRect(935,533,113,30),self,@selector(clearMarks:));
    _canvas=[[ABCanvas alloc] initWithFrame:NSMakeRect(324,114,720,414)];
    [v addSubview:_canvas];
    _readout=text(v,@"",NSMakeRect(325,92,720,18),11);
    _readout.font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    text(v,@"Drag to wipe     ·     Hold Space to blink     ·     Shift-click up to 3 patches     ·     ΔY is mean B − A over 9 × 9 pixels",
        NSMakeRect(325,68,720,19),11);
    __weak ABWorkspace *weak=self;
    _canvas.readout=^(NSString *s){ [weak readout:s]; };
    _canvas.pointsChanged=^(NSArray *points){ [weak marks:points]; };
    _prediction=[NSTextField textFieldWithString:_trial.prediction];
    _prediction.placeholderString=@"What do you expect to change?";
    _prediction.frame=NSMakeRect(20,26,274,26);
    _prediction.delegate=self;
    [v addSubview:_prediction];
    _run=button(v,@"Run A/B",NSMakeRect(318,22,107,33),self,@selector(run:));
    _run.bezelColor=ink(0x227a67);
    _reveal=button(v,@"Files",NSMakeRect(425,22,62,33),self,@selector(reveal:));
    _status=text(v,@"Ready to render both controls and B.",NSMakeRect(496,27,363,22),12);
    _keep=button(v,@"Keep A",NSMakeRect(861,22,85,33),self,@selector(close));
    _keep.toolTip=@"Close without changing the editor. Completed results stay on disk.";
    _apply=button(v,@"Apply B",NSMakeRect(946,22,102,33),self,@selector(promote:));
    _apply.toolTip=@"Apply the tested edit to the unchanged source in one undo step.";
}
- (void)readout:(NSString *)value { _readout.stringValue=value; _readout.toolTip=value; }
- (void)message:(NSString *)message {
    _status.stringValue=message; _status.toolTip=message; _status.textColor=ink(0xb6c1d0);
}
- (void)issue:(NSString *)message {
    [self message:message];
    _status.textColor=ink(0xffbb79);
}
- (void)updateScope {
    bool local=_scope.selectedSegment==0;
    const auto &m=_trial.material;
    auto &list=local?m.targets:m.affected;
    _scopeLabel.stringValue=[NSString stringWithFormat:@"AFFECTED NODES    /    %zu",list.size()];
    auto lines=[NSMutableArray array];
    auto extra=[NSMutableArray array];
    for (auto i:m.affected) {
        auto &node=_trial.scene.nodes()[i];
        bool selected=std::binary_search(m.targets.begin(),m.targets.end(),i);
        if (!selected) [extra addObject:ns(node.name)];
        if (!local || selected)
            [lines addObject:[NSString stringWithFormat:@"%@%@",ns(node.name),number(node,"prototype")?@"    (source)":@""]];
    }
    auto l=[NSTextField labelWithString:[lines componentsJoinedByString:@"\n"]];
    l.textColor=ink(0xdbe1e9);
    l.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    l.usesSingleLineMode=NO;
    l.lineBreakMode=NSLineBreakByWordWrapping;
    l.frame=NSMakeRect(0,0,245,[l.cell cellSizeForBounds:NSMakeRect(0,0,245,CGFLOAT_MAX)].height+4);
    _users.documentView=l;
    [_users.documentView scrollPoint:NSMakePoint(0,NSHeight(l.frame))];
    _warning.textColor=ink(!local && extra.count?0xffbc78:0xb6c1d0);
    NSString *note=local?@"Copy only for the selection.":@"Changes the shared material.";
    if (extra.count) note=[NSString stringWithFormat:@"%@\n%@ %@",note,local?@"Unchanged bindings on":@"Also edits",
                            [extra componentsJoinedByString:@", "]];
    _warning.stringValue=note; _warning.toolTip=note;
    if (!_complete) [self message:local?@"Ready for A, repeat, binding control and B.":@"Ready for A, repeat and shared B."];
}
- (void)clearMarks:(id)sender { _canvas.points=@[]; [self marks:@[]]; }
- (void)marks:(NSArray *)points {
    if (_runner) return; // The current marks are saved when the worker finishes.
    try { _trial.saveMarks(points); }
    catch (const std::exception &e) { [self issue:ns(e.what())]; }
}
- (void)changeMode:(id)sender {
    _canvas.mode=_mode.selectedSegment;
    [self.window makeFirstResponder:_canvas];
}
- (void)draftChanged {
    if (!_complete) return;
    BOOL matches=NO;
    try { matches=[self roughness]==_trial.roughness && (_scope.selectedSegment==0)==_trial.local; }
    catch (const std::exception &) {}
    _apply.enabled=matches;
    if (matches) [self describeResult];
    else {
        _imageTitle.stringValue=@"PREVIOUS RESULT";
        [self message:@"Run again to compare these settings."];
    }
}
- (void)scope:(id)sender { [self updateScope]; [self draftChanged]; }
- (void)slide:(id)sender {
    _amount.stringValue=stringFromValue(std::round(_slider.doubleValue*1000)/1000);
    [self draftChanged];
}
- (double)roughness {
    std::istringstream in(str(_amount.stringValue));
    double value;
    if (!(in>>value) || !(in>>std::ws).eof() || !std::isfinite(value) || value<0 || value>1)
        throw std::runtime_error("Enter roughness from 0 to 1.");
    return value;
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==_amount) {
        try { _slider.doubleValue=[self roughness]; } catch (const std::exception &) {}
        [self draftChanged];
    } else if (_complete) [self message:@"The prediction will be saved with the next run."];
}
- (BOOL)running { return _runner!=nil; }
- (void)setBusy:(BOOL)busy {
    _run.title=busy?@"Stop":@"Run A/B";
    _run.enabled=YES;
    _amount.enabled=_slider.enabled=_scope.enabled=_open.enabled=_keep.enabled=_prediction.enabled=!busy;
    _reveal.enabled=!busy && !_trial.directory.empty();
    _apply.enabled=_mode.enabled=!busy && _complete;
}
- (void)finishComparison {
    try {
        auto t=_trial.times();
        if (t) _timings.stringValue=[NSString stringWithFormat:@"A   %.1f s          B   %.1f s",
                                      [t[@"A"] doubleValue],[t[@"B"] doubleValue]];
    } catch (const std::exception &e) { [self issue:ns(e.what())]; return; }
    NSString *error=nil;
    if (![_canvas loadA:_trial.png("A") b:_trial.png("B") error:&error]) {
        [self issue:error]; return;
    }
    _canvas.points=_trial.marks;
    _complete=YES;
    [self setBusy:NO];
    [self describeResult];
    [self.window makeFirstResponder:_canvas];
}
- (void)describeResult {
    _imageTitle.stringValue=[NSString stringWithFormat:@"A   %@      /      B   %@",stringFromValue(_trial.material.roughness),stringFromValue(_trial.roughness)];
    [self message:_trial.local?@"A/A and binding match exactly   ·   Saved":@"A/A matches exactly   ·   Shared edit saved"];
}
- (void)run:(id)sender {
    if (_runner) { [self stop]; _run.enabled=NO; [self message:@"Stopping…"]; return; }
    [self.window makeFirstResponder:_canvas];
    auto next=std::make_shared<ABTrial>(_trial);
    try {
        next->roughness=[self roughness];
        next->local=_scope.selectedSegment==0;
        next->prediction=_prediction.stringValue;
        next->marks=_canvas.points ?: @[];
        next->directory.clear();
    } catch (const std::exception &e) { [self issue:ns(e.what())]; return; }
    _complete=NO;
    _timings.stringValue=@"";
    _imageTitle.stringValue=@"RENDERING";
    [_canvas clear]; _mode.selectedSegment=0; _canvas.mode=0;
    ABRunner *worker=[ABRunner new];
    _runner=worker;
    [self setBusy:YES];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSString *failure=nil;
        try {
            [worker run:*next progress:^(NSString *status,BOOL ready) {
                dispatch_async(dispatch_get_main_queue(),^{
                    [self message:status];
                    if (ready) {
                        NSString *error=nil;
                        if (![self->_canvas loadA:next->png("A") b:next->png("A") error:&error])
                            [self issue:error];
                    }
                });
            }];
        } catch (const std::exception &e) { failure=ns(e.what()); }
        dispatch_async(dispatch_get_main_queue(),^{
            self->_runner=nil;
            if (!next->directory.empty()) self->_trial=*next;
            [self setBusy:NO];
            // The user can mark A while the repeat, binding and B are rendering.
            if (!next->directory.empty() && ![self->_canvas.points isEqual:next->marks]) {
                try { self->_trial.saveMarks(self->_canvas.points ?: @[]); }
                catch (const std::exception &e) { [self issue:ns(e.what())]; return; }
            }
            if (failure) {
                self->_imageTitle.stringValue=@"INCOMPLETE";
                [self issue:failure];
                return;
            }
            [self finishComparison];
            [NSUserDefaults.standardUserDefaults setObject:ns((next->directory/"trial.json").string())
                                                     forKey:@"lastABTrial"];
        });
    });
}
- (void)stop { [_runner cancel]; }
- (BOOL)windowShouldClose:(NSWindow *)sender {
    if (!_runner) return YES;
    [self issue:@"Stop the trial before closing."];
    return NO;
}
- (void)reveal:(id)sender {
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:
        @[[NSURL fileURLWithPath:ns((_trial.directory/"trial.json").string())]]];
}
- (void)promote:(id)sender {
    if (_complete && _apply.enabled && [_editor promoteTrial:_trial]) [self close];
}
@end
