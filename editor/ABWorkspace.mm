#import "ABWorkspace.h"
#import "ABCanvas.h"
#import "LiveRenderView.h"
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
    LiveRenderView *_live;
    NSSegmentedControl *_monitor;
    NSArray<NSView *> *_inspection;
    NSTextField *_liveNote;
    int _liveLeg;
    NSButton *_run,*_pause,*_apply,*_reveal,*_keep,*_open,*_clear,*_enqueue,*_sweep;
    NSSegmentedControl *_scope,*_mode,*_resolution;
    NSTextField *_zoom,*_budget,*_hints;
    NSProgressIndicator *_progress;
    NSTimer *_timer;
    NSTextField *_amount,*_prediction,*_status,*_readout,*_scopeLabel,*_warning,*_imageTitle,*_timings;
    NSScrollView *_users;
    NSSlider *_slider;
    BOOL _complete,_observing,_loading,_closed,_baselineRequested,_paused,_automatic,_adding;
    NSUInteger _draftRevision;
}
- (instancetype)initWithTrial:(const ABTrial &)trial editor:(id<ABWorkspaceDelegate>)editor {
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1064,636)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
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
    w.contentMinSize=NSMakeSize(1064,636);
    const auto screen=NSScreen.mainScreen.visibleFrame;
    [w setContentSize:NSMakeSize(std::clamp(NSWidth(screen)-70.,1064.,1400.),
                                 std::clamp(NSHeight(screen)-95.,636.,875.))];
    [w center];
    if (!trial.directory.empty()) {
        if (!std::filesystem::exists(trial.directory/"results.json") && trial.progress().active) {
            _observing=YES;
            [self setBusy:YES];
            [self watchProgress];
        } else if (trial.paused()) [self showPaused];
        else [self loadComparison];
    }
    return self;
}

