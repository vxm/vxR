#import "NodeCanvas.h"
#include "NodeGraph.h"
#include <algorithm>
#include <array>
#include <cmath>

using namespace studio;
namespace {
constexpr CGFloat width=196, portY=54, stride=19;
constexpr unsigned mint=0x72e2c4, amber=0xffbe78, sky=0x86c7ff, violet=0xc9abff,
                   coral=0xff8c84, muted=0xacb8cd;
NSString *text(const std::string &s) { return [NSString stringWithUTF8String:s.c_str()] ?: @"?"; }
NSColor *ink(unsigned c,CGFloat alpha=1) {
    return [NSColor colorWithSRGBRed:(c>>16)/255. green:((c>>8)&255)/255. blue:(c&255)/255. alpha:alpha];
}
unsigned tint(const std::string &key) {
    if (key=="shader") return amber;
    if (key=="source") return sky;
    if (key=="grid") return mint;
    return violet;
}
NSString *portName(const std::string &key) {
    if (key=="source") return @"Mesh";
    if (key=="imageNode") return @"Image";
    if (key=="lightImageNode") return @"Lighting";
    return text(key).capitalizedString;
}
void label(NSString *s,NSRect r,CGFloat size,unsigned color,BOOL right=NO,BOOL bold=NO) {
    auto style=[NSMutableParagraphStyle new];
    style.lineBreakMode=NSLineBreakByTruncatingTail;
    if (right) style.alignment=NSTextAlignmentRight;
    auto font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightMedium];
    [s drawInRect:r withAttributes:@{NSFontAttributeName:font,NSParagraphStyleAttributeName:style,
                                     NSForegroundColorAttributeName:ink(color)}];
}
struct Card {
    NSRect frame={};
    std::string name,type,detail;
    bool active=false,visible=false;
    NSPoint in(size_t row) const { return {NSMinX(frame),NSMinY(frame)+portY+row*stride}; }
    NSPoint out() const { return {NSMaxX(frame),NSMinY(frame)+portY}; }
};
constexpr size_t none=NSNotFound;
struct Hit {
    size_t node=none, link=none;
    bool out=false;
    bool socket() const { return out || link!=none; }
};
enum class Drag { idle, move, pan, wire };
void socket(NSPoint p,unsigned color,bool filled,bool target) {
    if (target) {
        [ink(color,.3) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x-10,p.y-10,20,20)] fill];
    }
    NSBezierPath *circle=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x-5,p.y-5,10,10)];
    [ink(filled?color:0x14191f) setFill]; [circle fill];
    [ink(filled?0x12171f:color) setStroke]; circle.lineWidth=2; [circle stroke];
}
void wire(NSPoint a,NSPoint b,unsigned color,bool hot,double scale) {
    CGFloat k=std::max(34.,std::abs(a.x-b.x)*.5);
    auto p=[NSBezierPath bezierPath];
    [p moveToPoint:a];
    [p curveToPoint:b controlPoint1:NSMakePoint(a.x+k,a.y) controlPoint2:NSMakePoint(b.x-k,b.y)];
    p.lineWidth=std::max(hot?3.:2.,1./scale);
    [ink(color,hot?1:.58) setStroke]; [p stroke];
}
}

