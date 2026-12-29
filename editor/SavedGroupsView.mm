#import "SavedGroupsView.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>

namespace {
constexpr CGFloat rowHeight=29;
NSString *title(const studio::SavedGroup &group) {
    return [NSString stringWithUTF8String:group.name.c_str()] ?: @"Unnamed group";
}
}

@interface GroupRows : NSView
@end
@implementation GroupRows
- (BOOL)isFlipped { return YES; }
@end

@interface SavedGroupRow : NSView
@property(nonatomic,strong) NSButton *selectGroup;
@property(nonatomic,strong) NSButton *more;
@property(nonatomic,strong) NSTextField *count;
@end
@implementation SavedGroupRow
@end

@implementation SavedGroupsView {
    __weak id<SavedGroupsDelegate> _editor;
    NSButton *_add;
    NSScrollView *_scroll;
    GroupRows *_rows;
    NSTextField *_empty;
    NSInteger _active;
}

- (instancetype)initWithFrame:(NSRect)frame editor:(id<SavedGroupsDelegate>)editor {
    self=[super initWithFrame:frame];
    if (!self) return nil;
    _editor=editor;
    _active=-1;
    self.autoresizingMask=NSViewMaxYMargin;
    self.wantsLayer=YES;
    self.layer.backgroundColor=[NSColor colorWithSRGBRed:.14 green:.16 blue:.19 alpha:1].CGColor;

    auto heading=[NSTextField labelWithString:@"SAVED GROUPS"];
    heading.font=[NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
    heading.frame=NSMakeRect(15,frame.size.height-26,109,18);
    heading.autoresizingMask=NSViewMinYMargin;
    [self addSubview:heading];

    _add=[NSButton buttonWithTitle:@"＋ New" target:editor action:@selector(newGroup:)];
    _add.frame=NSMakeRect(frame.size.width-74,frame.size.height-30,65,25);
    _add.controlSize=NSControlSizeSmall;
    _add.toolTip=@"Name the selected objects (⌘G)";
    _add.autoresizingMask=NSViewMinYMargin;
    _add.enabled=NO;
    [self addSubview:_add];

    _empty=[NSTextField labelWithString:@"Select objects, then press ⌘G"];
    _empty.font=[NSFont systemFontOfSize:11];
    _empty.textColor=NSColor.secondaryLabelColor;
    _empty.frame=NSMakeRect(15,8,frame.size.width-20,19);
    [self addSubview:_empty];

    _scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(6,5,frame.size.width-12,frame.size.height-40)];
    _scroll.drawsBackground=NO;
    _scroll.hasVerticalScroller=YES;
    _scroll.autohidesScrollers=YES;
    _scroll.autoresizingMask=NSViewHeightSizable;
    _rows=[[GroupRows alloc] initWithFrame:_scroll.contentView.bounds];
    _rows.autoresizingMask=NSViewWidthSizable;
    _scroll.documentView=_rows;
    _scroll.hidden=YES;
    [self addSubview:_scroll];
    return self;
}

- (SavedGroupRow *)makeRow:(NSInteger)index {
    CGFloat width=NSWidth(_rows.bounds);
    auto row=[[SavedGroupRow alloc] initWithFrame:NSMakeRect(0,index*rowHeight,width,rowHeight-1)];
    row.autoresizingMask=NSViewWidthSizable;
    row.wantsLayer=YES;
    row.layer.cornerRadius=6;
    auto select=[NSButton buttonWithTitle:@"" target:_editor action:@selector(recallGroup:)];
    select.tag=index;
    select.bordered=NO;
    select.alignment=NSTextAlignmentLeft;
    select.image=[NSImage imageWithSystemSymbolName:@"folder" accessibilityDescription:nil];
    select.imagePosition=NSImageLeading;
    select.font=[NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    select.frame=NSMakeRect(8,1,width-69,26);
    select.autoresizingMask=NSViewWidthSizable;
    select.cell.lineBreakMode=NSLineBreakByTruncatingTail;
    row.selectGroup=select;
    [row addSubview:select];

    auto count=[NSTextField labelWithString:@""];
    count.font=[NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightMedium];
    count.alignment=NSTextAlignmentRight;
    count.frame=NSMakeRect(width-66,6,37,15);
    count.autoresizingMask=NSViewMinXMargin;
    row.count=count;
    [row addSubview:count];

    auto more=[NSButton buttonWithTitle:@"•••" target:self action:@selector(manage:)];
    more.bordered=NO;
    more.tag=index;
    more.frame=NSMakeRect(width-28,1,26,26);
    more.autoresizingMask=NSViewMinXMargin;
    row.more=more;
    [row addSubview:more];
    return row;
}

- (void)manage:(NSButton *)sender {
    NSMenu *menu=[NSMenu new];
    menu.autoenablesItems=NO;
    auto action=[&](NSString *text, SEL selector) {
        auto item=[menu addItemWithTitle:text action:selector keyEquivalent:@""];
        item.tag=sender.tag;
        item.target=_editor;
        return item;
    };
    action(@"Rename…",@selector(renameGroup:));
    action(@"Replace Members with Selection…",@selector(updateGroup:)).enabled=_add.enabled;
    [menu addItem:[NSMenuItem separatorItem]];
    action(@"Delete Group…",@selector(deleteGroup:));
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,NSHeight(sender.bounds)) inView:sender];
}

- (void)refresh:(const std::vector<studio::SavedGroup> &)groups matching:(NSInteger)active canCreate:(BOOL)canCreate {
    _add.enabled=canCreate;
    _empty.hidden=!groups.empty();
    _scroll.hidden=groups.empty();
    [self setFrameSize:NSMakeSize(NSWidth(self.frame),groups.empty()?60:40+rowHeight*std::min<size_t>(4,groups.size()))];
    [_rows setFrameSize:NSMakeSize(NSWidth(_scroll.contentView.bounds),rowHeight*groups.size())];
    while (_rows.subviews.count>groups.size()) [_rows.subviews.lastObject removeFromSuperview];
    for (size_t i=0;i<groups.size();++i) {
        if (_rows.subviews.count<=i) [_rows addSubview:[self makeRow:i]];
        SavedGroupRow *row=(SavedGroupRow *)_rows.subviews[i];
        NSButton *select=row.selectGroup, *more=row.more;
        NSTextField *count=row.count;
        select.title=title(groups[i]);
        select.toolTip=[@"Select " stringByAppendingString:select.title];
        more.toolTip=[@"Manage " stringByAppendingString:select.title];
        select.accessibilityLabel=select.title;
        more.accessibilityLabel=more.toolTip;
        count.stringValue=[NSString stringWithFormat:@"%zu",groups[i].members.size()];
        const BOOL chosen=active==NSInteger(i);
        select.contentTintColor=chosen?NSColor.whiteColor:NSColor.labelColor;
        count.textColor=chosen?NSColor.whiteColor:NSColor.secondaryLabelColor;
        more.contentTintColor=select.contentTintColor;
        row.layer.backgroundColor=(chosen?[NSColor colorWithSRGBRed:.12 green:.37 blue:.35 alpha:1]:NSColor.clearColor).CGColor;
        if (chosen && active!=_active) [_rows scrollRectToVisible:row.frame];
    }
    _active=active;
}
@end
