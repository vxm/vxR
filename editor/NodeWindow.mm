#import "NodeWindow.h"
#import "NodeCanvas.h"
#import "StudioIO.h"
#include "NodeGraph.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
using namespace studio;

namespace {
const NodeLink *input(const NodeGraph &graph,size_t i,const char *key) {
    for (auto l:graph.inputs[i]) if (graph.links[l].key==key) return &graph.links[l];
    return nullptr;
}

// A missing override inherits. An explicit but dangling override must
// stay visible as a broken link, even when the mesh has a valid shader.
std::optional<size_t> boundShader(const Document &doc,const NodeGraph &graph,size_t index) {
    const auto &n=doc.nodes()[index];
    if (n.type=="vxInstance" && n.get("shader").empty()) {
        auto source=input(graph,index,"source");
        if (!source || !source->provider) return {};
        index=*source->provider;
    }
    if (auto shader=input(graph,index,"shader")) return shader->provider;
    return {};
}
}

@implementation NodeWindow {
    __weak id<NodeEditorDelegate> _editor;
    NodeCanvas *_canvas;
    NSSearchField *_search;
    NSSegmentedControl *_scope;
    NSButton *_undo,*_redo,*_inspect,*_inherit,*_shader,*_edit,*_issues;
    NSPopUpButton *_materials;
    NSTextField *_info,*_summary;
    NSInteger _selection;
    std::optional<size_t> _jump;
    BOOL _assign;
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
    _search=[[NSSearchField alloc] initWithFrame:NSMakeRect(159,h-41,w-879,27)];
    _search.autoresizingMask=top|grow;
    _search.placeholderString=@"Find a node  ↵";
    _search.toolTip=@"Find a name, type or conductor across the scene. Press Return for the next match.";
    _search.sendsWholeSearchString=YES;
    _search.target=self; _search.action=@selector(find:);
    [v addSubview:_search];
    _scope=[NSSegmentedControl segmentedControlWithLabels:@[@"All",@"Connected",@"Shaders"] trackingMode:NSSegmentSwitchTrackingSelectOne
        target:self action:@selector(scope:)];
    _scope.frame=NSMakeRect(w-711,h-43,229,31);
    _scope.autoresizingMask=top|right;
    _scope.selectedSegment=0;
    [_scope setToolTip:@"Show the shader library beside the selected surface and its prototype."
            forSegment:NodeScopeShaders];
    [v addSubview:_scope];
    button(@"−",w-473,h-45,43,@selector(less:),self,top|right);
    button(@"+",w-430,h-45,43,@selector(more:),self,top|right);
    button(@"Fit",w-387,h-45,61,@selector(fit:),self,top|right);
    button(@"Arrange",w-326,h-45,91,@selector(arrange:),self,top|right);
    _undo=button(@"Undo",w-226,h-45,68,@selector(undo:),editor,top|right);
    _redo=button(@"Redo",w-158,h-45,68,@selector(redo:),editor,top|right);
    _inspect=button(@"Inspect",w-90,h-45,80,@selector(inspectGraphNode:),editor,top|right);
    _canvas=[[NodeCanvas alloc] initWithFrame:NSMakeRect(0,103,w,h-159)];
    _canvas.autoresizingMask=grow|NSViewHeightSizable;
    [v addSubview:_canvas];
    _summary=label(NSMakeRect(19,69,w-195,22),14,grow);
    _summary.textColor=title.textColor;
    _info=label(NSMakeRect(19,7,w-38,20),12,grow);
    _issues=button(@"No issues",w-167,66,154,@selector(nextIssue:),self,right);
    _issues.toolTip=@"Reveal the next node with a broken input.";
    _materials=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(14,32,w-475,30) pullsDown:YES];
    _materials.autoresizingMask=grow;
    _materials.menu.autoenablesItems=NO;
    [v addSubview:_materials];
    _shader=button(@"Show shader",w-456,31,139,@selector(jump:),self,right);
    _edit=button(@"Edit material",w-315,31,141,@selector(editMaterial:),self,right);
    _edit.toolTip=@"Open the Material inspector on this selection, keeping placement color and local edits available.";
    _inherit=button(@"Inherit shader",w-172,31,159,@selector(inherit:),self,right);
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
- (void)editMaterial:(id)sender {
    [_editor inspectGraphNode:sender];
    [_editor showMaterialInspector:sender];
}
- (void)reveal:(NSUInteger)index {
    if (index>=_document->nodes().size()) return;
    const auto &graph=[_canvas graph];
    if (_scope.selectedSegment==NodeScopeShaders && _document->nodes()[index].type!="vxShader" &&
        !input(graph,index,"shader")) _scope.selectedSegment=NodeScopeConnected;
    [self pick:index];
    [_canvas revealSelection];
}
- (void)jump:(id)sender {
    if (_jump) [self reveal:*_jump];
    else {
        _scope.selectedSegment=NodeScopeConnected;
        [self scope:nil];
    }
}
- (void)chooseMaterial:(NSMenuItem *)item {
    if (_assign && _selection>=0) [self link:item.tag input:_selection key:@"shader"];
    else [self reveal:item.tag];
}
- (void)nextIssue:(id)sender {
    const auto &graph=[_canvas graph];
    std::optional<size_t> first;
    for (const auto &link:graph.links) if (!link.issue.empty()) {
        if (!first) first=link.consumer;
        if (_selection<0 || link.consumer>size_t(_selection)) {
            first=link.consumer;
            break;
        }
    }
    if (first) [self reveal:*first];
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
            [ns(nodes[k].type) localizedCaseInsensitiveContainsString:query] ||
            (nodes[k].type=="vxShader" && [ns(nodes[k].get("conductor")) localizedCaseInsensitiveContainsString:query])) {
            [self reveal:k];
            return;
        }
    }
    [self message:@"No matching nodes. Try part of a name or a node type."];
}
- (void)refreshMaterials {
    const auto &nodes=_document->nodes();
    const auto &graph=[_canvas graph];
    const auto i=size_t(_selection);
    const auto *node=i<nodes.size()?&nodes[i]:nullptr;
    const bool shader=node && node->type=="vxShader";
    const auto bound=node?boundShader(*_document,graph,i):std::nullopt;
    const auto *source=node?input(graph,i,"source"):nullptr;
    const bool locked=source && (!source->provider || !nodes[*source->provider].get("glassAbsorption").empty());
    _assign=node && input(graph,i,"shader") && !locked;
    _inherit.enabled=source && !node->get("shader").empty();
    _edit.enabled=shader || (node && node->active() && bound);
    _jump=bound;
    _shader.title=@"Show shader";
    _shader.toolTip=@"Select the effective shader, including inheritance through a mesh.";
    if (shader) {
        if (_canvas.receiver!=NSNotFound) _jump=_canvas.receiver;
        _shader.title=_jump?@"Back to object":@"Show links";
        _shader.toolTip=_jump?ns(nodes[*_jump].name):@"Show this shader and its direct consumers.";
    }
    _shader.enabled=_jump.has_value() || shader;
    [_materials removeAllItems];
    NSString *title=@"Browse shaders";
    if (_assign) {
        NSString *assigned=bound?ns(nodes[*bound].name):@"Select a shader";
        NSString *mode=bound && source && node->get("shader").empty()?@"Assign shader   ·   Inherited":@"Assign shader";
        title=[NSString stringWithFormat:@"%@   ·   %@",mode,assigned];
    }
    [_materials addItemWithTitle:title];
    _materials.toolTip=_assign?@"Connect a shader to the selected node. Choosing one on an instance creates an override.":
                               @"Select a shader in the graph without changing any connections.";
    for (size_t j=0;j<nodes.size();++j) {
        if (nodes[j].type!="vxShader" || (_assign && !graph.accepts(j,"shader"))) continue;
        auto item=[_materials.menu addItemWithTitle:ns(nodes[j].name) action:@selector(chooseMaterial:) keyEquivalent:@""];
        item.target=self;
        item.tag=NSInteger(j);
        if (_assign?bound==j:shader && i==j) item.state=NSControlStateValueOn;
    }
    _materials.enabled=_materials.numberOfItems>1;
}
- (void)refresh:(const Document &)doc selection:(NSInteger)index {
    _document=&doc; _selection=index;
    BOOL valid=(NSUInteger)index<doc.nodes().size();
    if (!valid && _scope.selectedSegment==NodeScopeConnected) _scope.selectedSegment=NodeScopeAll;
    [_scope setEnabled:valid forSegment:NodeScopeConnected];
    [_canvas showDocument:doc selection:index scope:NodeScope(_scope.selectedSegment)];
    _undo.enabled=doc.canUndo();
    _redo.enabled=doc.canRedo();
    _inspect.enabled=valid;
    [self refreshMaterials];
    const auto &graph=[_canvas graph];
    size_t count=0;
    NSMutableArray<NSString *> *problems=[NSMutableArray array];
    for (const auto &link:graph.links) if (!link.issue.empty()) {
        ++count;
        if (link.consumer==size_t(index))
            [problems addObject:[NSString stringWithFormat:@"%@ · %@",ns(link.key),ns(link.issue)]];
    }
    _issues.enabled=count>0;
    _issues.title=count?[NSString stringWithFormat:@"Next issue · %zu",count]:@"No link issues";
    NSString *detail=@"Select a node";
    if (valid) {
        const auto &n=doc.nodes()[index];
        detail=[NSString stringWithFormat:@"%@    /    %@",ns(n.name),ns(n.type)];
        for (auto key:{"source","shader","grid","imageNode","lightImageNode"})
            if (!n.get(key).empty()) detail=[detail stringByAppendingFormat:@"    ·    %@   %@",ns(key),ns(unquote(n.get(key)))];
    }
    _summary.stringValue=[NSString stringWithFormat:@"%@     /     %zu nodes",detail,doc.nodes().size()];
    _summary.toolTip=_summary.stringValue;
    [self message:problems.count?[problems componentsJoinedByString:@"    •    "]:
        @"Drag between matching sockets to connect   ·   Drag a card to arrange   ·   Drag the background to pan   ·   Scroll to zoom   ·   F to focus"];
}
@end
