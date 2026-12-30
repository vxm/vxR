#import "WranglerWindow.h"
#import "LiveRenderView.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>

using namespace studio;
namespace {
NSColor *color(unsigned hex) {
    return [NSColor colorWithSRGBRed:((hex>>16)&255)/255. green:((hex>>8)&255)/255. blue:(hex&255)/255. alpha:1];
}
NSTextField *label(NSView *view,NSRect rect,CGFloat size,BOOL bold=NO) {
    auto field=[NSTextField labelWithString:@""];
    field.frame=rect;
    field.font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
    field.textColor=color(bold?0xeceff3:0xb6c1d0);
    field.lineBreakMode=NSLineBreakByTruncatingTail;
    [view addSubview:field];
    return field;
}
NSButton *button(NSView *view,NSString *title,NSRect rect,id target,SEL action) {
    auto b=[NSButton buttonWithTitle:title target:target action:action];
    b.frame=rect;
    b.font=[NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    [view addSubview:b];
    return b;
}
}

@interface WranglerWindow ()
- (NSString *)movableIdentifier:(NSInteger)row;
- (BOOL)moveIdentifier:(NSString *)identifier before:(NSInteger)target;
@end

// Local moves stay inside the list. Keep the original job identity across
// progress updates and publish just once, when the pointer is released.
@interface WranglerList : NSTableView
@property(nonatomic,weak) WranglerWindow *owner;
@end
@implementation WranglerList {
    NSString *_source;
    NSPoint _origin;
    NSView *_line;
}
- (void)clearDrag {
    [_line removeFromSuperview];
    _source=nil;
}
- (void)mouseDown:(NSEvent *)event {
    [self clearDrag];
    _origin=event.locationInWindow;
    auto row=[self rowAtPoint:[self convertPoint:_origin fromView:nil]];
    if (event.clickCount==1) _source=[_owner movableIdentifier:row];
    if (!_source) { [super mouseDown:event]; return; }
    [self.window makeFirstResponder:self];
    [self selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
}
- (NSInteger)insertionAt:(NSEvent *)event {
    auto p=[self convertPoint:event.locationInWindow fromView:nil];
    if (!self.numberOfRows || !NSPointInRect(p,self.visibleRect)) return -1;
    auto row=[self rowAtPoint:p];
    if (row<0) return self.numberOfRows;
    if (p.y>=NSMidY([self rectOfRow:row])) ++row;
    if (row<self.numberOfRows && ![_owner movableIdentifier:row]) return -1;
    return row;
}
- (void)mouseDragged:(NSEvent *)event {
    if (!_source) { [super mouseDragged:event]; return; }
    if (!_line.superview && std::abs(event.locationInWindow.y-_origin.y)<3) return;
    [self autoscroll:event];
    NSInteger row=[self insertionAt:event];
    if (row<0) { [_line removeFromSuperview]; return; }
    if (!_line) {
        _line=[NSView new];
        _line.wantsLayer=YES;
        _line.layer.backgroundColor=color(0x75dec4).CGColor;
    }
    CGFloat y=row==self.numberOfRows?NSMaxY([self rectOfRow:row-1]):NSMinY([self rectOfRow:row]);
    _line.frame=NSMakeRect(6,y-1,self.bounds.size.width-12,2);
    if (!_line.superview) [self addSubview:_line positioned:NSWindowAbove relativeTo:nil];
}
- (void)mouseUp:(NSEvent *)event {
    if (!_source) { [super mouseUp:event]; return; }
    auto source=_source;
    NSInteger row=_line.superview?[self insertionAt:event]:-1;
    [self clearDrag];
    if (row>=0) [_owner moveIdentifier:source before:row];
}
- (void)cancelOperation:(id)sender {
    if (_source) [self clearDrag];
    else [super cancelOperation:sender];
}
@end

@implementation WranglerWindow {
    __weak id<WranglerDelegate> _editor;
    ABQueue *_owner;
    WranglerList *_table;
    NSArray *_jobs;
    NSUInteger _completed,_firstWaiting;
    NSString *_state,*_shown;
    BOOL _saving,_finishing,_automatic;
    NSButton *_start,*_stop,*_review,*_clear,*_remove,*_up,*_down,*_next,*_variant,*_sheet;
    NSTextField *_count,*_message,*_estimate,*_empty,*_phase;
    NSProgressIndicator *_progress;
    LiveRenderView *_live;
    NSTimer *_timer;
}
- (instancetype)initWithEditor:(id<WranglerDelegate>)editor {
    auto w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1016,596)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:w])) return nil;
    _editor=editor;
    w.title=@"vxR Studio    /    Render Wrangler";
    w.releasedWhenClosed=NO;
    w.contentMinSize=NSMakeSize(1016,596);
    NSView *v=w.contentView;
    v.wantsLayer=YES;
    v.layer.backgroundColor=color(0x1c2027).CGColor;
    const auto top=NSViewMinYMargin, right=NSViewMinXMargin, grow=NSViewWidthSizable;
    auto title=label(v,NSMakeRect(22,543,224,30),21,YES);
    title.stringValue=@"Render Wrangler";
    title.textColor=color(0x75dec4);
    title.autoresizingMask=top;
    _count=label(v,NSMakeRect(226,547,191,20),13,YES);
    _count.autoresizingMask=top;
    auto settings=label(v,NSMakeRect(420,547,122,20),12);
    settings.stringValue=@"16 spp    ·    2 workers";
    settings.alignment=NSTextAlignmentRight;
    settings.autoresizingMask=top|right;
    _sheet=button(v,@"Contact sheet",NSMakeRect(551,539,146,35),self,@selector(contactSheet:));
    _sheet.autoresizingMask=top|right;
    _sheet.toolTip=@"Compare the selected roughness sweep or the most recent sweep.";
    _variant=button(v,@"New variant…",NSMakeRect(703,539,140,35),self,@selector(variant:));
    _variant.autoresizingMask=top|right;
    _variant.toolTip=@"Open a fresh A/B draft from the selected pin, including its settings and marks. The original stays in place.";
    auto add=button(v,@"A/B workspace…",NSMakeRect(846,539,155,35),editor,@selector(composeComparison:));
    add.autoresizingMask=top|right;
    add.toolTip=@"Return to your draft to add another comparison, or pin a selection from Studio.";
    _progress=[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(22,525,972,8)];
    _progress.autoresizingMask=top|grow;
    _progress.indeterminate=NO;
    [v addSubview:_progress];

    auto scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(22,151,372,357)];
    scroll.autoresizingMask=NSViewHeightSizable;
    scroll.hasVerticalScroller=YES;
    _table=[[WranglerList alloc] initWithFrame:scroll.bounds];
    _table.owner=self;
    _table.headerView=nil;
    _table.rowHeight=62;
    _table.backgroundColor=color(0x232933);
    _table.intercellSpacing=NSMakeSize(0,2);
    auto col=[[NSTableColumn alloc] initWithIdentifier:@"comparison"];
    col.width=370;
    [_table addTableColumn:col];
    _table.dataSource=self; _table.delegate=self;
    _table.target=self; _table.doubleAction=@selector(review:);
    scroll.documentView=_table;
    [v addSubview:scroll];
    _up=button(v,@"↑  Move up",NSMakeRect(15,105,121,34),self,@selector(move:));
    _down=button(v,@"↓  Move down",NSMakeRect(135,105,135,34),self,@selector(move:));
    _next=button(v,@"Run next",NSMakeRect(270,105,130,34),self,@selector(move:));
    _up.keyEquivalent=[NSString stringWithFormat:@"%C",(unichar)NSUpArrowFunctionKey];
    _down.keyEquivalent=[NSString stringWithFormat:@"%C",(unichar)NSDownArrowFunctionKey];
    _up.keyEquivalentModifierMask=_down.keyEquivalentModifierMask=NSEventModifierFlagOption;
    _up.toolTip=@"Move earlier (⌥↑) or drag a waiting row.";
    _down.toolTip=@"Move later (⌥↓) or drag a waiting row.";
    _next.toolTip=@"Make this the first waiting comparison. The current render continues.";
    _live=[[LiveRenderView alloc] initWithFrame:NSMakeRect(410,106,584,402)];
    _live.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_live];
    _empty=label(v,NSMakeRect(414,268,576,68),14);
    _empty.alignment=NSTextAlignmentCenter;
    _empty.maximumNumberOfLines=3;
    _empty.usesSingleLineMode=NO;
    _empty.autoresizingMask=grow|NSViewMaxYMargin|top;

    _estimate=label(v,NSMakeRect(22,72,372,21),12);
    _phase=label(v,NSMakeRect(411,72,585,21),12,YES);
    _phase.autoresizingMask=grow;
    _remove=button(v,@"Remove",NSMakeRect(15,19,90,34),self,@selector(remove:));
    _remove.toolTip=@"Remove the selected entry. Saved images and checkpoints stay on disk.";
    _clear=button(v,@"Clear finished",NSMakeRect(106,19,121,34),self,@selector(clear:));
    _clear.toolTip=@"Remove finished entries from this list and keep their files.";
    _review=button(v,@"Review A/B",NSMakeRect(229,19,112,34),self,@selector(review:));
    _message=label(v,NSMakeRect(354,25,394,22),12);
    _message.autoresizingMask=grow;
    _start=button(v,@"Start Queue",NSMakeRect(850,18,151,36),self,@selector(toggle:));
    _start.autoresizingMask=right; _start.bezelColor=color(0x227a67);
    _stop=button(v,@"Stop…",NSMakeRect(754,18,92,36),self,@selector(stop:));
    _stop.autoresizingMask=right;
    [w center];
    return self;
}
- (BOOL)running { return _owner!=nil; }
- (BOOL)adding { return _saving; }
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { return _jobs.count; }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    NSDictionary *j=_jobs[row];
    auto cell=[[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,column.width,62)];
    auto name=label(cell,NSMakeRect(12,32,227,20),13,YES);
    name.stringValue=[NSString stringWithFormat:@"%02ld    %@    ·    %@",row+1,j[@"scene"],[j[@"uhd"] boolValue]?@"4K":@"Preview"];
    name.toolTip=name.stringValue;
    auto status=label(cell,NSMakeRect(239,32,97,20),11,YES);
    status.alignment=NSTextAlignmentRight;
    const bool done=(NSUInteger)row<_completed, current=(NSUInteger)row==_completed;
    status.stringValue=done?@"SAVED":!current?((NSUInteger)row==_firstWaiting?@"UP NEXT":@"WAITING"):self.running?@"RENDERING":
        [_state isEqual:@"paused"]?@"PAUSED":[_state isEqual:@"failed"]?@"CHECK JOB":@"NEXT";
    status.textColor=color(done?0x75dec4:current?0xffbc78:(NSUInteger)row==_firstWaiting?0x9ddaf9:0xaeb8c6);
    auto info=label(cell,NSMakeRect(12,8,336,19),12);
    info.stringValue=[NSString stringWithFormat:@"%@    %.4g → %.4g    ·    %@",j[@"shader"],
        [j[@"baseline"] doubleValue],[j[@"roughness"] doubleValue],[j[@"local"] boolValue]?@"Local copy":@"Shared shader"];
    if (j[@"sweep"]) info.stringValue=[NSString stringWithFormat:@"Sweep %lu/%@   ·   %@    %.4g → %.4g",
        [j[@"step"] unsignedIntegerValue]+1,j[@"steps"],j[@"shader"],[j[@"baseline"] doubleValue],[j[@"roughness"] doubleValue]];
    info.toolTip=info.stringValue;
    return cell;
}
- (void)message:(NSString *)text warning:(BOOL)warning {
    _message.stringValue=text; _message.toolTip=text;
    _message.textColor=color(warning?0xffbc78:0xb6c1d0);
}
- (BOOL)canMove:(NSInteger)row {
    return !_saving && !_finishing && row>=0 && (NSUInteger)row>=_firstWaiting && (NSUInteger)row<_jobs.count;
}
- (NSString *)movableIdentifier:(NSInteger)row {
    return [self canMove:row]?_jobs[row][@"id"]:nil;
}
- (void)move:(NSButton *)button {
    auto row=_table.selectedRow;
    if (![self canMove:row] || !button.enabled) return;
    // A downward step drops after the next row in the original order.
    NSInteger target=button==_next?(NSInteger)_firstWaiting:button==_up?row-1:row+2;
    [self moveIdentifier:_jobs[row][@"id"] before:target];
}
- (BOOL)moveIdentifier:(NSString *)identifier before:(NSInteger)target {
    if (!identifier || target<0 || (NSUInteger)target<_firstWaiting || (NSUInteger)target>_jobs.count) return NO;
    NSUInteger from=[[_jobs valueForKey:@"id"] indexOfObject:identifier];
    if (from==NSNotFound || ![self canMove:from] || (NSUInteger)target==from || (NSUInteger)target==from+1) return NO;
    NSString *before=(NSUInteger)target<_jobs.count?_jobs[target][@"id"]:nil;
    try {
        [ABQueue moveJob:identifier beforeJob:before];
        [self reloadSelecting:identifier];
        [self message:@"Waiting order saved." warning:NO];
        return YES;
    } catch (const std::exception &e) {
        [self showWindow:nil];
        [self message:ns(e.what()) warning:YES];
        return NO;
    }
}
- (void)controls {
    NSInteger row=_table.selectedRow;
    BOOL idle=!self.running && !_saving;
    BOOL movable=[self canMove:row];
    _up.enabled=_next.enabled=movable && (NSUInteger)row>_firstWaiting;
    _down.enabled=movable && (NSUInteger)row+1<_jobs.count;
    _remove.enabled=idle && row>=0;
    _clear.enabled=idle && _completed;
    _review.enabled=row>=0 && (NSUInteger)row<_completed;
    _variant.enabled=!_saving && !_finishing && row>=0 && (NSUInteger)row<_jobs.count;
    _stop.hidden=!self.running;
    _stop.enabled=!_finishing && _completed<_jobs.count;
    _start.enabled=(!_saving || self.running) && !_finishing && _jobs.count>_completed;
    if (idle && _jobs.count>_completed &&
        [NSFileManager.defaultManager fileExistsAtPath:ns(([ABQueue directory:_jobs[_completed]]/"stop.request").string())])
        _start.enabled=NO;
    _start.title=self.running?@"Pause Queue":[_state isEqual:@"failed"]?@"Retry Queue":
                 [_state isEqual:@"paused"] || [_state isEqual:@"running"]?@"Resume Queue":@"Start Queue";
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    [self controls];
    if (!self.running && _table.selectedRow>=0) [self showJob:_table.selectedRow];
}
- (void)showJob:(NSUInteger)index {
    if (index>=_jobs.count) return;
    NSDictionary *j=_jobs[index];
    auto dir=[ABQueue directory:j];
    if (index<_completed) {
        _live.hidden=NO;
        if (![_shown isEqual:j[@"id"]]) {
            _shown=j[@"id"];
            [_live begin:@"B"];
            [_live finish:ns((dir/"B.png").string()) stopped:NO];
        }
        _empty.hidden=YES;
        _phase.stringValue=@"Comparison saved    ·    Review A/B to inspect both images";
        return;
    }
    ABTrial current;
    current.directory=dir;
    current.local=[j[@"local"] boolValue];
    auto p=current.progress();
    NSString *leg=p.name ?: @"A";
    NSString *key=[j[@"id"] stringByAppendingString:leg];
    if (![_shown isEqual:key]) {
        [_live begin:p.label ?: @"A"];
        _shown=key;
        if (self.running && _automatic) [_live restoring];
    }
    _empty.hidden=self.running || p.leg;
    _live.hidden=!_empty.hidden;
    if (!_empty.hidden) {
        _empty.stringValue=@"This comparison is pinned.\nThe live preview will appear here.";
        _phase.stringValue=@"Scene, selection and render settings saved";
        return;
    }
    unsigned scale=[j[@"uhd"] boolValue]?6:1;
    for (auto suffix:{".vxlive",".last.vxlive"})
        [_live refresh:ns((dir/(str(leg)+suffix)).string()) width:640*scale height:360*scale];
    if (!self.running) {
        if (current.stopRequested()) [_live finish:nil stopped:YES];
        else [_live paused];
    }
    if (!p.leg) return;
    if (index==_completed)
        _progress.doubleValue=100.*(index+(p.leg-1+(p.exporting?1.:p.percent/100.))/p.count)/_jobs.count;
    if (self.running) {
        _phase.stringValue=[NSString stringWithFormat:@"%@Comparison %lu of %lu    ·    Stage %d of %d    ·    %@",
                           _automatic?@"Auto resume    ·    ":@"",index+1,_jobs.count,p.leg,p.count,p.label];
    } else _phase.stringValue=[NSString stringWithFormat:@"Stage %d of %d    ·    %@",p.leg,p.count,p.label];
}
- (void)reload { [self reloadSelecting:nil]; }
- (void)contactSheet:(id)sender {
    auto row=_table.selectedRow;
    [_editor openSweep:(NSUInteger)row<_jobs.count?_jobs[row][@"sweep"]:nil];
}
- (void)reloadSelecting:(NSString *)identifier {
    NSDictionary *s=[ABQueue snapshot];
    _sheet.enabled=[s[@"sweeps"] count]>0;
    _jobs=s[@"jobs"];
    _completed=[s[@"completed"] unsignedIntegerValue];
    _firstWaiting=[ABQueue firstWaiting:s];
    if (self.running && _completed<_jobs.count) _firstWaiting=_completed+1;
    _state=s[@"state"];
    _count.stringValue=[NSString stringWithFormat:@"%lu of %lu comparisons saved",_completed,_jobs.count];
    _progress.doubleValue=_jobs.count?100.*_completed/_jobs.count:0;
    double mb=0;
    for (NSUInteger i=_completed;i<_jobs.count;++i) {
        NSDictionary *j=_jobs[i];
        mb+=640.*360*24*([j[@"uhd"] boolValue]?36:1)*([j[@"local"] boolValue]?4:3)/1e6;
    }
    _estimate.stringValue=[NSString stringWithFormat:@"RGB64 for unfinished jobs    ·    %.0f MB",mb];
    _estimate.toolTip=@"Full size of raw masters for unfinished jobs. Allow extra space for checkpoints, PNGs and EXRs.";
    [_table reloadData];
    _empty.hidden=_jobs.count!=0;
    _live.hidden=!_empty.hidden;
    if (!_jobs.count) {
        _empty.stringValue=@"Pin A in Studio, choose the resolution and click Add to Queue.\nRepeat with another variant, then start the queue.";
        _phase.stringValue=@"";
        _shown=nil;
    } else {
        NSUInteger index=identifier?[[_jobs valueForKey:@"id"] indexOfObject:identifier]:NSNotFound;
        if (index==NSNotFound) index=std::min(_completed,_jobs.count-1);
        [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
        [_table scrollRowToVisible:index];
        [self showJob:self.running?_completed:index];
    }
    [self controls];
    if (!self.running)
        [self message:[s[@"message"] length]?s[@"message"]:[_state isEqual:@"finished"]?@"All comparisons saved.":
            [_state isEqual:@"paused"]?@"Paused. Resume when ready.":@"Saved locally. Start when ready." warning:[s[@"message"] length]>0];
}
- (void)showWindow:(id)sender {
    [super showWindow:sender];
    NSInteger row=_table.selectedRow;
    NSString *selected=row>=0 && (NSUInteger)row<_jobs.count?_jobs[row][@"id"]:nil;
    try { [self reloadSelecting:selected]; }
    catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; _start.enabled=NO; }
}
- (void)remove:(id)sender {
    try {
        if (_remove.enabled) [ABQueue removeJob:_jobs[_table.selectedRow][@"id"]];
        [self reload];
    } catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
}
- (void)clear:(id)sender {
    try { if (_clear.enabled) [ABQueue clearCompleted]; [self reload]; }
    catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
}
- (void)review:(id)sender {
    if (!_review.enabled || _table.selectedRow<0) return;
    auto dir=[ABQueue directory:_jobs[_table.selectedRow]];
    // Review is read-only with respect to the queued snapshots. Studio
    // continues to guard all standalone render launches while we own a run.
    if (self.running || [_editor trialAvailable]) [_editor reviewTrial:ns((dir/"trial.json").string())];
}
- (void)variant:(id)sender {
    if (!_variant.enabled || ![_editor draftAvailable]) return;
    try {
        auto draft=[ABQueue draftForJob:_jobs[_table.selectedRow]];
        [_editor presentTrial:draft];
    } catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
}
- (void)enqueue:(const ABTrial &)trial sweep:(SweepRange)range completion:(void (^)(NSString *,NSUInteger))completion {
    if (_saving || _finishing) { completion(@"Wait for the current save to finish.",0); return; }
    _saving=YES;
    [self controls];
    auto snapshot=std::make_shared<ABTrial>(trial);
    ABQueue *queue=_owner ?: [ABQueue new];
    [queue scheduleAddition:^{
        NSString *error=nil, *identifier=nil;
        try {
            if (range.count) {
                auto pins=[ABQueue enqueueSweep:*snapshot from:range.from to:range.to count:range.count];
                identifier=pins.firstObject[@"id"];
            } else identifier=[ABQueue enqueue:*snapshot];
        }
        catch (const std::exception &e) { error=ns(e.what()); }
        dispatch_async(dispatch_get_main_queue(),^{
            self->_saving=NO;
            try {
                [self reloadSelecting:identifier];
                if (error) { completion(error,0); return; }
                NSUInteger index=[[self->_jobs valueForKey:@"id"] indexOfObject:identifier];
                if (index==NSNotFound) completion(@"The new comparison was removed from the queue.",0);
                else completion(nil,index+1);
            }
            catch (const std::exception &e) { [self controls]; completion(ns(e.what()),0); }
        });
    }];
}
- (void)pause:(id)sender {
    if (!_owner || _finishing) return;
    try {
        [_owner pause];
        _finishing=YES;
        [self controls];
        [self message:@"Saving the queue…" warning:NO];
    } catch (const std::exception &e) {
        [_editor renderDidEnd:NO];
        [self message:ns(e.what()) warning:YES];
    }
}
- (void)stop:(id)sender {
    if (!_owner || _finishing || _completed>=_jobs.count) return;
    auto owner=_owner;
    NSString *identifier=_jobs[_completed][@"id"];
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"Stop this comparison?";
    alert.informativeText=@"The active checkpoint will be discarded. Other entries stay in the queue. Choose Pause Queue to keep progress.";
    [alert addButtonWithTitle:@"Keep Rendering"];
    [alert addButtonWithTitle:@"Stop Comparison"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSAlertSecondButtonReturn || owner!=self->_owner) return;
        try {
            if (![owner stopJob:identifier]) {
                [self message:@"That comparison is no longer rendering." warning:NO];
                return;
            }
            self->_finishing=YES;
            [self controls];
            [self message:@"Stopping…" warning:NO];
        } catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
    }];
}
- (void)toggle:(id)sender {
    if (_owner) [self pause:sender];
    else [self start:NO];
}
- (BOOL)recover {
    try {
        if (![[ABQueue snapshot][@"state"] isEqual:@"running"]) return NO;
        [self showWindow:nil];
        [self start:YES];
        return YES;
    } catch (const std::exception &e) { [self showWindow:nil]; return NO; }
}
- (void)start:(BOOL)automatic {
    if (_owner || _saving || ![_editor trialAvailable]) return;
    _owner=[ABQueue new];
    _automatic=automatic;
    _shown=nil;
    try { [self reload]; }
    catch (const std::exception &e) { _owner=nil; [self message:ns(e.what()) warning:YES]; return; }
    [self message:automatic?@"Resuming the interrupted queue…":@"Preparing comparisons…" warning:NO];
    __weak WranglerWindow *weak=self;
    _timer=[NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer * __unused timer) {
        WranglerWindow *window=weak;
        if (window && window.window.visible) [window showJob:window->_completed];
    }];
    ABQueue *owner=_owner;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSString *failure=nil;
        try {
            [owner runAutomatic:automatic progress:^(NSUInteger index,NSString *text) {
                dispatch_async(dispatch_get_main_queue(),^{
                    if (owner!=self->_owner || self->_finishing) return;
                    try {
                        if (index!=self->_completed) {
                            self->_automatic=NO;
                            [self reloadSelecting:[self movableIdentifier:self->_table.selectedRow]];
                        }
                        [self message:text warning:NO];
                        [self showJob:index];
                    } catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
                });
            }];
        } catch (const std::exception &e) { failure=ns(e.what()); }
        dispatch_async(dispatch_get_main_queue(),^{
            [self->_timer invalidate]; self->_timer=nil;
            self->_owner=nil;
            self->_finishing=NO;
            [self controls];
            try { [self reload]; }
            catch (const std::exception &e) { [self message:ns(e.what()) warning:YES]; }
            if (failure) [self message:failure warning:YES];
            [self->_editor renderDidEnd:failure==nil];
        });
    });
}
@end