- (void)build {
    auto v=self.window.contentView;
    const auto top=NSViewMinYMargin, right=NSViewMinXMargin, grow=NSViewWidthSizable;
    fill(v,0x1c2027);
    auto lhs=[[NSView alloc] initWithFrame:NSMakeRect(0,62,302,514)];
    fill(lhs,0x232933); [v addSubview:lhs];
    auto logo=text(v,@"A/B",NSMakeRect(20,592,55,30),22,true);
    logo.textColor=ink(0x75dec4); logo.autoresizingMask=top;
    auto title=text(v,[NSString stringWithFormat:@"%@    /    %@",ns(_trial.source.stem().string()),selectionName(_trial)],
        NSMakeRect(80,593,277,24),16,true);
    title.autoresizingMask=top|grow; title.toolTip=title.stringValue;
    _resolution=[NSSegmentedControl segmentedControlWithLabels:@[@"Preview",@"4K UHD"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(resolution:)];
    _resolution.frame=NSMakeRect(366,588,184,32);
    _resolution.selectedSegment=_trial.uhd()?1:0;
    _resolution.autoresizingMask=top|right;
    _resolution.toolTip=@"Choose the next run's resolution. Existing results stay at their original size.";
    [v addSubview:_resolution];
    _budget=text(v,@"",NSMakeRect(553,593,365,22),12);
    _budget.alignment=NSTextAlignmentRight;
    _budget.autoresizingMask=top|right;
    _open=button(v,@"Trials  ▾",NSMakeRect(936,588,110,32),_editor,@selector(trialMenu:));
    _open.toolTip=@"Reopen a comparison or follow a running trial";
    _open.autoresizingMask=top|right;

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
    _warning=text(lhs,@"",NSMakeRect(20,49,264,50),12);
    _warning.usesSingleLineMode=NO;
    _warning.lineBreakMode=NSLineBreakByWordWrapping;
    _enqueue=button(lhs,@"Add to Queue",NSMakeRect(8,9,110,33),self,@selector(enqueue:));
    _enqueue.toolTip=@"Pin this comparison in Render Wrangler with the selected resolution and settings";
    _sweep=button(lhs,@"Sweep…",NSMakeRect(119,9,79,33),self,@selector(enqueue:));
    _sweep.toolTip=@"Queue an evenly spaced roughness series with one pinned baseline.";
    auto wrangler=button(lhs,@"Wrangler…",NSMakeRect(199,9,95,33),_editor,@selector(showWrangler:));
    wrangler.toolTip=@"View and run your comparison queue (⌘J)";

    lhs.autoresizingMask=NSViewHeightSizable;
    for (NSView *control in lhs.subviews) control.autoresizingMask=top;
    _users.autoresizingMask=NSViewHeightSizable;
    _timings.autoresizingMask=_warning.autoresizingMask=NSViewMaxYMargin;
    _sweep.autoresizingMask=_enqueue.autoresizingMask=wrangler.autoresizingMask=NSViewMaxYMargin;

    _imageTitle=text(v,@"COMPARE",NSMakeRect(324,538,130,21),11,true);
    _imageTitle.autoresizingMask=top;
    _mode=[NSSegmentedControl segmentedControlWithLabels:@[@"Wipe",@"A",@"B",@"Signed Δ",@"Pair"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(changeMode:)];
    _mode.frame=NSMakeRect(456,534,257,30); _mode.selectedSegment=0;
    _mode.autoresizingMask=top;
    _mode.font=[NSFont systemFontOfSize:12];
    [_mode setToolTip:@"View A and B side by side with one pan and zoom" forSegment:4];
    [v addSubview:_mode];
    _monitor=[NSSegmentedControl segmentedControlWithLabels:@[@"Live render",@"Inspect A"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(monitor:)];
    _monitor.frame=_mode.frame;
    _monitor.autoresizingMask=top;
    _monitor.selectedSegment=0;
    [_monitor setEnabled:NO forSegment:1];
    [v addSubview:_monitor];
    auto controls=[NSMutableArray array];
    auto zoomButton=[&](NSString *title,CGFloat x,CGFloat width,SEL action,NSString *hint) {
        auto b=button(v,title,NSMakeRect(x,533,width,30),self,action);
        [controls addObject:b];
        b.autoresizingMask=top|right;
        b.toolTip=hint;
        return b;
    };
    zoomButton(@"−",720,36,@selector(zoomOut:),@"Zoom out (−)");
    _zoom=text(v,@"—",NSMakeRect(757,538,57,20),12,true);
    _zoom.alignment=NSTextAlignmentCenter; _zoom.autoresizingMask=top|right;
    zoomButton(@"+",815,36,@selector(zoomIn:),@"Zoom in (+)");
    zoomButton(@"Fit",854,44,@selector(fit:),@"Fit the whole frame (0)");
    zoomButton(@"1:1",899,47,@selector(actual:),@"One image pixel per view point (1)");
    _clear=zoomButton(@"Clear marks",947,102,@selector(clearMarks:),@"Remove all measurement patches");
    _canvas=[[ABCanvas alloc] initWithFrame:NSMakeRect(324,114,720,414)];
    _canvas.autoresizingMask=grow|NSViewHeightSizable;
    _canvas.points=_trial.marks;
    [v addSubview:_canvas];
    _live=[[LiveRenderView alloc] initWithFrame:_canvas.frame];
    _live.autoresizingMask=_canvas.autoresizingMask;
    [v addSubview:_live];
    _readout=text(v,@"",NSMakeRect(325,92,720,18),11);
    _readout.autoresizingMask=grow;
    _readout.font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    _hints=text(v,@"",NSMakeRect(325,68,592,19),11);
    _hints.autoresizingMask=grow;
    auto raw=button(v,@"Inspect RGB64",NSMakeRect(918,61,130,30),self,@selector(inspectRaw:));
    raw.autoresizingMask=right;
    raw.toolTip=@"Open the unfiltered masters with linked exposure, channel isolation and the current marks.";
    [controls addObjectsFromArray:@[_canvas,_readout,_hints,_zoom,raw]];
    _inspection=controls.copy;
    _liveNote=text(v,@"Early blocks fill from nearby samples. Linear Y uses only traced pixels before denoising.",
                   NSMakeRect(325,79,720,20),12);
    _liveNote.autoresizingMask=grow;
    [self updateBudget];
    [self patchHint:_trial.uhd()];
    __weak ABWorkspace *weak=self;
    _canvas.readout=^(NSString *s){ [weak readout:s]; };
    _canvas.zoomChanged=^(NSString *s){ [weak zoomLabel:s]; };
    _canvas.pointsChanged=^(NSArray *points){ [weak marks:points]; };
    _prediction=[NSTextField textFieldWithString:_trial.prediction];
    _prediction.placeholderString=@"What do you expect to change?";
    _prediction.frame=NSMakeRect(20,26,274,26);
    _prediction.delegate=self;
    [v addSubview:_prediction];
    _run=button(v,@"Run A/B",NSMakeRect(318,22,107,33),self,@selector(run:));
    _run.bezelColor=ink(0x227a67);
    _pause=button(v,@"Pause",NSMakeRect(318,22,89,33),self,@selector(pause:));
    _pause.bezelColor=ink(0x227a67);
    _pause.toolTip=@"Save this stage and completed pixels, then release the renderer.";
    _reveal=button(v,@"Files",NSMakeRect(425,22,62,33),self,@selector(reveal:));
    _status=text(v,@"Ready to render both controls and B.",NSMakeRect(496,27,363,22),12);
    _status.autoresizingMask=grow;
    _progress=[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(496,12,350,8)];
    _progress.indeterminate=NO;
    _progress.autoresizingMask=grow;
    _progress.hidden=YES;
    [v addSubview:_progress];
    _keep=button(v,@"Keep A",NSMakeRect(861,22,85,33),self,@selector(close));
    _keep.toolTip=@"Close without changing the editor. Completed results stay on disk.";
    _apply=button(v,@"Apply B",NSMakeRect(946,22,102,33),self,@selector(promote:));
    _keep.autoresizingMask=_apply.autoresizingMask=right;
    _apply.toolTip=@"Apply the tested edit to the unchanged source in one undo step.";
}
- (void)zoomLabel:(NSString *)s { _zoom.stringValue=s; }
- (void)fit:(id)sender { [_canvas fitImage]; [self.window makeFirstResponder:_canvas]; }
- (void)actual:(id)sender { [_canvas actualPixels]; [self.window makeFirstResponder:_canvas]; }
- (void)zoomIn:(id)sender { [_canvas zoomIn]; [self.window makeFirstResponder:_canvas]; }
- (void)zoomOut:(id)sender { [_canvas zoomOut]; [self.window makeFirstResponder:_canvas]; }
- (void)inspectRaw:(id)sender {
    if (!_canvas.content) { [self message:@"Wait for the first render to finish."]; return; }
    auto master=[&](const char *leg) {
        return [_trial.png(leg).stringByDeletingPathExtension stringByAppendingPathExtension:@"npy"];
    };
    [_editor inspectA:master("A") b:master(_canvas.comparison?"B":"A") content:_canvas.content
                 marks:_canvas.points origin:@"A/B trial    ·    Unfiltered masters"];
}
- (void)patchHint:(BOOL)uhd {
    _hints.stringValue=[NSString stringWithFormat:@"Scroll to zoom   ·   ⌥ drag to pan   ·   Space to blink   ·   ⇧ click marks %@   ·   Click a reading to jump",
                        uhd?@"54 × 54":@"9 × 9"];
}
- (void)updateBudget {
    _budget.stringValue=[NSString stringWithFormat:@"%@    ·    16 spp    ·    Seed 271828    ·    2 workers",
                         _resolution.selectedSegment==1?@"3840 × 2160":@"640 × 360"];
}
- (void)resolution:(id)sender {
    [self updateBudget];
    [self draftChanged];
    if (!_complete) {
        [self patchHint:_resolution.selectedSegment==1];
        [self message:_resolution.selectedSegment==1?@"4K will start a separate run with the same seed.":@"Ready for a preview."];
    }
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
    if (!_complete && (!_baselineRequested || _loading)) return;
    try { _trial.saveMarks(points,[_canvas comparison]); }
    catch (const std::exception &e) { [self issue:ns(e.what())]; }
}
- (void)changeMode:(id)sender {
    _canvas.mode=_mode.selectedSegment;
    [self.window makeFirstResponder:_canvas];
}
- (void)draftChanged {
    ++_draftRevision;
    if (!_complete) {
        [self message:[_editor wranglerRunning]?@"Draft changed. Add to Queue to save it.":
            @"Draft changed. Run A/B or add it to the queue."];
        return;
    }
    BOOL matches=NO;
    try { matches=[self roughness]==_trial.roughness && (_scope.selectedSegment==0)==_trial.local &&
                 (_resolution.selectedSegment==1)==_trial.uhd(); }
    catch (const std::exception &) {}
    _apply.enabled=matches;
    if (matches) [self describeResult];
    else {
        _imageTitle.stringValue=_trial.uhd()?@"PREVIOUS 4K":@"PREVIOUS PREVIEW";
        [self message:[_editor wranglerRunning]?@"Add these settings to the running queue.":
            @"Run again to compare these settings."];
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
    } else if (note.object==_prediction) {
        ++_draftRevision;
        [self message:@"The next comparison will use this prediction."];
    }
}
- (BOOL)running { return _runner!=nil || _observing; }
- (BOOL)ownsRun { return _runner!=nil; }
- (BOOL)canCompose { return !_closed && !_paused && !self.running; }
- (void)windowDidBecomeKey:(NSNotification *)notification { [self refreshQueueControls]; }
- (void)refreshQueueControls {
    // Wrangler can start or finish while the same pin stays open. Do not
    // reset draft controls, zoom, marks or Apply B when focus returns.
    if (_closed || _loading || self.running) return;
    BOOL queueRunning=[_editor wranglerRunning];
    _run.enabled=!queueRunning && !_adding;
    _run.bezelColor=queueRunning?nil:ink(0x227a67);
    _run.toolTip=queueRunning?@"Pause Wrangler before starting a separate render.":nil;
    _sweep.enabled=_enqueue.enabled=!_paused && !_adding;
    _enqueue.bezelColor=queueRunning && !_paused?ink(0x227a67):nil;
}
- (void)monitor:(id)sender {
    BOOL active=_paused || (self.running && (_runner || _trial.liveView));
    BOOL showing=active && _monitor.selectedSegment==0;
    _monitor.hidden=!active;
    _mode.hidden=active;
    _live.hidden=_liveNote.hidden=!showing;
    for (NSView *item in _inspection) item.hidden=showing;
    if (sender && showing && self.running) [self tick];
    if (sender && !showing) [self.window makeFirstResponder:_canvas];
}
- (void)setBusy:(BOOL)busy {
    BOOL canStop=_runner || (_observing && _trial.liveView);
    BOOL canPause=_runner || (_observing && _trial.checkpointing);
    _pause.hidden=!canPause;
    _pause.enabled=canPause;
    _run.frame=canPause?NSMakeRect(408,22,79,33):NSMakeRect(318,22,107,33);
    _run.bezelColor=canPause?nil:ink(0x227a67);
    _run.title=canStop?@"Stop":_paused?@"Resume":_observing?@"Following":_loading?@"Loading…":@"Run A/B";
    _run.toolTip=canStop?@"End the trial without saving a resume point. Use Pause to keep progress.":nil;
    _run.enabled=!busy || canStop;
    _amount.enabled=_slider.enabled=_scope.enabled=_prediction.enabled=_resolution.enabled=!busy && !_paused;
    _sweep.enabled=_enqueue.enabled=!busy && !_paused && !_adding;
    _keep.title=_paused?@"Close":@"Keep A";
    _reveal.hidden=canPause;
    _open.enabled=_keep.enabled=!_runner;
    _reveal.enabled=!_runner && !_trial.directory.empty();
    _apply.enabled=_mode.enabled=!busy && _complete;
    _clear.enabled=_complete || _baselineRequested;
    _progress.hidden=!self.running && !_paused;
    [self monitor:nil];
    if (!busy) [self refreshQueueControls];
}
- (void)pause:(id)sender {
    if (!_pause.enabled) return;
    try {
        if (_runner) [_runner pause];
        else if (_observing) _trial.requestPause();
        else return;
        _pause.enabled=_run.enabled=NO;
        [self message:@"Saving progress…"];
    } catch (const std::exception &e) {
        [_editor renderDidEnd:NO];
        [self issue:ns(e.what())];
    }
}
- (void)showPaused {
    _paused=YES;
    auto p=_trial.progress();
    bool interrupted=_trial.interrupted();
    _imageTitle.stringValue=interrupted?@"INTERRUPTED":@"PAUSED";
    _progress.doubleValue=((std::max(1,p.leg)-1)*100+(p.exporting?100:p.percent))/std::max(1,p.count);
    _liveLeg=p.leg;
    [_live begin:p.label ?: @"A"];
    auto stem=str(p.name ?: @"A");
    [_live refresh:ns((_trial.directory/(stem+".vxlive")).string()) width:_trial.width() height:_trial.height()];
    [_live refresh:ns((_trial.directory/(stem+".last.vxlive")).string()) width:_trial.width() height:_trial.height()];
    [_live paused];
    [self setBusy:NO];
    [self message:interrupted?@"Interrupted. Resume checks the saved stages and pixel records.":
        @"Saved. Safe to quit and resume later."];
    if (p.leg>1 && !_baselineRequested) [self showBaseline];
}
- (void)recoverIfInterrupted {
    if (_paused && _trial.interrupted()) [self run:nil];
}
- (void)watchProgress {
    __weak ABWorkspace *weak=self;
    // Keep the last valid thumbnail while the renderer verifies and restores
    // its checkpoint. A change of stage resets the monitor in tick.
    if (!_liveLeg) [_live begin:@"A"];
    [self monitor:nil];
    [_timer invalidate];
    _timer=[NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer * _Nonnull __unused timer){
        [weak tick];
    }];
    [self tick];
}
- (void)tick {
    // Check for publication after probing the lock. A process may finish between the two.
    auto p=_trial.progress();
    if (_observing && [NSFileManager.defaultManager fileExistsAtPath:ns((_trial.directory/"results.json").string())]) {
        [_timer invalidate]; _timer=nil;
        _observing=NO;
        [self loadComparison];
        return;
    }
    if (_observing && !p.active) {
        [_timer invalidate]; _timer=nil; _observing=NO;
        if (_trial.paused()) { [self showPaused]; return; }
        _imageTitle.stringValue=@"INCOMPLETE";
        [self setBusy:NO]; [self issue:_trial.stopRequested()?@"Trial stopped.":@"No recent progress. Reopen to check this run."];
        return;
    }
    if (!p.leg) return;
    if (_trial.liveView) {
        if (_liveLeg!=p.leg) {
            _liveLeg=p.leg;
            [_live begin:p.label];
        }
        if (!_live.hidden)
            [_live refresh:ns((_trial.directory/(str(p.name)+".vxlive")).string())
                    width:_trial.width() height:_trial.height()];
    }
    _progress.doubleValue=((p.leg-1)*100+(p.exporting?100:p.percent))/p.count;
    _imageTitle.stringValue=_observing?@"FOLLOWING RUN":_automatic?@"AUTO RESUME":@"RENDERING";
    if (_run.enabled || (_observing && !_trial.liveView))
        [self message:[NSString stringWithFormat:@"%d / %d    %@    ·    %@",p.leg,p.count,p.label,
                       p.exporting?@"Exporting…":[NSString stringWithFormat:@"%.1f%%",p.percent]]];
    if (p.leg>1 && !_baselineRequested) [self showBaseline];
}
- (void)showBaseline {
    _baselineRequested=YES;
    NSString *path=_trial.png("A");
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSString *error=nil;
        ABCanvasContent *content=nil;
        @autoreleasepool { content=[ABCanvas prepareA:path b:path error:&error]; }
        dispatch_async(dispatch_get_main_queue(),^{
            if (self->_closed || (!self.running && !self->_paused) || ![path isEqual:self->_trial.png("A")]) return;
            if (!content) { [self issue:error]; return; }
            [self->_canvas present:content];
            self->_clear.enabled=YES;
            [self->_monitor setEnabled:YES forSegment:1];
        });
    });
}
// Hashing four sets of UHD outputs and building the difference bitmap can take
// several seconds. Keep the current view interactive while verifying them.
- (void)loadComparison {
    _loading=YES;
    [self setBusy:YES];
    [self message:@"Verifying files and decoding RGB64…"];
    auto snapshot=std::make_shared<ABTrial>(_trial);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSString *error=nil;
        ABCanvasContent *content=nil;
        try {
            snapshot->verifyResults();
            @autoreleasepool {
                content=[ABCanvas prepareA:snapshot->png("A") b:snapshot->png("B") error:&error];
            }
        } catch (const std::exception &e) { error=ns(e.what()); }
        dispatch_async(dispatch_get_main_queue(),^{
            if (self->_closed) return;
            self->_loading=NO;
            [self setBusy:NO];
            if (content) [self finishComparison:content];
            else [self issue:error];
        });
    });
}
- (void)finishComparison:(ABCanvasContent *)content {
    try {
        auto t=_trial.times();
        if (t) {
            NSString *a=[t[@"A"] doubleValue]==0?@"reused":[NSString stringWithFormat:@"%.1f s",[t[@"A"] doubleValue]];
            _timings.stringValue=[NSString stringWithFormat:@"A   %@          B   %.1f s",a,[t[@"B"] doubleValue]];
        }
    } catch (const std::exception &e) { [self issue:ns(e.what())]; return; }
    [_canvas present:content];
    _canvas.captionA=[NSString stringWithFormat:@"A    ·    Roughness %@",stringFromValue(_trial.material.roughness)];
    _canvas.captionB=[NSString stringWithFormat:@"B    ·    Roughness %@",stringFromValue(_trial.roughness)];
    _imageTitle.toolTip=[NSString stringWithFormat:@"%@\n%@",_canvas.captionA,_canvas.captionB];
    _complete=YES;
    [self setBusy:NO];
    [self describeResult];
    if (![_trial.marks isEqual:_canvas.points]) [self marks:_canvas.points];
    [self.window makeFirstResponder:_canvas];
    [NSUserDefaults.standardUserDefaults setObject:ns((_trial.directory/"trial.json").string())
                                           forKey:@"lastABTrial"];
}
- (void)describeResult {
    _imageTitle.stringValue=_trial.uhd()?@"4K RESULT":@"PREVIEW RESULT";
    [self message:_trial.local?@"A/A and binding match exactly   ·   Saved":@"A/A matches exactly   ·   Shared edit saved"];
}
- (ABTrial)draft {
    ABTrial next=_trial;
    next.roughness=[self roughness];
    next.local=_scope.selectedSegment==0;
    next.prediction=_prediction.stringValue;
    next.marks=_canvas.points ?: @[];
    next.setUHD(_resolution.selectedSegment==1);
    next.detachOutputs();
    return next;
}
- (BOOL)chooseSweep:(SweepRange &)range forTrial:(const ABTrial &)trial {
    NSAlert *dialog=[NSAlert new];
    dialog.messageText=@"Roughness sweep";
    dialog.informativeText=[NSString stringWithFormat:@"%@    ·    %@    ·    %d × %d\nA stays at %@. Both endpoints are included. Matching verified controls can be reused.",
        ns(trial.scene.nodes()[trial.material.shader].name),trial.local?@"Local copy":@"Shared shader",
        trial.width(),trial.height(),stringFromValue(trial.material.roughness)];
    [dialog addButtonWithTitle:@"Add Sweep"];
    [dialog addButtonWithTitle:@"Cancel"];
    auto view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,330,92)];
    auto field=[&](CGFloat x,NSString *name,NSString *value) {
        auto title=[NSTextField labelWithString:name];
        title.frame=NSMakeRect(x,68,100,20);
        [view addSubview:title];
        auto box=[NSTextField textFieldWithString:value];
        box.frame=NSMakeRect(x,39,99,26);
        box.accessibilityLabel=name;
        [view addSubview:box];
        return box;
    };
    auto from=field(0,@"From",@"0.1"),to=field(115,@"To",@"0.7"),count=field(230,@"Values",@"7");
    auto help=[NSTextField labelWithString:@"Choose 2–15 values between 0 and 1."];
    help.frame=NSMakeRect(0,3,330,26);
    help.font=[NSFont systemFontOfSize:12];
    [view addSubview:help];
    dialog.accessoryView=view;
    dialog.window.initialFirstResponder=from;
    auto parse=[](NSTextField *box,double &out){
        std::istringstream input(str(box.stringValue));
        return (input>>out) && (input>>std::ws).eof() && std::isfinite(out);
    };
    while ([dialog runModal]==NSAlertFirstButtonReturn) {
        double n;
        if (parse(from,range.from) && parse(to,range.to) && parse(count,n) &&
            range.from>=0 && range.to<=1 && range.from<range.to && n>=2 && n<=15 && n==std::floor(n)) {
            range.count=static_cast<NSUInteger>(n);
            return YES;
        }
        help.textColor=NSColor.systemRedColor;
        help.stringValue=@"Use 0 ≤ From < To ≤ 1 and 2–15 whole values.";
    }
    return NO;
}
- (void)enqueue:(id)sender {
    if (!_enqueue.enabled || ![_editor draftAvailable]) return;
    [self.window makeFirstResponder:_canvas];
    try {
        auto draft=[self draft];
        SweepRange range;
        if (sender==_sweep && ![self chooseSweep:range forTrial:draft]) return;
        auto revision=_draftRevision;
        _adding=YES;
        [self refreshQueueControls];
        [self message:range.count?@"Preparing sweep…":@"Saving comparison…"];
        [_editor enqueue:draft sweep:range completion:^(NSString *error,NSUInteger count) {
            self->_adding=NO;
            if (self->_closed) return;
            [self refreshQueueControls];
            if (error) [self issue:error];
            else if (range.count) {
                [self message:[NSString stringWithFormat:@"Queued %lu roughness values.",range.count]];
                [self->_editor showWrangler:nil];
            }
            else [self message:[NSString stringWithFormat:@"Queued #%lu   ·   %@",count,
                revision!=self->_draftRevision?@"Later edits are still a draft":
                [self->_editor wranglerRunning]?@"Rendering continues":@"Open Wrangler (⌘J)"]];
        }];
    } catch (const std::exception &e) {
        _adding=NO;
        [self refreshQueueControls];
        [self issue:ns(e.what())];
    }
}
- (void)run:(id)sender {
    if (_observing) {
        try {
            _trial.requestStop();
            _pause.enabled=_run.enabled=NO;
            [self message:@"Stopping…"];
        } catch (const std::exception &e) { [self issue:ns(e.what())]; }
        return;
    }
    if (_runner) {
        try { [self stop]; _pause.enabled=_run.enabled=NO; [self message:@"Stopping…"]; }
        catch (const std::exception &e) { [self issue:ns(e.what())]; }
        return;
    }
    // Render Preview may have started while this trial was paused.
    if (![_editor trialAvailable]) return;
    [self.window makeFirstResponder:_canvas];
    const BOOL resume=_paused;
    _automatic=resume && !sender && _trial.interrupted();
    std::shared_ptr<ABTrial> next;
    try { next=std::make_shared<ABTrial>(resume?_trial:[self draft]); }
    catch (const std::exception &e) { [self issue:ns(e.what())]; return; }
    _complete=_paused=NO;
    if (!resume) {
        _liveLeg=0;
        _baselineRequested=NO;
        _progress.doubleValue=0;
        [_canvas clear]; _canvas.points=next->marks;
        [_monitor setEnabled:NO forSegment:1];
        [_live begin:@"A"];
    } else [_live restoring];
    [self patchHint:next->uhd()];
    _timings.stringValue=@"";
    _imageTitle.toolTip=nil;
    _imageTitle.stringValue=@"RENDERING";
    _monitor.selectedSegment=0;
    _mode.selectedSegment=0; _canvas.mode=0;
    ABRunner *worker=[ABRunner new];
    worker.automaticRecovery=YES;
    _runner=worker;
    [self setBusy:YES];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSString *failure=nil;
        try {
            auto update=^(NSString *status,BOOL ready) {
                // The first callback precedes prepare(). Copy the path only after
                // creation so the UI never reads a concurrently modified path.
                auto active=next->directory.empty()?nullptr:std::make_shared<ABTrial>(*next);
                dispatch_async(dispatch_get_main_queue(),^{
                    if (self->_closed || worker!=self->_runner) return;
                    if (self->_run.enabled) [self message:status];
                    if (active && !self->_timer) {
                        self->_trial=*active;
                        self->_reveal.enabled=YES;
                        [self watchProgress];
                    }
                    if (ready && !self->_baselineRequested) [self showBaseline];
                });
            };
            if (resume) [worker resume:*next progress:update];
            else [worker run:*next progress:update];
        } catch (const std::exception &e) { failure=ns(e.what()); }
        dispatch_async(dispatch_get_main_queue(),^{
            self->_runner=nil;
            [self->_timer invalidate]; self->_timer=nil;
            if (self->_closed) return;
            [self->_editor renderDidEnd:failure==nil];
            if (!next->directory.empty()) self->_trial=*next;
            else self->_canvas.points=self->_trial.marks;
            if (failure && next->progress().active) {
                // Another viewer acquired the run before we did.
                self->_observing=YES;
                [self setBusy:YES];
                [self watchProgress];
                return;
            }
            if (next->paused()) {
                [self showPaused];
                if (failure) [self issue:failure];
                return;
            }
            if (failure) {
                self->_imageTitle.stringValue=@"INCOMPLETE";
                [self setBusy:NO];
                [self issue:failure];
                return;
            }
            [self loadComparison];
        });
    });
}
- (void)windowWillClose:(NSNotification *)note {
    _closed=YES;
    _observing=NO;
    [_timer invalidate]; _timer=nil;
    [_canvas clear];
}
- (void)stop { [_runner cancel]; }
- (BOOL)windowShouldClose:(NSWindow *)sender {
    if (!_runner) return YES;
    [self issue:@"Pause to keep progress or stop before closing."];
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
