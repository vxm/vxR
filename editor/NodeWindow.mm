#import "NodeWindow.h"
#import "NodeCanvas.h"
#import "StudioIO.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
using namespace studio;
@implementation NodeWindow {
    __weak id<NodeEditorDelegate> _editor;
    NodeCanvas *_canvas;
    NSSearchField *_search;
    NSSegmentedControl *_scope;
    NSButton *_undo,*_redo,*_inspect,*_inherit;
    NSTextField *_info,*_summary;
    NSInteger _selection;
    const Document *_document;
}
- (instancetype)initWithEditor:(id<NodeEditorDelegate>)editor {
    auto screen=NSScreen.mainScreen.visibleFrame;
    CGFloat w=std::clamp(screen.size.width-66,1060.,1370.);
    CGFloat h=std::clamp(screen.size.height-110,580.,840.);
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    if (!(self=[super initWithWindow:window])) return nil;
    _editor=editor;
    window.title=@"vxR Studio    /    Scene nodes";
    window.releasedWhenClosed=NO;
    window.contentMinSize=NSMakeSize(1060,580);
    [window center];
    NSView *v=window.contentView;
    v.wantsLayer=YES;
    v.layer.backgroundColor=[NSColor colorWithSRGBRed:.11 green:.13 blue:.16 alpha:1].CGColor;
    constexpr auto top=NSViewMinYMargin,right=NSViewMinXMargin,grow=NSViewWidthSizable;
    auto label=[&](NSRect r,CGFloat size,NSAutoresizingMaskOptions mask) {
        auto f=[NSTextField labelWithString:@""];
        f.frame=r; f.autoresizingMask=mask;
        f.lineBreakMode=NSLineBreakByTruncatingTail;
        f.font=[NSFont systemFontOfSize:size weight:NSFontWeightMedium];
        f.textColor=[NSColor colorWithSRGBRed:.76 green:.81 blue:.88 alpha:1];
        [v addSubview:f]; return f;
    };
    auto button=[&](NSString *name,CGFloat x,CGFloat y,CGFloat width,SEL action,id target,NSAutoresizingMaskOptions mask) {
        auto b=[NSButton buttonWithTitle:name target:target action:action];
        b.frame=NSMakeRect(x,y,width,33); b.autoresizingMask=mask;
        [v addSubview:b]; return b;
    };
    auto title=label(NSMakeRect(18,h-45,146,32),21,top);
    title.stringValue=@"Scene nodes";
    title.textColor=[NSColor colorWithSRGBRed:.46 green:.87 blue:.77 alpha:1];
    _search=[[NSSearchField alloc] initWithFrame:NSMakeRect(167,h-41,w-853,27)];
    _search.autoresizingMask=top|grow;
    _search.placeholderString=@"Find name or type  ↵";
    _search.sendsWholeSearchString=YES;
    _search.target=self; _search.action=@selector(find:);
    [v addSubview:_search];
    _scope=[NSSegmentedControl segmentedControlWithLabels:@[@"All nodes",@"Connected"] trackingMode:NSSegmentSwitchTrackingSelectOne
        target:self action:@selector(scope:)];
    _scope.frame=NSMakeRect(w-674,h-43,192,31);
    _scope.autoresizingMask=top|right;
    _scope.selectedSegment=0;
    [v addSubview:_scope];
    button(@"−",w-473,h-45,43,@selector(less:),self,top|right);
    button(@"+",w-430,h-45,43,@selector(more:),self,top|right);
    button(@"Fit",w-387,h-45,61,@selector(fit:),self,top|right);
    button(@"Arrange",w-326,h-45,91,@selector(arrange:),self,top|right);
    _undo=button(@"Undo",w-226,h-45,68,@selector(undo:),editor,top|right);
    _redo=button(@"Redo",w-158,h-45,68,@selector(redo:),editor,top|right);
    _inspect=button(@"Inspect",w-90,h-45,80,@selector(inspectGraphNode:),editor,top|right);
    _canvas=[[NodeCanvas alloc] initWithFrame:NSMakeRect(0,70,w,h-126)];
    _canvas.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_canvas];
    _summary=label(NSMakeRect(19,37,w-223,22),14,grow);
    _summary.textColor=title.textColor;
    _info=label(NSMakeRect(19,10,w-223,22),12,grow);
    _inherit=button(@"Inherit shader",w-175,19,154,@selector(inherit:),self,right);
    _inherit.toolTip=@"Remove the selected instance’s material override.";
    __weak NodeWindow *weak=self;
    _canvas.selectNode=^(NSUInteger index) { [weak pick:index]; };
    _canvas.connect=^(NSUInteger output,NSUInteger input,NSString *key) { [weak link:output input:input key:key]; };
    _canvas.feedback=^(NSString *text) { [weak message:text]; };
    window.initialFirstResponder=_canvas;
    return self;
}
- (void)pick:(NSUInteger)index { [_editor selectGraphNode:index]; }
- (void)link:(NSUInteger)provider input:(NSUInteger)input key:(NSString *)key {
    [_editor connectOutput:provider input:input field:key];
}
- (void)inherit:(id)sender {
    if (_selection>=0) [self link:NSNotFound input:_selection key:@"shader"];
}
- (void)message:(NSString *)message { _info.stringValue=message; _info.toolTip=message; }
- (void)fit:(id)sender { [_canvas fit]; }
- (void)more:(id)sender { [_canvas zoom:1.25]; }
- (void)less:(id)sender { [_canvas zoom:.8]; }
- (void)arrange:(id)sender { [_canvas resetLayout]; }
- (void)scope:(id)sender { [self refresh:*_document selection:_selection]; }
- (void)find:(id)sender {
    auto query=_search.stringValue;
    if (!query.length) return;
    const auto &nodes=_document->nodes();
    for (size_t i=0;i<nodes.size();++i) {
        auto k=(_selection+1+i)%nodes.size();
        if ([ns(nodes[k].name) localizedCaseInsensitiveContainsString:query] ||
            [ns(nodes[k].type) localizedCaseInsensitiveContainsString:query]) {
            [self pick:k];
            [_canvas revealSelection];
            return;
        }
    }
    [self message:@"No matching nodes. Try part of a name or a node type."];
}
- (void)refresh:(const Document &)doc selection:(NSInteger)index {
    _document=&doc; _selection=index;
    BOOL valid=(NSUInteger)index<doc.nodes().size();
    if (!valid) _scope.selectedSegment=0;
    [_scope setEnabled:valid forSegment:1];
    [_canvas showDocument:doc selection:index focused:_scope.selectedSegment==1];
    _undo.enabled=doc.canUndo();
    _redo.enabled=doc.canRedo();
    _inspect.enabled=valid;
    _inherit.hidden=YES;
    NSString *detail=@"Select a node";
    if (valid) {
        const auto &n=doc.nodes()[index];
        _inherit.hidden=n.type!="vxInstance" || n.get("shader").empty();
        detail=[NSString stringWithFormat:@"%@    /    %@",ns(n.name),ns(n.type)];
        for (auto key:{"source","shader","grid","imageNode","lightImageNode"})
            if (!n.get(key).empty()) detail=[detail stringByAppendingFormat:@"    ·    %@   %@",ns(key),ns(unquote(n.get(key)))];
    }
    _summary.stringValue=[NSString stringWithFormat:@"%@     /     %zu nodes",detail,doc.nodes().size()];
    _summary.toolTip=_summary.stringValue;
    [self message:@"Drag between matching sockets to connect   ·   Drag a card to arrange   ·   Drag the background to pan   ·   Scroll to zoom   ·   F to focus"];
}
@end
