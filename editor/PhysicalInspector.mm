#import "PhysicalInspector.h"
#import "StudioIO.h"
#include <charconv>
#include <sstream>

using namespace studio;

namespace {
// Scene pigments use linear RGB code values divided by 256, just as Node::getColor does.
void swatch(NSView *view,NSString *value) {
    if (!view) return;
    std::istringstream raw(str(value));
    raw.imbue(std::locale::classic());
    CGFloat rgba[]={0,0,0,1};
    for (int i=0;i<3;++i) {
        if (!(raw>>rgba[i]) || !std::isfinite(rgba[i])) return;
        rgba[i]/=256.;
    }
    auto space=CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB);
    auto color=CGColorCreate(space,rgba);
    view.layer.backgroundColor=color;
    CGColorRelease(color);
    CGColorSpaceRelease(space);
}
}

@implementation PhysicalInspector {
    __weak id<PhysicalInspectorDelegate> _editor;
    NSMutableDictionary<NSString *,NSString *> *_current;
    NSMutableDictionary<NSString *,NSTextField *> *_numbers;
    NSMutableDictionary<NSString *,NSSlider *> *_sliders;
    NSMutableDictionary<NSString *,NSNumber *> *_targets;
    NSMutableDictionary<NSString *,NSView *> *_colors;
}
- (BOOL)isFlipped { return YES; }
- (NSTextField *)caption:(NSString *)s rect:(NSRect)rect size:(CGFloat)size bold:(BOOL)bold {
    auto label=[NSTextField labelWithString:s];
    label.font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
    label.frame=rect;
    label.lineBreakMode=NSLineBreakByTruncatingTail;
    label.toolTip=s;
    [self addSubview:label];
    return label;
}
- (instancetype)initWithWidth:(CGFloat)width controls:(const PhysicalControls &)model
                       editor:(id<PhysicalInspectorDelegate>)editor {
    if (!(self=[super initWithFrame:NSMakeRect(0,0,width,1)])) return nil;
    _editor=editor;
    _targets=[NSMutableDictionary dictionary];
    _colors=[NSMutableDictionary dictionary];
    _numbers=[NSMutableDictionary dictionary];
    _sliders=[NSMutableDictionary dictionary];
    _current=[NSMutableDictionary dictionary];
    const CGFloat x=14,w=width-2*x;
    [self caption:ns(model.title) rect:NSMakeRect(x,5,w,22) size:17 bold:YES];
    [self caption:ns(model.detail) rect:NSMakeRect(x,30,w,19) size:12 bold:NO].textColor=NSColor.secondaryLabelColor;
    CGFloat y=53;
    if (model.pick || model.localCopy) {
        auto b=[NSButton buttonWithTitle:model.pick?@"Pick Focus on Surface    P":@"Make Local Copy"
            target:editor action:model.pick?@selector(pickFocus:):@selector(localMaterial:)];
        b.frame=NSMakeRect(x-4,y,w+8,30);
        b.toolTip=model.pick?@"Click a surface to focus the saved camera. Esc cancels.":
            @"Edits affect all links. Copy the shader for just this selection first to edit independently.";
        [self addSubview:b];
        y+=35;
    }
    std::string group;
    for (const auto &field:model.fields) {
        if (field.group!=group) {
            group=field.group;
            y+=7;
            [self caption:ns(group).uppercaseString rect:NSMakeRect(x,y,w,16) size:10 bold:YES].textColor=NSColor.systemTealColor;
            y+=21;
        }
        auto key=ns(field.key),value=ns(field.value);
        _current[key]=value;
        _targets[key]=@(field.target.value_or(model.index));
        const bool focus=field.key=="focusDistance";
        const bool slider=field.choices.empty() && std::isfinite(field.low) && std::isfinite(field.high)
                          && (!field.integer || field.high<=8);
        const CGFloat box=field.rgb?125:field.choices.empty()?103:119;
        const CGFloat inset=field.rgb?25:0;
        if (field.rgb) {
            auto chip=[[NSView alloc] initWithFrame:NSMakeRect(x,y+2,19,19)];
            chip.wantsLayer=YES;
            chip.layer.cornerRadius=4;
            chip.toolTip=@"Scene pigment in linear RGB, before shading";
            [self addSubview:chip];
            _colors[key]=chip;
            swatch(chip,value);
        }
        [self caption:ns(field.label) rect:NSMakeRect(x+inset,y+3,focus?w:w-box-5-inset,19) size:12 bold:NO].toolTip=key;
        if (focus) y+=21;
        if (!field.choices.empty()) {
            auto p=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(x+w-box-3,y-2,box+6,26) pullsDown:NO];
            p.identifier=key;
            p.font=[NSFont systemFontOfSize:12];
            p.toolTip=key;
            for (const auto &v:field.choices) {
                [p addItemWithTitle:v=="1"?@"On":v=="0"?@"Off":ns(unquote(v))];
                p.lastItem.representedObject=ns(v);
            }
            [p selectItemAtIndex:[p indexOfItemWithRepresentedObject:value]];
            p.target=self;
            p.action=@selector(choose:);
            [self addSubview:p];
        } else {
            auto f=[[NSTextField alloc] initWithFrame:NSMakeRect(focus?x:x+w-box,y,focus?w:box,23)];
            f.identifier=key;
            f.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
            f.alignment=NSTextAlignmentRight;
            f.stringValue=value;
            f.toolTip=value;
            f.cell.scrollable=YES;
            f.delegate=self;
            _numbers[key]=f;
            [self addSubview:f];
            if (slider) {
                auto s=[NSSlider sliderWithValue:value.doubleValue minValue:field.low maxValue:field.high
                                       target:self action:@selector(slide:)];
                s.identifier=key;
                if (field.integer) {
                    s.numberOfTickMarks=NSInteger(field.high-field.low)+1;
                    s.allowsTickMarkValuesOnly=YES;
                }
                s.frame=NSMakeRect(x,y+25,w,16);
                s.controlSize=NSControlSizeSmall;
                s.continuous=NO; // one edit and one undo step per drag
                s.toolTip=key;
                _sliders[key]=s;
                [self addSubview:s];
                y+=22;
            }
        }
        y+=31;
    }
    if (model.fields.empty()) {
        [self caption:@"Use Node for this shader’s fields." rect:NSMakeRect(x,y,w,19) size:12 bold:NO];
        y+=24;
    }
    [self setFrameSize:NSMakeSize(width,y+16)];
    return self;
}
- (BOOL)submit:(NSString *)key raw:(NSString *)raw {
    auto value=[raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([_current[key] isEqual:value]) return YES;
    if (![_editor inspector:self node:_targets[key].unsignedIntegerValue edit:key value:value]) return NO;
    _current[key]=value;
    _sliders[key].doubleValue=value.doubleValue;
    _numbers[key].toolTip=value;
    swatch(_colors[key],value);
    return YES;
}
- (BOOL)control:(NSControl *)control textShouldEndEditing:(NSText *)editor {
    return [self submit:control.identifier raw:editor.string];
}
- (void)choose:(NSPopUpButton *)p {
    if (![self.window makeFirstResponder:nil] || ![self submit:p.identifier raw:p.selectedItem.representedObject])
        [p selectItemAtIndex:[p indexOfItemWithRepresentedObject:_current[p.identifier]]];
}
- (void)slide:(NSSlider *)s {
    const double x=s.doubleValue;
    char text[64];
    auto result=std::to_chars(text,text+sizeof text,x);
    if (![self.window makeFirstResponder:nil] || result.ec!=std::errc{} ||
        ![self submit:s.identifier raw:ns(std::string(text,result.ptr))])
        s.doubleValue=_current[s.identifier].doubleValue;
    _numbers[s.identifier].stringValue=_current[s.identifier];
}
@end
