#import "RenderSetup.h"
#include "RenderFeatures.h"
#include <charconv>

using namespace studio;
namespace {
unsigned integer(NSTextField *box,const char *error) {
    const auto s=str(box.stringValue);
    unsigned result=0;
    const auto parsed=std::from_chars(s.data(),s.data()+s.size(),result);
    if (parsed.ec!=std::errc{} || parsed.ptr!=s.data()+s.size()) throw std::invalid_argument(error);
    return result;
}
}

@implementation RenderSetup {
    NSPopUpButton *_resolution,*_workers,*_caustics,*_feature;
    NSTextField *_samples,*_seed,*_tolerance,*_summary,*_budget;
    NSButton *_adaptive,*_paths,*_stats,*_denoise,*_mis,*_split,*_rng,*_run,*_edit;
    NSTableView *_nodes;
    NSSearchField *_search;
    std::vector<RenderFeature> _features;
    std::vector<size_t> _rows;
    NSArray<NSString *> *_names;
    NSString *_invalid;
    BOOL _heated;
    RenderRecipe _defaults;
    SceneFrame _sceneFrame;
}

- (instancetype)initWithDocument:(const Document &)doc name:(NSString *)name recipe:(RenderRecipe)recipe {
    auto panel=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,862,524)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:panel])) return nil;
    panel.title=@"Render Setup";
    auto v=panel.contentView;
    auto accent=[NSColor colorWithSRGBRed:.45 green:.88 blue:.77 alpha:1];
    auto add=[&](NSView *view,CGFloat x,CGFloat y,CGFloat w,CGFloat h=26) {
        view.frame=NSMakeRect(x,y,w,h);
        [v addSubview:view];
    };
    auto label=[&](NSString *title,int x,int y,int w,bool heading=false) {
        auto t=[NSTextField labelWithString:title];
        t.font=[NSFont systemFontOfSize:heading?13:12 weight:heading?NSFontWeightSemibold:NSFontWeightRegular];
        t.textColor=heading?accent:NSColor.secondaryLabelColor;
        t.lineBreakMode=NSLineBreakByTruncatingMiddle;
        add(t,x,y,w,19);
        return t;
    };
    auto menu=[&](NSArray *titles,int x,int y,int w,SEL action) {
        auto m=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        [m addItemsWithTitles:titles]; m.target=self; m.action=action;
        add(m,x,y,w,30);
        return m;
    };
    auto field=[&](int x,int y,int w,NSString *hint) {
        auto t=[NSTextField textFieldWithString:@""];
        t.font=[NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular];
        t.delegate=self; t.toolTip=hint; t.accessibilityLabel=hint;
        add(t,x,y,w,24);
        return t;
    };
    auto check=[&](NSString *title,int x,int y,int w,NSString *hint) {
        auto b=[NSButton checkboxWithTitle:title target:self action:@selector(update:)];
        b.toolTip=hint; add(b,x,y,w);
        return b;
    };
    auto command=[&](NSString *title,SetupAction action,int x,int y,int w) {
        auto b=[NSButton buttonWithTitle:title target:self action:@selector(done:)];
        b.tag=static_cast<NSInteger>(action);
        add(b,x,y,w,32);
        return b;
    };

    label(@"RENDER STILL",23,487,121,true);
    label(name,152,487,264).alignment=NSTextAlignmentRight;
    label(@"Frame",24,445,90);
    _defaults=RenderRecipe::previewFor(doc);
    _sceneFrame=SceneFrame::from(doc);
    auto sizes=[NSMutableArray array];
    for (auto f:frames) [sizes addObject:[NSString stringWithFormat:@"%u × %u   ·   %s",f.width,f.height,f.name]];
    _resolution=menu(sizes,110,440,308,@selector(update:));
    _resolution.accessibilityLabel=@"Output resolution";
    label(@"Samples",24,409,83);
    _samples=field(114,406,87,@"Samples per pixel, 1 to 4096");
    label(@"Workers",226,409,70);
    _workers=menu(@[@"1",@"2",@"3",@"4",@"5",@"6",@"7",@"8"],305,403,113,@selector(update:));
    _workers.accessibilityLabel=@"Render worker limit";
    label(@"Seed",24,373,80);
    _seed=field(114,370,123,@"Seed, 0 to 4294967295");
    _rng=check(@"Path sampling RNG",249,369,169,@"Force path-addressed random streams. Off respects the scene setting.");
    _adaptive=check(@"Adaptive sampling",22,331,175,@"Samples becomes the limit. Use at least 81 samples.");
    label(@"Tolerance",227,334,80);
    _tolerance=field(309,331,105,@"Adaptive tolerance, 0.01 to 1");
    label(@"LIGHT TRANSPORT",23,291,204,true);
    _mis=check(@"Dome MIS",22,257,168,@"Sample the sky and the material together. Required for heated air.");
    _split=check(@"Split glass paths",227,257,187,@"Trace both branches at early eligible glass interfaces.");
    label(@"Caustics",24,227,89);
    _caustics=menu(@[@"Off",@"Sphere cone",@"Sphere cone + manifold"],110,222,308,@selector(update:));
    _caustics.accessibilityLabel=@"Caustic sampling";
    _caustics.toolTip=@"For eligible glass spheres. The manifold method targets the HDR sun through a sphere with IOR 1.5.";
    _denoise=check(@"Denoise PNG and EXR",22,188,197,@"The RGB64 master remains unfiltered.");
    _stats=check(@"Performance log",227,188,188,@"Write a stats JSON. Requires a renderer built with VXR_PERF_STATS.");
    _paths=check(@"Save seven light paths and reconstruction",22,158,395,
                  @"Diffuse, specular, transmission, engraving, subsurface, emission and volume. Uses extra RAM and disk.");
    _budget=label(@"",24,129,397);
    _summary=label(@"",24,76,398);
    _summary.frame=NSMakeRect(24,76,399,46);
    _summary.usesSingleLineMode=NO;
    _summary.maximumNumberOfLines=3;
    _summary.lineBreakMode=NSLineBreakByWordWrapping;

    auto rule=[NSBox new]; rule.boxType=NSBoxSeparator; add(rule,436,77,1,432);
    label(@"SCENE CONTROLS",458,487,228,true);
    command(@"Node Editor",SetupAction::graph,713,482,130);
    _features=renderFeatures(doc);
    NSMutableArray *names=[NSMutableArray array], *choices=[NSMutableArray array];
    for (auto &node:doc.nodes()) {
        if (node.active() && node.type=="vxHeatedAir") _heated=YES;
        [names addObject:[NSString stringWithFormat:@"%@    ·    %@%@",ns(node.name),ns(node.type),
                          node.active()?@"":@"    ·    Inactive"]];
    }
    _names=names.copy;
    for (const auto &f:_features)
        [choices addObject:[NSString stringWithFormat:@"%@    ·    %zu",ns(f.title),f.nodes.size()]];
    _feature=menu(choices,454,440,389,@selector(selectFeature:));
    _feature.accessibilityLabel=@"Scene feature";
    _search=[NSSearchField new];
    _search.placeholderString=@"Find a node in this category";
    _search.delegate=self;
    add(_search,458,406,381);
    auto scroller=[NSScrollView new];
    scroller.hasVerticalScroller=YES;
    _nodes=[[NSTableView alloc] initWithFrame:NSMakeRect(0,0,375,195)];
    _nodes.headerView=nil; _nodes.rowHeight=24; _nodes.usesAlternatingRowBackgroundColors=YES;
    auto column=[[NSTableColumn alloc] initWithIdentifier:@"Name"];
    column.width=358; [_nodes addTableColumn:column];
    _nodes.delegate=self; _nodes.dataSource=self;
    _nodes.target=self; _nodes.doubleAction=@selector(editNode:);
    scroller.documentView=_nodes;
    add(scroller,458,195,381,199);
    label(@"Edit in the scene inspector",458,164,216);
    _edit=command(@"Inspect Node",SetupAction::node,698,158,145);
    [self selectFeature:nil];
    label(@"EXPERIMENTS",458,125,150,true);
    command(@"Pin A",SetupAction::compare,454,81,81).toolTip=@"Pin the current selection for an A/B roughness trial.";
    command(@"Wrangler",SetupAction::queue,536,81,97);
    command(@"Sweep",SetupAction::sweep,635,81,80).toolTip=@"Reopen the last sweep contact sheet.";
    command(@"RGB64…",SetupAction::inspect,717,81,126).toolTip=@"Inspect one or two existing RGB64 masters.";
    rule=[NSBox new]; rule.boxType=NSBoxSeparator; add(rule,22,63,816,1);
    auto reset=[NSButton buttonWithTitle:@"Reset Settings" target:self action:@selector(reset:)];
    add(reset,18,16,133,32);
    auto load=[NSButton buttonWithTitle:@"Load Settings…" target:self action:@selector(loadRecipe:)];
    load.toolTip=@"Reuse a render.plist from a Studio still with the current scene.";
    add(load,151,16,148,32);
    label(@"A/B uses its own fixed settings.",311,21,255);
    command(@"Cancel",SetupAction::cancel,576,16,103).keyEquivalent=@"\e";
    _run=command(@"Render Still",SetupAction::render,681,16,162);
    _run.keyEquivalent=@"\r";
    try { validatePreview(doc); } catch(const std::exception &e) { _invalid=ns(e.what()); }
    [self display:recipe];
    return self;
}

