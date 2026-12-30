#import "SweepWindow.h"
#import "WranglerWindow.h"
#import "SweepCanvas.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
using namespace studio;
namespace {
struct Reference {
    std::optional<ABTrial> pin;
    NSString *hash=nil;
    bool matches(const ABTrial &t,NSString *digest) const {
        return [hash isEqual:digest] && pin->source==t.source && pin->local==t.local &&
            pin->material.targets==t.material.targets && [pin->inputs isEqual:t.inputs] &&
            pin->scene.serialize()==t.scene.serialize();
    }
};
}
@implementation SweepWindow {
    __weak id<WranglerDelegate> _editor;
    NSPopUpButton *_list;
    NSTextField *_probe,*_zoom,*_status,*_count;
    NSButton *_review,*_save,*_reveal;
    SweepCanvas *_canvas;
    NSArray<NSDictionary *> *_jobs;
    NSTimer *_timer;
    NSOperationQueue *_worker;
    NSMutableIndexSet *_scheduled;
    NSUInteger _verified;
    std::shared_ptr<Reference> _reference;
    NSURL *_export;
}
- (instancetype)initWithEditor:(id<WranglerDelegate>)editor {
    auto screen=NSScreen.mainScreen.visibleFrame;
    CGFloat w=std::clamp(screen.size.width-52,1140.,1420.);
    CGFloat h=std::clamp(screen.size.height-90,630.,830.);
    auto win=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:win])) return nil;
    _editor=editor;
    _worker=[NSOperationQueue new];
    _worker.maxConcurrentOperationCount=1;
    _worker.qualityOfService=NSQualityOfServiceUtility;
    win.title=@"vxR Studio    /    Sweep contact sheet";
    win.releasedWhenClosed=NO;
    win.contentMinSize=NSMakeSize(1140,630);
    win.delegate=self;
    [win center];
    NSView *v=win.contentView;
    v.wantsLayer=YES;
    v.layer.backgroundColor=[NSColor colorWithSRGBRed:24/255. green:29/255. blue:37/255. alpha:1].CGColor;
    constexpr auto top=NSViewMinYMargin,right=NSViewMinXMargin,grow=NSViewWidthSizable;
    auto field=[&](NSRect r,CGFloat size,NSAutoresizingMaskOptions mask) {
        auto f=[NSTextField labelWithString:@""];
        f.frame=r;
        f.autoresizingMask=mask;
        f.lineBreakMode=NSLineBreakByTruncatingTail;
        f.font=[NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightMedium];
        f.textColor=[NSColor colorWithSRGBRed:.76 green:.81 blue:.88 alpha:1];
        [v addSubview:f]; return f;
    };
    auto button=[&](NSString *name,CGFloat x,CGFloat y,CGFloat width,SEL action) {
        auto b=[NSButton buttonWithTitle:name target:self action:action];
        b.frame=NSMakeRect(x,y,width,33);
        b.autoresizingMask=top|right;
        [v addSubview:b]; return b;
    };
    auto title=field(NSMakeRect(19,h-43,204,31),20,top);
    title.stringValue=@"Roughness sweep";
    title.textColor=[NSColor colorWithSRGBRed:.46 green:.87 blue:.77 alpha:1];
    _list=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(222,h-45,w-703,33) pullsDown:NO];
    _list.autoresizingMask=top|grow;
    _list.target=self; _list.action=@selector(choose:);
    [v addSubview:_list];
    button(@"Wrangler…",w-475,h-45,110,@selector(wrangler:));
    _review=button(@"Review A/B",w-361,h-45,116,@selector(review:));
    _save=button(@"Save sheet",w-241,h-45,122,@selector(save:));
    _save.toolTip=@"Save the current crop in 4K with full-precision CSV measurements.";
    _reveal=button(@"Show files",w-115,h-45,102,@selector(reveal:));
    _probe=field(NSMakeRect(19,h-82,w-611,23),14,top|grow);
    auto mode=[NSSegmentedControl segmentedControlWithLabels:@[@"Pixel",@"Patch"] trackingMode:NSSegmentSwitchTrackingSelectOne
        target:self action:@selector(mode:)];
    mode.frame=NSMakeRect(w-572,h-85,152,31);
    mode.autoresizingMask=top|right;
    mode.selectedSegment=0;
    [v addSubview:mode];
    button(@"Unpin",w-414,h-87,80,@selector(unpin:));
    button(@"−",w-314,h-87,45,@selector(minus:));
    _zoom=field(NSMakeRect(w-269,h-81,76,21),13,top|right);
    _zoom.alignment=NSTextAlignmentCenter;
    button(@"+",w-193,h-87,45,@selector(plus:));
    button(@"Fit",w-145,h-87,66,@selector(fit:));
    button(@"1:1",w-78,h-87,65,@selector(actual:));
    _canvas=[[SweepCanvas alloc] initWithFrame:NSMakeRect(18,39,w-36,h-136)];
    _canvas.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_canvas];
    _status=field(NSMakeRect(19,9,w-235,21),12,grow);
    _count=field(NSMakeRect(w-212,9,194,21),12,right);
    _count.alignment=NSTextAlignmentRight;
    _count.textColor=title.textColor;
    __weak SweepWindow *weak=self;
    _canvas.update=^(NSString *probe,NSString *zoom,BOOL canReview,BOOL canExport) {
        auto owner=weak;
        if (!owner) return;
        owner->_probe.stringValue=probe;
        owner->_zoom.stringValue=zoom;
        owner->_review.enabled=canReview;
        owner->_save.enabled=canExport;
    };
    _canvas.review=^(NSDictionary *job) {
        auto owner=weak;
        if (owner && [owner->_editor draftAvailable])
            [owner->_editor reviewTrial:ns(([ABQueue directory:job]/"trial.json").string())];
    };
    return self;
}
- (void)mode:(NSSegmentedControl *)sender { [_canvas patch:sender.selectedSegment==1]; }
- (void)unpin:(id)sender { [_canvas unpin]; }
- (void)fit:(id)sender { [_canvas fit]; }
- (void)actual:(id)sender { [_canvas actual]; }
- (void)plus:(id)sender { [_canvas zoom:2]; }
- (void)minus:(id)sender { [_canvas zoom:.5]; }
- (void)review:(id)sender { [_canvas reviewSelected]; }
- (void)wrangler:(id)sender { [_editor showWrangler:sender]; }
- (void)reveal:(id)sender {
    if (_export) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[_export]];
}
- (void)save:(id)sender {
    try {
        auto folder=[_canvas saveSheet];
        _export=[NSURL fileURLWithPath:ns((folder/"sheet.png").string())];
        _reveal.enabled=YES;
        _status.stringValue=@"Saved 3840 × 2160 sheet.png and measurements.csv    ·    Show files to reveal in Finder";
        _status.toolTip=ns(folder.string());
    } catch (const std::exception &e) { _status.stringValue=ns(e.what()); }
}
- (void)windowWillClose:(NSNotification *)note {
    [_timer invalidate]; _timer=nil;
    [_worker cancelAllOperations];
    _reference.reset();
    _jobs=nil;
    [_canvas clear];
}
- (void)showSweep:(NSString *)identifier {
    try {
        NSArray *ids=[ABQueue snapshot][@"sweeps"];
        if (!ids.count) throw std::runtime_error("Choose Sweep… in an A/B draft to queue a range of roughness values first.");
        identifier=identifier ?: ids.lastObject;
        auto jobs=[ABQueue sweepJobs:identifier];
        [_list removeAllItems];
        for (NSString *key in ids.reverseObjectEnumerator) {
            try {
                auto item=[ABQueue sweepJobs:key].firstObject;
                [_list addItemWithTitle:[NSString stringWithFormat:@"%@   /   %@     ·     %@ × %@     ·     %@",
                    item[@"scene"],item[@"shader"],item[@"steps"],[item[@"uhd"] boolValue]?@"4K":@"Preview",
                    [key substringToIndex:8]]];
                _list.lastItem.representedObject=key;
            } catch (const std::exception &) { continue; }
        }
        [_list selectItemAtIndex:[_list indexOfItemWithRepresentedObject:identifier]];
        [self showWindow:nil];
        [self.window makeFirstResponder:_canvas];
        [self loadJobs:jobs];
    } catch (const std::exception &e) {
        auto a=[NSAlert new]; a.messageText=ns(e.what()); [a runModal];
    }
}
- (void)choose:(id)sender { [self showSweep:_list.selectedItem.representedObject]; }
- (void)loadJobs:(NSArray *)jobs {
    [_timer invalidate];
    [_worker cancelAllOperations];
    _jobs=jobs;
    _reference=std::make_shared<Reference>();
    _scheduled=[NSMutableIndexSet indexSet];
    _verified=0;
    _export=nil;
    _reveal.enabled=NO;
    _status.stringValue=@"Scroll to zoom   ·   Drag to pan   ·   Click to pin   ·   Double-click B for A/B   ·   ΔY and full-frame RMSE vs A";
    _status.toolTip=nil;
    [_canvas configure:jobs];
    [self countVerified];
    __weak SweepWindow *weak=self;
    _timer=[NSTimer scheduledTimerWithTimeInterval:2 repeats:YES block:^(NSTimer *) { [weak refresh]; }];
    [self refresh];
}
- (void)countVerified {
    _count.stringValue=[NSString stringWithFormat:@"%lu of %lu verified",_verified,_jobs.count];
}
- (void)refresh {
    try {
        auto s=[ABQueue snapshot];
        NSArray *ids=[s[@"jobs"] valueForKey:@"id"];
        auto active=[s[@"completed"] unsignedIntegerValue];
        for (NSUInteger i=0;i<_jobs.count;++i) {
            if ([_scheduled containsIndex:i]) continue;
            auto job=_jobs[i];
            if (std::filesystem::exists([ABQueue directory:job]/"results.json")) {
                [_scheduled addIndex:i];
                [_canvas status:@"Verifying RGB64…" at:i+1];
                [self verify:job index:i];
                continue;
            }
            auto k=[ids indexOfObject:job[@"id"]];
            NSString *status=k==NSNotFound?@"Removed":k<active?@"Missing result":@"Waiting";
            if (k==active) {
                if ([s[@"state"] isEqual:@"running"]) status=@"Rendering…";
                if ([s[@"state"] isEqual:@"paused"]) status=@"Paused";
                if ([s[@"state"] isEqual:@"failed"]) status=@"Check Wrangler";
            }
            [_canvas status:status at:i+1];
        }
        if (_scheduled.count==_jobs.count) [_timer invalidate];
    } catch (const std::exception &e) { _status.stringValue=ns(e.what()); }
}
// Verify one pair at a time. A different sheet or close invalidates this
// reference without waiting for the current hash pass on the UI thread.
- (void)verify:(NSDictionary *)job index:(NSUInteger)i {
    auto ref=_reference;
    __weak SweepWindow *weak=self;
    [_worker addOperationWithBlock:^{
        @autoreleasepool {
            SweepFrame *a=nil,*b=nil;
            NSString *error=nil;
            try {
                auto trial=[ABQueue openSweepJob:job];
                NSString *hash=nil;
                auto rmse=trial.verifyResults(&hash);
                if (ref->pin && !ref->matches(trial,hash))
                    throw std::runtime_error("This row has a different pinned scene or RGB64 baseline.");
                b=[[SweepFrame alloc] initWithFolder:trial.directory leg:"B"];
                b->rmse=rmse;
                if (!ref->pin) {
                    a=[[SweepFrame alloc] initWithFolder:trial.directory leg:"A"];
                    ref->pin=std::move(trial);
                    ref->hash=hash;
                }
            } catch (const std::exception &e) { error=ns(e.what()); }
            dispatch_async(dispatch_get_main_queue(),^{
                auto owner=weak;
                if (!owner || owner->_reference!=ref) return;
                if (error) {
                    [owner->_canvas status:@"Verification failed" at:i+1];
                    owner->_status.stringValue=[NSString stringWithFormat:@"B%02lu   %@",i+1,error];
                    owner->_status.toolTip=error;
                    return;
                }
                if (a) [owner->_canvas install:a at:0];
                [owner->_canvas install:b at:i+1];
                ++owner->_verified;
                [owner countVerified];
            });
        }
    }];
}
@end