@implementation NodeCanvas {
    NodeGraph _graph;
    std::vector<Card> _cards;
    std::vector<size_t> _order;
    size_t _selected,_receiver;
    NodeScope _scope;
    BOOL _fitted;
    CGFloat _scale;
    NSPoint _origin,_start,_original,_cursor;
    Drag _drag;
    Hit _from,_to;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    _selected=_receiver=none;
    _scale=1;
    self.accessibilityLabel=@"Scene node graph";
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (const NodeGraph &)graph { return _graph; }
- (NSUInteger)receiver { return _receiver; }
- (void)showDocument:(const Document &)doc selection:(NSInteger)index scope:(NodeScope)scope {
    _drag=Drag::idle;
    _graph=NodeGraph(doc);
    auto &nodes=doc.nodes();
    size_t selected=(size_t)index<nodes.size()?index:none;
    if (scope==NodeScopeConnected && selected==none) scope=NodeScopeAll;
    bool reset=_cards.size()!=nodes.size() || _scope!=scope || (scope==NodeScopeConnected && selected!=_selected);
    _selected=selected;
    _scope=scope;
    // Browsing other shaders keeps this surface in reach. Drop the pin
    // on structural edits instead of silently picking a different object.
    if (selected==none || nodes[selected].type!="vxShader") {
        _receiver=none;
        if (selected!=none) for (auto l:_graph.inputs[selected])
            if (_graph.links[l].key=="shader") _receiver=selected;
    } else if (_receiver>=nodes.size() || _receiver>=_cards.size() ||
               _cards[_receiver].name!=nodes[_receiver].name || _cards[_receiver].type!=nodes[_receiver].type) {
        _receiver=none;
    }
    _cards.resize(nodes.size());
    std::vector<bool> visible(nodes.size(),scope==NodeScopeAll);
    if (scope==NodeScopeShaders) {
        // Keep the receiver available as a drop target without showing
        // thousands of sibling placements that happen to share its shader.
        for (size_t i=0;i<nodes.size();++i) visible[i]=nodes[i].type=="vxShader";
        if (_receiver!=none) {
            visible[_receiver]=true;
            for (auto l:_graph.inputs[_receiver]) {
                const auto &link=_graph.links[l];
                if (link.key=="source" && link.provider) visible[*link.provider]=true;
            }
        }
    } else if (scope==NodeScopeConnected) {
        visible[selected]=true;
        // Include a prototype's inherited material and a grid's shader.
        for (auto l:_graph.inputs[selected]) if (auto parent=_graph.links[l].provider) {
            visible[*parent]=true;
            for (auto input:_graph.inputs[*parent])
                if (auto material=_graph.links[input].provider) visible[*material]=true;
        }
        for (auto l:_graph.outputs[selected]) visible[_graph.links[l].consumer]=true;
    }
    for (size_t i=0;i<nodes.size();i++) {
        auto &card=_cards[i];
        auto &n=nodes[i];
        reset |= card.visible!=visible[i] || card.type!=n.type || card.name!=n.name;
        card.name=n.name;
        card.type=n.type;
        card.active=n.active();
        card.visible=visible[i];
        card.frame.size={width,68+stride*(std::max<size_t>(1,_graph.inputs[i].size())-1)};
        auto rough=n.get("roughness");
        card.detail=n.type=="vxShader" && !rough.empty()?"Roughness  "+rough:"";
    }
    if (reset || _order.empty()) [self resetLayout];
    self.needsDisplay=YES;
}
// Arrange receivers by provider so one-to-many bindings stay together.
- (void)resetLayout {
    std::array<std::vector<size_t>,4> lanes;
    _order.clear();
    for (size_t i=0;i<_cards.size();i++) if (_cards[i].visible) {
        _order.push_back(i);
        const auto &key=_graph.outputKey(i);
        int lane=key=="shader" || key=="imageNode"?1:
                 !_graph.inputs[i].empty() || !key.empty()?2:0;
        for (auto l:_graph.inputs[i]) {
            auto &field=_graph.links[l].key;
            if (field=="grid" || field=="source") lane=3;
        }
        lanes[lane].push_back(i);
    }
    auto parent=[&](size_t i) {
        size_t first=none;
        for (auto l:_graph.inputs[i]) {
            auto &link=_graph.links[l];
            if (!link.provider || !_cards[*link.provider].visible) continue;
            if (link.key=="source" || link.key=="grid") return *link.provider;
            first=*link.provider;
        }
        return first;
    };
    CGFloat x=0,tallest=0;
    std::array<CGFloat,4> heights={};
    for (size_t k=0;k<lanes.size();++k) {
        auto &lane=lanes[k];
        if (lane.empty()) continue;
        if (k>=2) std::stable_sort(lane.begin(),lane.end(),[&](size_t a,size_t b) {
            return parent(a)<parent(b);
        });
        CGFloat y=0;
        for (auto i:lane) {
            _cards[i].frame.origin={x,y};
            y+=_cards[i].frame.size.height+14;
        }
        heights[k]=y;
        tallest=std::max(tallest,y);
        x+=width+(k==0?36:104);
    }
    for (size_t k=0;k<lanes.size();++k)
        for (auto i:lanes[k]) _cards[i].frame.origin.y+=std::floor((tallest-heights[k])*.5);
    [self fit];
    // A large placement set can shrink text to a few pixels. Open near
    // the selection in that case. An explicit Fit still shows everything.
    if (_scale<.52 && !_order.empty())
        [self centerOn:_selected!=none && _cards[_selected].visible?_selected:_order.front()];
}
- (void)fit {
    if (_order.empty() || NSIsEmptyRect(self.bounds)) { self.needsDisplay=YES; return; }
    NSRect area=_cards[_order[0]].frame;
    for (auto i:_order) area=NSUnionRect(area,_cards[i].frame);
    _scale=std::clamp(std::min((NSWidth(self.bounds)-48)/NSWidth(area),(NSHeight(self.bounds)-48)/NSHeight(area)),.00001,1.25);
    _origin={NSMidX(self.bounds)-NSMidX(area)*_scale,NSMidY(self.bounds)-NSMidY(area)*_scale};
    _fitted=YES;
    self.needsDisplay=YES;
}
- (void)setFrameSize:(NSSize)size {
    auto old=self.bounds.size;
    [super setFrameSize:size];
    if (_fitted) [self fit];
    else {
        _origin.x+=(size.width-old.width)*.5;
        _origin.y+=(size.height-old.height)*.5;
        self.needsDisplay=YES;
    }
}
- (void)centerOn:(size_t)i {
    auto frame=_cards[i].frame;
    _scale=std::max(_scale,1.);
    _origin={NSMidX(self.bounds)-NSMidX(frame)*_scale,NSMidY(self.bounds)-NSMidY(frame)*_scale};
    _fitted=NO;
    self.needsDisplay=YES;
}
- (void)revealSelection {
    if (_selected==none || !_cards[_selected].visible) [self fit];
    else [self centerOn:_selected];
}
- (NSPoint)world:(NSPoint)p { return {(p.x-_origin.x)/_scale,(p.y-_origin.y)/_scale}; }
- (NSPoint)point:(NSEvent *)e { return [self convertPoint:e.locationInWindow fromView:nil]; }
- (void)zoom:(double)factor around:(NSPoint)p {
    if (_drag!=Drag::idle || !std::isfinite(factor) || factor<=0) return;
    auto world=[self world:p];
    _scale=std::clamp(_scale*factor,.00001,4.);
    _origin={p.x-world.x*_scale,p.y-world.y*_scale};
    _fitted=NO;
    self.needsDisplay=YES;
}
- (void)zoom:(double)factor { [self zoom:factor around:NSMakePoint(NSMidX(self.bounds),NSMidY(self.bounds))]; }
- (void)scrollWheel:(NSEvent *)e {
    double delta=e.scrollingDeltaY/(e.hasPreciseScrollingDeltas?180.:6.);
    [self zoom:std::exp2(std::clamp(delta,-2.,2.)) around:[self point:e]];
}
- (void)magnifyWithEvent:(NSEvent *)e { [self zoom:1+e.magnification around:[self point:e]]; }

- (Hit)hit:(NSPoint)p {
    CGFloat reach=std::clamp(11/_scale,8.,18.);
    for (auto it=_order.rbegin();it!=_order.rend();++it) {
        size_t i=*it;
        auto &c=_cards[i];
        if (!NSPointInRect(p,NSInsetRect(c.frame,-reach,-reach))) continue;
        if (!_graph.outputKey(i).empty() && std::hypot(p.x-c.out().x,p.y-c.out().y)<reach)
            return {i,none,true};
        if (std::abs(p.x-NSMinX(c.frame))<reach) {
            auto &links=_graph.inputs[i];
            auto row=std::lround((p.y-c.in(0).y)/stride);
            if (row>=0 && size_t(row)<links.size() && std::abs(p.y-c.in(row).y)<reach)
                return {i,links[row]};
        }
        if (NSPointInRect(p,c.frame)) return {i};
    }
    return {};
}
// The whole target is a drop zone if a single socket can accept the
// connection. Two image inputs on a dome require an explicit choice.
- (Hit)destination:(NSPoint)p {
    auto h=[self hit:p];
    if (h.node==none || h.node==_from.node) return {};
    if (!_from.out) {
        if (h.link==none && _graph.accepts(h.node,_graph.links[_from.link].key)) return {h.node,none,true};
        return {};
    }
    if (h.out) return {};
    Hit match;
    for (auto l:_graph.inputs[h.node]) {
        if (h.link!=none && h.link!=l) continue;
        if (!_graph.accepts(_from.node,_graph.links[l].key)) continue;
        if (match.socket()) return {};
        match={h.node,l};
    }
    return match;
}
- (void)mouseDown:(NSEvent *)e {
    if (![self.window makeFirstResponder:self]) return;
    _start=[self point:e];
    _cursor=[self world:_start];
    _from=[self hit:_cursor]; _to={};
    if (_from.socket()) _drag=Drag::wire;
    else if (_from.node==none) {
        _original=_origin;
        _drag=Drag::pan;
    } else {
        _drag=Drag::move;
        _original=_cards[_from.node].frame.origin;
        auto first=std::find(_order.begin(),_order.end(),_from.node);
        std::rotate(first,first+1,_order.end());
    }
    self.needsDisplay=YES;
}
- (void)mouseDragged:(NSEvent *)e {
    auto p=[self point:e];
    double dx=p.x-_start.x,dy=p.y-_start.y;
    if (_drag==Drag::move) {
        _cards[_from.node].frame.origin={_original.x+dx/_scale,_original.y+dy/_scale};
        _fitted=NO;
    } else if (_drag==Drag::pan) {
        _origin={_original.x+dx,_original.y+dy};
        _fitted=NO;
    } else if (_drag==Drag::wire) {
        _cursor=[self world:p];
        _to=[self destination:_cursor];
    }
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)e {
    auto drag=_drag;
    _drag=Drag::idle;
    self.needsDisplay=YES;
    if (drag==Drag::move && _selectNode) _selectNode(_from.node);
    if (drag!=Drag::wire) return;
    auto target=[self destination:[self world:[self point:e]]];
    if (target.socket() && _connect) {
        auto source=_from.out?_from:target,input=_from.out?target:_from;
        _connect(source.node,input.node,text(_graph.links[input.link].key));
    } else if (_feedback) _feedback(@"Drop on a matching socket to change a connection.");
}
- (void)cancelOperation:(id)sender {
    if (_drag==Drag::move) _cards[_from.node].frame.origin=_original;
    if (_drag==Drag::pan) _origin=_original;
    _drag=Drag::idle;
    self.needsDisplay=YES;
}
- (void)keyDown:(NSEvent *)e {
    if (e.keyCode==53) { [self cancelOperation:nil]; return; }
    if (_drag!=Drag::idle) return;
    auto s=e.charactersIgnoringModifiers.lowercaseString;
    if ([s isEqual:@"0"]) [self fit];
    else if ([s isEqual:@"f"]) [self revealSelection];
    else if ([s isEqual:@"="] || [s isEqual:@"+"]) [self zoom:1.25];
    else if ([s isEqual:@"-"]) [self zoom:.8];
    else [super keyDown:e];
}

- (void)drawNode:(size_t)i {
    auto &c=_cards[i];
    auto &output=_graph.outputKey(i);
    auto &inputs=_graph.inputs[i];
    auto color=!output.empty()?tint(output):!inputs.empty()?sky:muted;
    bool selected=(_drag==Drag::move?_from.node:_selected)==i;
    bool target=_drag==Drag::wire && i==_to.node;
    NSRect r=c.frame;
    auto card=[NSBezierPath bezierPathWithRoundedRect:r xRadius:9 yRadius:9];
    [ink(selected?0x283e42:c.active?0x242d3a:0x1d232b) setFill]; [card fill];
    card.lineWidth=(selected || target?2:1)/std::max(.4,_scale);
    [ink(selected || target?mint:0x455265) setStroke]; [card stroke];
    if (_scale<.22) return;
    auto x=NSMinX(r)+13,y=NSMinY(r);
    CGFloat shift=inputs.empty() && output.empty()?10:0;
    label(text(c.type),NSMakeRect(x,y+6+shift,width-54,15),11,color);
    if (!c.active) label(@"OFF",NSMakeRect(x+125,y+6+shift,45,15),11,muted,YES);
    label(text(c.name),NSMakeRect(x,y+21+shift,width-26,20),14,c.active?0xf1f5fb:muted,NO,YES);
    if (!output.empty()) {
        bool compatible=_drag==Drag::wire && !_from.out && _graph.accepts(i,_graph.links[_from.link].key);
        auto p=c.out();
        if (!c.detail.empty()) label(text(c.detail),NSMakeRect(x,p.y-7,118,16),11,muted);
        label(portName(output),NSMakeRect(p.x-66,p.y-7,53,16),11,tint(output),YES,YES);
        socket(p,tint(output),true,compatible);
    }
    for (size_t row=0;row<inputs.size();++row) {
        auto p=c.in(row);
        auto &link=_graph.links[inputs[row]];
        auto shade=link.issue.empty()?tint(link.key):coral;
        bool compatible=_drag==Drag::wire && _from.out && _graph.accepts(_from.node,link.key);
        socket(p,shade,link.provider.has_value(),compatible);
        label(portName(link.key),NSMakeRect(x,p.y-7,52,16),11,shade,NO,YES);
        bool inherit=link.key=="shader" && c.type=="vxInstance";
        bool allGrids=link.key=="grid" && c.type=="vxGridGeometry";
        NSString *value=!link.name.empty()?text(link.name):!link.issue.empty()?@"Missing":
                         inherit?@"Inherited":allGrids?@"All grids":@"Unbound";
        label(value,NSMakeRect(x+54,p.y-7,output.empty()?116:68,16),11,link.issue.empty()?muted:coral,YES);
    }
}
- (NSPoint)port:(Hit)h {
    auto &c=_cards[h.node];
    if (h.out) return c.out();
    auto &inputs=_graph.inputs[h.node];
    return c.in(std::find(inputs.begin(),inputs.end(),h.link)-inputs.begin());
}
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [ink(0x151b23) setFill]; NSRectFill(dirty);
    if (_order.empty() || !(_scale>0)) {
        label(_scope==NodeScopeShaders?@"No shaders in this scene":@"No nodes in this scene",
              NSMakeRect(20,20,250,24),14,muted);
        return;
    }
    CGFloat step=24*_scale;
    while (step<14) step*=2;
    [ink(0x343e4b) setFill];
    for (CGFloat x=std::fmod(_origin.x,step);x<NSMaxX(dirty);x+=step)
        for (CGFloat y=std::fmod(_origin.y,step);y<NSMaxY(dirty);y+=step)
            NSRectFill(NSMakeRect(std::round(x),std::round(y),1,1));
    [NSGraphicsContext saveGraphicsState];
    auto transform=[NSAffineTransform transform];
    [transform translateXBy:_origin.x yBy:_origin.y];
    [transform scaleBy:_scale];
    [transform concat];
    auto start=[self world:dirty.origin];
    auto view=NSMakeRect(start.x,start.y,NSWidth(dirty)/_scale,NSHeight(dirty)/_scale);
    for (auto i:_order) {
        auto &links=_graph.inputs[i];
        for (size_t row=0;row<links.size();++row) {
            auto &link=_graph.links[links[row]];
            if (!link.provider || !_cards[*link.provider].visible) continue;
            auto a=_cards[*link.provider].out(),b=_cards[i].in(row);
            if (std::max(a.y,b.y)+4<NSMinY(view) || std::min(a.y,b.y)-4>NSMaxY(view)) continue;
            wire(a,b,tint(link.key),i==_selected || *link.provider==_selected,_scale);
        }
    }
    for (auto i:_order)
        if (NSIntersectsRect(NSInsetRect(_cards[i].frame,-12,-12),view)) [self drawNode:i];
    if (_drag==Drag::wire) {
        auto a=[self port:_from], b=_to.socket()?[self port:_to]:_cursor;
        auto color=tint(_from.out?_graph.outputKey(_from.node):_graph.links[_from.link].key);
        if (!_from.out) std::swap(a,b);
        wire(a,b,color,true,_scale);
    }
    [NSGraphicsContext restoreGraphicsState];
}
@end
