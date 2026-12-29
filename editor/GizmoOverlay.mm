#import "GizmoOverlay.h"

namespace {
using P=studio::Point;
using H=studio::Handle;

NSPoint point(P p) { return NSMakePoint(p.x,p.y); }
NSRect box(P p, double r) { return NSMakeRect(p.x-r,p.y-r,2*r,2*r); }
NSColor *ink() { return [NSColor colorWithWhite:.065 alpha:.88]; }

void stroke(NSBezierPath *path,NSColor *color,double width) {
    path.lineCapStyle=NSLineCapStyleRound;
    path.lineJoinStyle=NSLineJoinStyleRound;
    [ink() setStroke]; path.lineWidth=width+2; [path stroke];
    [color setStroke]; path.lineWidth=width; [path stroke];
}
void grip(NSBezierPath *path,NSColor *color) {
    [color setFill]; [path fill]; [ink() setStroke]; path.lineWidth=1.5; [path stroke];
}
void label(P p,NSString *text,NSColor *color) {
    NSDictionary *attr=@{NSFontAttributeName:[NSFont systemFontOfSize:11 weight:NSFontWeightBold],
                         NSForegroundColorAttributeName:color};
    auto size=[text sizeWithAttributes:attr];
    auto disc=[NSBezierPath bezierPathWithOvalInRect:box(p,9)];
    [ink() setFill]; [disc fill];
    [text drawAtPoint:NSMakePoint(p.x-size.width/2,p.y-size.height/2) withAttributes:attr];
}
}

@implementation GizmoOverlay
- (BOOL)isOpaque { return NO; }
- (NSView *)hitTest:(NSPoint)point { return nil; }
- (void)hover:(H)handle {
    if (highlight==handle) return;
    highlight=handle;
    self.needsDisplay=YES;
}
- (void)drawRect:(NSRect)rect {
    if (widget.visible()) {
        const auto c=widget.center;
        auto gold=[NSColor colorWithSRGBRed:1 green:.83 blue:.22 alpha:1];
        NSArray<NSColor *> *colors=@[[NSColor colorWithSRGBRed:1 green:.35 blue:.31 alpha:1],
                                    [NSColor colorWithSRGBRed:.36 green:.92 blue:.56 alpha:1],
                                    [NSColor colorWithSRGBRed:.32 green:.69 blue:1 alpha:1]];
        // Draw the highlighted axis last, including at ring intersections.
        for (int k=0;k<4;k++) {
            int i=k==3 ? int(highlight) : k;
            if (i<0 || i>=3 || (i==int(highlight) && k<3)) continue;
            const auto &a=widget.axes[i];
            if (!a.visible) continue;
            const bool hot=highlight==H(i);
            NSColor *color=hot?gold:colors[i];
            auto path=[NSBezierPath bezierPath];
            if (widget.tool==studio::Tool::Rotate) {
                [path moveToPoint:point(c+a.major)];
                for (int j=1;j<96;j++) [path lineToPoint:point(c+a.ring(j*2*M_PI/96))];
                [path closePath];
                stroke(path,color,hot?3:1.7);
            } else {
                P tip=c+a.tip;
                P d=a.tip*(1/widget.radius), n={-d.y,d.x};
                [path moveToPoint:point(c)];
                [path lineToPoint:point(tip-d*7)];
                stroke(path,color,hot?4:2.5);
                if (widget.tool==studio::Tool::Move) {
                    auto head=[NSBezierPath bezierPath];
                    [head moveToPoint:point(tip)];
                    [head lineToPoint:point(tip-d*14+n*6)];
                    [head lineToPoint:point(tip-d*14-n*6)];
                    [head closePath]; grip(head,color);
                } else {
                    grip([NSBezierPath bezierPathWithRect:box(tip-d*3,5.5)],color);
                }
            }
        }
        for (int i=0;i<3;i++) if (widget.axes[i].visible)
            label(c+widget.axes[i].label,@[@"X",@"Y",@"Z"][i],highlight==H(i)?gold:colors[i]);
        if (widget.tool!=studio::Tool::Rotate) {
            auto center=widget.tool==studio::Tool::Scale
                ?[NSBezierPath bezierPathWithRoundedRect:box(c,7) xRadius:2 yRadius:2]
                :[NSBezierPath bezierPathWithOvalInRect:box(c,7)];
            grip(center,highlight==H::Center?gold:NSColor.whiteColor);
        }
    }
    if (readout.length) {
        NSDictionary *attr=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium],
                             NSForegroundColorAttributeName:NSColor.whiteColor};
        auto size=[readout sizeWithAttributes:attr];
        NSRect panel=NSMakeRect(12,NSMaxY(self.bounds)-40,size.width+24,28);
        [ink() setFill]; [[NSBezierPath bezierPathWithRoundedRect:panel xRadius:6 yRadius:6] fill];
        [readout drawAtPoint:NSMakePoint(panel.origin.x+12,NSMidY(panel)-size.height/2) withAttributes:attr];
    }
}
@end