- (void)display:(RenderRecipe)r {
    for (size_t i=0;i<std::size(frames);++i)
        if (frames[i].width==r.width && frames[i].height==r.height) [_resolution selectItemAtIndex:i];
    [_workers selectItemAtIndex:r.workers-1];
    _samples.stringValue=@(r.samples).stringValue;
    _seed.stringValue=@(r.seed).stringValue;
    _adaptive.state=r.adaptive>0;
    _tolerance.stringValue=r.adaptive>0?@(r.adaptive).stringValue:@"0.085";
    _denoise.state=r.denoise; _paths.state=r.paths; _stats.state=r.stats;
    _mis.state=r.mis || _heated; _mis.enabled=!_heated;
    _split.state=r.splitGlass; _rng.state=r.pathRng;
    [_caustics selectItemAtIndex:r.caustics];
    [self update:nil];
}
- (void)reset:(id)sender { [self display:_defaults]; }
- (void)loadRecipe:(id)sender {
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"plist"];
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"images/editor").string())];
    panel.message=@"Choose a Studio render.plist to reuse its settings on the current scene.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK) return;
        try {
            const auto path=panel.URL.path;
            auto attrs=[NSFileManager.defaultManager attributesOfItemAtPath:path error:nil];
            if (![attrs.fileType isEqual:NSFileTypeRegular] || attrs.fileSize>65536)
                throw std::invalid_argument("Choose a Studio render.plist.");
            [self display:RenderRecipe::decode([NSDictionary dictionaryWithContentsOfFile:path])];
        } catch(const std::exception &e) {
            auto alert=[NSAlert new];
            alert.messageText=@"Could not load render settings";
            alert.informativeText=ns(e.what());
            [alert beginSheetModalForWindow:self.window completionHandler:nil];
        }
    }];
}
- (void)update:(id)sender {
    if (sender==_adaptive && _adaptive.state && _samples.integerValue<=80) _samples.stringValue=@"128";
    _tolerance.enabled=_adaptive.state;
    _split.enabled=_caustics.enabled=_mis.state;
    if (!_mis.state) { _split.state=NO; [_caustics selectItemAtIndex:0]; }
    RenderRecipe r;
    auto frame=frames[_resolution.indexOfSelectedItem];
    r.width=frame.width; r.height=frame.height;
    r.workers=unsigned(_workers.indexOfSelectedItem+1);
    r.denoise=_denoise.state; r.mis=_mis.state; r.stats=_stats.state; r.paths=_paths.state;
    r.caustics=unsigned(_caustics.indexOfSelectedItem); r.splitGlass=_split.state; r.pathRng=_rng.state;
    _budget.stringValue=[NSString stringWithFormat:@"PNG + EXR    ·    %.1f MiB RGB64%@",
        r.width*r.height*24./1048576*(r.paths?9:1),r.paths?@"    ·    Extra RAM for paths":@""];
    _run.enabled=NO;
    _summary.textColor=NSColor.systemOrangeColor;
    try {
        r.samples=integer(_samples,"Enter a whole number of samples.");
        r.seed=integer(_seed,"Enter an unsigned 32-bit seed.");
        if (_adaptive.state) {
            NSScanner *scan=[NSScanner scannerWithString:_tolerance.stringValue];
            double t;
            if (![scan scanDouble:&t] || !scan.isAtEnd || !(t>0))
                throw std::invalid_argument("Enter a tolerance between 0.01 and 1.");
            r.adaptive=t;
        }
        r.validate();
        _recipe=r;
        if (_invalid) { _summary.stringValue=_invalid; return; }
        _run.enabled=YES;
        if (_sceneFrame.differs(r.width,r.height)) {
            _summary.stringValue=[NSString stringWithFormat:
                @"The scene is %u × %u. This frame changes its aspect ratio and can stretch the image.",
                _sceneFrame.width,_sceneFrame.height];
            return;
        }
        _summary.textColor=NSColor.secondaryLabelColor;
        _summary.stringValue=[NSString stringWithFormat:@"%@%.1f million camera samples. %@",
            r.adaptive?@"Up to ":@"",double(r.width)*r.height*r.samples/1e6,
            _heated?@"Heated air requires dome MIS.":@"The scene controls lens, lighting and bounce depth."];
    } catch(const std::exception &e) { _summary.stringValue=ns(e.what()); }
}
- (void)selectFeature:(id)sender {
    if (sender==_feature) _search.stringValue=@"";
    _rows.clear();
    const auto i=_feature.indexOfSelectedItem;
    if (i>=0) for (auto n:_features.at(i).nodes)
        if (!_search.stringValue.length || [_names[n] localizedCaseInsensitiveContainsString:_search.stringValue])
            _rows.push_back(n);
    [_nodes reloadData];
    if (!_rows.empty()) [_nodes selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    _edit.enabled=!_rows.empty();
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==_search) [self selectFeature:nil];
    else [self update:note.object];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView { return _rows.size(); }
- (id)tableView:(NSTableView *)tableView objectValueForTableColumn:(NSTableColumn *)c row:(NSInteger)row {
    return _names[_rows.at(row)];
}
- (void)tableViewSelectionDidChange:(NSNotification *)n { _edit.enabled=_nodes.selectedRow>=0; }
- (void)editNode:(id)sender { if (_nodes.clickedRow>=0) [self done:_edit]; }
- (void)done:(NSButton *)sender {
    if (sender==_edit) {
        if (_nodes.selectedRow<0) return;
        _nodeIndex=_rows.at(_nodes.selectedRow);
    }
    [self update:nil];
    if (sender==_run && !_run.enabled) return;
    [self.window.sheetParent endSheet:self.window returnCode:sender.tag];
}
@end
