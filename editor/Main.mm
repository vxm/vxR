#import "Viewport.h"
#import "StudioIO.h"
#import "Recovery.h"
#import "ABWorkspace.h"
#import "WranglerWindow.h"
#import "SweepWindow.h"
#import "NodeWindow.h"
#import "ParticleWindow.h"
#import "InteractionWindow.h"
#include "InstanceBake.h"
#include "NodeGraph.h"
#include "Workspace.h"
#include "SceneFile.h"
#import "LiveRenderView.h"
#import "RenderSetup.h"
#import "RenderInspector.h"
#import "PhysicalInspector.h"
#include "ABMaterial.h"
#include "RenderLayers.h"
#import "SavedGroupsView.h"
#import <CommonCrypto/CommonDigest.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string_view>
#include <unordered_set>
#include <sys/resource.h>
#include <unistd.h>

using namespace studio;
namespace fs=std::filesystem;
namespace {
Document loadSceneFile(const fs::path &path) {
    return decodeSceneFile(path,readFile(path));
}
// The same conversion as Save a Copy, usable without AppKit or OpenGL.
// Publish a complete file without replacing an existing destination.
void convertScene(const fs::path &from,const fs::path &to) {
    if (!isBinaryScene(to) && to.extension()!=".vx")
        throw std::invalid_argument("Choose a .vx or .vxb output path.");
    const auto doc=loadSceneFile(from);
    const auto text=copyInDirectory(doc,from.parent_path(),to.parent_path());
    const auto encoded=encodeSceneFile(to,text);
    const auto staged=to.parent_path()/(".studio-"+str(NSUUID.UUID.UUIDString));
    writeFile(staged,encoded);
    std::error_code ec,cleanup;
    fs::create_hard_link(staged,to,ec);
    fs::remove(staged,cleanup);
    if (ec) throw std::runtime_error("Could not create "+to.string()+". "+ec.message());
    if (cleanup) throw std::runtime_error("Converted, but could not remove "+staged.string());
    std::cout<<doc.nodes().size()<<" nodes, "<<doc.groups().size()<<" groups, "
             <<encoded.size()<<" bytes at "<<to.string()<<"\n";
}
NSString *coordinateString(double x) {
    char buffer[64];
    auto result=std::to_chars(buffer,buffer+sizeof(buffer),x);
    return ns(std::string(buffer,result.ptr));
}
NSColor *rgb(unsigned value) {
    return [NSColor colorWithSRGBRed:((value>>16)&255)/255. green:((value>>8)&255)/255.
                                 blue:(value&255)/255. alpha:1];
}
void background(NSView *view,unsigned value) {
    view.wantsLayer=YES;
    view.layer.backgroundColor=rgb(value).CGColor;
}
NSTextField *label(NSView *parent,NSString *value,NSRect rect,CGFloat size,BOOL bold=NO) {
    auto t=[NSTextField labelWithString:value];
    t.frame=rect;
    t.font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
    t.textColor=rgb(bold?0xe8eaf0:0xa5aebd);
    t.lineBreakMode=NSLineBreakByTruncatingTail;
    [parent addSubview:t];
    return t;
}
NSButton *button(NSView *parent,NSString *title,NSRect frame,id target,SEL action) {
    auto b=[NSButton buttonWithTitle:title target:target action:action];
    b.frame=frame; b.font=[NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    [parent addSubview:b];
    return b;
}
void alert(NSString *message) {
    auto a=[NSAlert new]; a.messageText=@"vxR Studio"; a.informativeText=message; [a runModal];
}
bool confirmFrame(const Document &doc,const RenderRecipe &recipe,bool comparison) {
    const auto authored=SceneFrame::from(doc);
    if (!authored.differs(recipe.width,recipe.height)) return true;
    auto a=[NSAlert new];
    a.messageText=@"The output changes the scene’s aspect ratio";
    NSString *output=comparison?@"A/B trials and sweeps use 16∶9":
        [NSString stringWithFormat:@"The requested output is %u × %u",recipe.width,recipe.height];
    a.informativeText=[NSString stringWithFormat:
        @"This scene was composed at %u × %u. %@. The lens and film gate stay fixed, so the image can stretch.",
        authored.width,authored.height,output];
    [a addButtonWithTitle:@"Cancel"];
    [a addButtonWithTitle:comparison?@"Pin at 16∶9":@"Render Anyway"];
    return [a runModal]==NSAlertSecondButtonReturn;
}
// A paused preview uses a frozen copy including any unsaved edits. The
// renderer independently verifies its executable, settings and all assets
// against the checkpoint before reusing a single pixel.
NSData *previewSceneDigest(NSString *path) {
    auto bytes=[NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
    if (!bytes.length || bytes.length>UINT32_MAX) throw std::runtime_error("Cannot read the preview scene.");
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(bytes.bytes,CC_LONG(bytes.length),digest);
    return [NSData dataWithBytes:digest length:sizeof digest];
}
NSDictionary *previewRecord(NSString *folder) {
    if ([NSFileManager.defaultManager fileExistsAtPath:[folder stringByAppendingPathComponent:@"stop.request"]])
        return nil;
    auto path=[folder stringByAppendingPathComponent:@"paused.plist"];
    auto attrs=[NSFileManager.defaultManager attributesOfItemAtPath:path error:nil];
    if (![attrs.fileType isEqual:NSFileTypeRegular] || attrs.fileSize>65536) return nil;
    auto record=[NSDictionary dictionaryWithContentsOfFile:path];
    if ([record[@"format"] isEqual:@"vxRStudio.Preview.2"]) {
        try { RenderRecipe::decode(record[@"recipe"]); }
        catch (const std::exception &) { return nil; }
    } else if (![record[@"format"] isEqual:@"vxRStudio.Preview.1"] || record[@"recipe"]) return nil;
    if (![record[@"name"] isKindOfClass:NSString.class] ||
        ![record[@"digest"] isKindOfClass:NSData.class] ||
        ([record[@"running"] isEqual:@YES] &&
            (![record[@"renderer"] isKindOfClass:NSData.class] || [record[@"renderer"] length]!=CC_SHA256_DIGEST_LENGTH)) ||
        ![record[@"bytes"] isKindOfClass:NSNumber.class] ||
        ![record[@"live"] isKindOfClass:NSString.class] ||
        ![record[@"live"] isEqual:[record[@"live"] lastPathComponent]] ||
        ![[record[@"live"] pathExtension] isEqual:@"vxlive"]) return nil;
    return record;
}
void writePreviewRecord(NSString *marker,NSDictionary *record) {
    NSData *data=[NSPropertyListSerialization dataWithPropertyList:record
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    publishRecovery(str(marker),data);
}

// Only consider an in-flight job started in this Studio checkout. In
// particular, a .vxcheck alone cannot identify a recipe or imply consent to
// resume a deliberately paused, stopped or command-line job.
NSDictionary *latestInterruptedRender() {
    auto files=NSFileManager.defaultManager;
    NSDictionary *latest=nil;
    for (BOOL ab:{YES,NO}) {
        NSString *base=ns((root()/(ab?"images/editor/ab":"images/editor")).string());
        if (![[files attributesOfItemAtPath:base error:nil].fileType isEqual:NSFileTypeDirectory]) continue;
        for (NSString *name in [files contentsOfDirectoryAtPath:base error:nil]) {
            if (![[NSUUID alloc] initWithUUIDString:name]) continue;
            auto folder=[base stringByAppendingPathComponent:name];
            if (![[files attributesOfItemAtPath:folder error:nil].fileType isEqual:NSFileTypeDirectory]) continue;
            auto marker=[folder stringByAppendingPathComponent:ab?@"paused.json":@"paused.plist"];
            auto attrs=[files attributesOfItemAtPath:marker error:nil];
            if (![attrs.fileType isEqual:NSFileTypeRegular] || attrs.fileSize>65536 || !attrs.fileModificationDate ||
                (latest && [attrs.fileModificationDate compare:latest[@"date"]]!=NSOrderedDescending)) continue;
            if ([files fileExistsAtPath:[folder stringByAppendingPathComponent:@"stop.request"]] ||
                [files fileExistsAtPath:[folder stringByAppendingPathComponent:@"pause.request"]]) continue;
            if (ab) {
                if ([files fileExistsAtPath:[folder stringByAppendingPathComponent:@"results.json"]]) continue;
                NSData *data=[NSData dataWithContentsOfFile:marker];
                NSDictionary *record=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nil]:nil;
                if (![record isKindOfClass:NSDictionary.class] || ![record[@"automatic"] isEqual:@YES] ||
                    ![record[@"format"] isEqual:@"vxRStudio.Running.1"]) continue;
            } else if (![previewRecord(folder)[@"running"] isEqual:@YES]) continue;
            latest=@{@"folder":folder,@"ab":@(ab),@"date":attrs.fileModificationDate};
        }
    }
    return latest;
}
NSString *symbol(const std::string &type) {
    if (type=="vxCamera") return @"camera";
    if (type=="vxShader") return @"circle.lefthalf.filled";
    if (type=="vxImage") return @"photo";
    if (type=="vxClock") return @"clock";
    if (type=="vxRenderSettings") return @"slider.horizontal.3";
    if (type=="vxHeightField" || type=="vxPlane") return @"mountain.2";
    if (type=="vxDome" || type.find("Light")!=std::string::npos) return @"sun.max";
    if (type=="vxInstance") return @"square.stack.3d.up";
    return @"cube";
}
}

@interface InspectorView : NSView
@end
@implementation InspectorView
- (BOOL)isFlipped { return YES; }
@end

@interface SceneList : NSTableView
@property(nonatomic, weak) Viewport *viewport;
@end
@implementation SceneList
- (void)keyDown:(NSEvent *)event {
    if (![self.viewport handleShortcut:event]) [super keyDown:event];
}
@end

@interface Studio : NSObject <NSApplicationDelegate,NSWindowDelegate,NSMenuDelegate,NSTableViewDataSource,NSTableViewDelegate,
                                NSSearchFieldDelegate,NSTextFieldDelegate,ViewportDelegate,PhysicalInspectorDelegate,
                                SavedGroupsDelegate,ABWorkspaceDelegate,WranglerDelegate,NodeEditorDelegate>
@property(nonatomic,copy) NSString *initialPath;
@property(nonatomic,copy) NSString *smoke;
@end

@implementation Studio {
    NSWindow *_window;
    Viewport *_viewport;
    NSSegmentedControl *_tools, *_inspectorTabs, *_workspaces;
    NSView *_actions;
    NSPopUpButton *_scope;
    SceneList *_tree;
    NSSearchField *_search;
    NSScrollView *_properties;
    NSTextField *_info, *_count, *_feedback;
    NSButton *_undo, *_redo, *_render, *_solo;
    NSMenuItem *_renderItem,*_pauseItem;
    NSMenu *_pausedPreviews,*_pausedTrials;
    NSTask *_task;
    ABWorkspace *_workspace;
    WranglerWindow *_wrangler;
    SweepWindow *_sheet;
    NodeWindow *_graph;
    ParticleWindow *_particles,*_crowds;
    InteractionWindow *_interactions;
    std::vector<size_t> _rows;
    NSInteger _selection;
    NSIndexSet *_group;
    SavedGroupsView *_groupsView;
    NSString *_preferredGroup;
    NSInteger _matchedGroup;
    NSButton *_duplicate;
    bool _building, _closed;
    NSUInteger _initialRequest;
    NSPanel *_resultPanel;
    LiveRenderView *_livePreview;
    RenderInspector *_rawInspector;
    NSButton *_inspectPreview;
    NSTextField *_previewInfo;
    RenderRecipe _draftRecipe,_activeRecipe;
    NSButton *_stopPreview,*_revealPreview,*_pausePreview;
    NSTimer *_previewTimer;
    BOOL _stopping,_pausing,_quitWhenSaved;
    NSString *_previewPath,*_pausedFolder;
    Document _doc;
    fs::path _path;
    std::string _saved;
}

- (void)menu {
    NSMenu *main=[NSMenu new];
    auto group=^(NSString *name) {
        auto item=[main addItemWithTitle:name action:nil keyEquivalent:@""];
        item.submenu=[[NSMenu alloc] initWithTitle:name];
        return item.submenu;
    };
    auto app=group(@"vxR Studio");
    [app addItemWithTitle:@"Quit vxR Studio" action:@selector(terminate:) keyEquivalent:@"q"];
    auto file=group(@"File");
    [file addItemWithTitle:@"Open…" action:@selector(openScene:) keyEquivalent:@"o"].target=self;
    [file addItemWithTitle:@"Save" action:@selector(saveAction:) keyEquivalent:@"s"].target=self;
    [file addItemWithTitle:@"Save a Copy…" action:@selector(saveCopy:) keyEquivalent:@"S"].target=self;
    [file addItemWithTitle:@"Save Binary Copy (.vxb)…" action:@selector(binaryCopy:) keyEquivalent:@""].target=self;
    [file addItemWithTitle:@"Save Text Copy (.vx)…" action:@selector(textCopy:) keyEquivalent:@""].target=self;
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Open Copper Court" action:@selector(openCourt:) keyEquivalent:@""].target=self;
    [file addItemWithTitle:@"Open Sun Court" action:@selector(openSunCourt:) keyEquivalent:@""].target=self;
    [file addItemWithTitle:@"Open Sun Court — Formwork" action:@selector(openFormwork:) keyEquivalent:@""].target=self;
    [file addItemWithTitle:@"Open Sun Court — Gold in Sand" action:@selector(openRelics:) keyEquivalent:@""].target=self;
    [file addItemWithTitle:@"Open Gold in Sand — Anamorphic" action:@selector(openAnamorphic:) keyEquivalent:@""].target=self;
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Close Window" action:@selector(performClose:) keyEquivalent:@"w"];
    auto edit=group(@"Edit");
    [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"].target=self;
    [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"].target=self;
    [edit addItem:[NSMenuItem separatorItem]];
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    [edit addItem:[NSMenuItem separatorItem]];
    [edit addItemWithTitle:@"Duplicate Node" action:@selector(duplicate:) keyEquivalent:@"d"].target=self;
    [edit addItemWithTitle:@"New Mesh Instance" action:@selector(newInstance:) keyEquivalent:@"D"].target=self;
    [edit addItemWithTitle:@"New Group from Selection…" action:@selector(newGroup:) keyEquivalent:@"g"].target=self;
    [edit addItemWithTitle:@"Delete Node…" action:@selector(remove:) keyEquivalent:@"\x7f"].target=self;
    auto scene=group(@"Scene");
    [scene addItemWithTitle:@"Add PLY Mesh…" action:@selector(addMesh:) keyEquivalent:@"i"].target=self;
    [scene addItemWithTitle:@"Add Sphere" action:@selector(addSphere:) keyEquivalent:@""].target=self;
    [scene addItemWithTitle:@"New Shader…" action:@selector(newShader:) keyEquivalent:@""].target=self;
    [scene addItemWithTitle:@"Assign Shader…" action:@selector(assignMaterialMenu:) keyEquivalent:@""].target=self;
    [scene addItemWithTitle:@"Node Editor…" action:@selector(showNodes:) keyEquivalent:@"n"].target=self;
    [scene addItem:[NSMenuItem separatorItem]];
    [scene addItemWithTitle:@"Particle Lab…" action:@selector(showParticles:) keyEquivalent:@"p"].target=self;
    [scene addItemWithTitle:@"Crowd Lab…" action:@selector(showCrowd:) keyEquivalent:@"P"].target=self;
    [scene addItemWithTitle:@"Interaction Lab…" action:@selector(showInteractions:) keyEquivalent:@"K"].target=self;
    auto render=group(@"Render");
    _renderItem=[render addItemWithTitle:@"Render Preview" action:@selector(render:) keyEquivalent:@"r"];
    _renderItem.target=self;
    [render addItemWithTitle:@"Render Setup…" action:@selector(renderSetup:) keyEquivalent:@"R"].target=self;
    _pauseItem=[render addItemWithTitle:@"Pause Render Preview" action:@selector(togglePreviewPause:) keyEquivalent:@""];
    _pauseItem.target=self;
    _pauseItem.hidden=YES;
    auto previews=[render addItemWithTitle:@"Resume Paused Preview" action:nil keyEquivalent:@""];
    _pausedPreviews=[[NSMenu alloc] initWithTitle:previews.title];
    _pausedPreviews.delegate=self;
    previews.submenu=_pausedPreviews;
    [render addItem:[NSMenuItem separatorItem]];
    [render addItemWithTitle:@"Camera Inspector" action:@selector(showCameraInspector:) keyEquivalent:@""].target=self;
    [render addItemWithTitle:@"Pick Focus on Surface" action:@selector(pickFocus:) keyEquivalent:@""].target=self;
    [render addItemWithTitle:@"Material Inspector" action:@selector(showMaterialInspector:) keyEquivalent:@""].target=self;
    [render addItemWithTitle:@"Inspect RGB64…" action:@selector(openMasters:) keyEquivalent:@"u"].target=self;
    [render addItem:[NSMenuItem separatorItem]];
    [render addItemWithTitle:@"Pin A for Comparison" action:@selector(pinA:) keyEquivalent:@"b"].target=self;
    [render addItemWithTitle:@"Render Wrangler…" action:@selector(showWrangler:) keyEquivalent:@"j"].target=self;
    [render addItemWithTitle:@"Sweep Contact Sheet…" action:@selector(lastSweep:) keyEquivalent:@"J"].target=self;
    [render addItemWithTitle:@"Open A/B Trial…" action:@selector(openTrial:) keyEquivalent:@""].target=self;
    [render addItemWithTitle:@"Reopen Last A/B Trial" action:@selector(lastTrial:) keyEquivalent:@"B"].target=self;
    auto trials=[render addItemWithTitle:@"Paused A/B Trials" action:nil keyEquivalent:@""];
    _pausedTrials=[[NSMenu alloc] initWithTitle:trials.title];
    _pausedTrials.delegate=self;
    trials.submenu=_pausedTrials;
    auto spaces=group(@"Workspace");
    for (NSInteger i=0;i<NSInteger(workspaceNames.size());++i) {
        auto entry=[spaces addItemWithTitle:ns(workspaceNames[i]) action:@selector(workspaceMenu:)
                             keyEquivalent:[NSString stringWithFormat:@"%ld",long(i+1)]];
        entry.tag=i; entry.target=self;
    }
    NSApp.mainMenu=main;
}

- (void)buildActions {
    for (NSView *view in _actions.subviews.copy) [view removeFromSuperview];
    const auto workspace=Workspace(_workspaces.selectedSegment);
    CGFloat x=14;
    auto command=[&](NSString *name,CGFloat width,SEL selector,NSString *hint,NSInteger tag=0) {
        auto b=button(_actions,name,NSMakeRect(x,7,width,31),self,selector);
        b.toolTip=hint; b.tag=tag;
        if (x==14) b.bezelColor=rgb(0x324c4b);
        x+=width+5;
    };
    auto scope=[&](NSString *name,CGFloat width,Scope filter) {
        command(name,width,@selector(filterScope:),@"Show matching nodes in the scene list",NSInteger(filter));
    };
    switch (workspace) {
        case Workspace::scene:
            command(@"New instance",120,@selector(newInstance:),@"Create a linked placement of the selected mesh");
            command(@"Group…",88,@selector(newGroup:),@"Save the selected placements as a named group");
            command(@"Pick focus",103,@selector(pickFocus:),@"Click a surface to focus the saved camera");
            command(@"Node editor",109,@selector(showNodes:),@"Connect scene nodes");
            command(@"Binary copy…",122,@selector(binaryCopy:),@"Save and open a separate Studio .vxb scene");
            break;
        case Workspace::shaders:
            command(@"New shader…",121,@selector(newShader:),@"Start from a physical material and optionally bind the selection");
            command(@"Assign…",86,@selector(assignMaterialMenu:),@"Bind an existing shader to all selected surfaces");
            command(@"Edit material",117,@selector(showMaterialInspector:),@"Inspect the selected object’s current shader");
            scope(@"All shaders",104,Scope::shaders);
            command(@"Node editor",107,@selector(showNodes:),@"Inspect shader links and inheritance");
            command(@"Pin A",76,@selector(pinA:),@"Compare the selected surface or group");
            break;
        case Workspace::nodes:
            command(@"Open node editor",148,@selector(showNodes:),@"Wire inputs or locate unresolved connections");
            command(@"New shader…",120,@selector(newShader:),@"Add a material node");
            scope(@"Lights & images",137,Scope::light);
            scope(@"Atmosphere",116,Scope::environment);
            scope(@"All nodes",96,Scope::all);
            break;
        case Workspace::render:
            command(@"Render setup…",133,@selector(renderSetup:),@"Choose resolution, samples, paths and output");
            command(@"Camera",86,@selector(showCameraInspector:),@"Inspect the active lens");
            command(@"Pick focus",96,@selector(pickFocus:),@"Click a surface to set the focal plane");
            command(@"Pin A",76,@selector(pinA:),@"Start an A/B comparison");
            command(@"Wrangler",99,@selector(showWrangler:),@"Manage queued comparisons and sweeps");
            command(@"Contact sheet",117,@selector(lastSweep:),@"Open the last sweep");
            command(@"RGB64…",94,@selector(openMasters:),@"Inspect scene-linear values from .npy files");
            break;
        case Workspace::crowds:
            command(@"Crowd Lab",103,@selector(showCrowd:),@"Set traffic, compare steering and bake placements");
            command(@"Particle Lab",112,@selector(showParticles:),@"Simulate and bake particle placements");
            command(@"New instance",123,@selector(newInstance:),@"Make a linked instance from a mesh");
            scope(@"Instances",99,Scope::instances);
            command(@"Show source",120,@selector(showPrototype:),@"Select the prototype behind an instance");
            command(@"Select family",118,@selector(selectInstances:),@"Select all visible placements of the same mesh");
            break;
        case Workspace::agents:
            command(@"Room",90,@selector(agentSection:),@"Arrange the room and divider",0);
            command(@"Agents",93,@selector(agentSection:),@"Inspect a speaker or listener",1);
            command(@"Timing",93,@selector(agentSection:),@"Adjust reactions and speech timing",2);
            command(@"Memory",96,@selector(agentSection:),@"Explore beliefs across meetings",3);
            command(@"Crowd Lab",106,@selector(showCrowd:),@"Compare physical steering and yielding");
            break;
    }
    [self updateActions];
}
- (void)updateActions {
    const BOOL selected=[self hasSelection];
    const auto type=selected?_doc.nodes()[_selection].type:std::string();
    for (NSButton *b in _actions.subviews) {
        if (b.action==@selector(newGroup:)) b.enabled=[self canSaveGroup];
        else if (b.action==@selector(newInstance:))
            b.enabled=!_group && (type=="vxGeometry" || type=="vxInstance") && _doc.nodes()[_selection].active();
        else if (b.action==@selector(showPrototype:)) b.enabled=!_group && type=="vxInstance";
        else if (b.action==@selector(selectInstances:)) b.enabled=!_group && (type=="vxGeometry" || type=="vxInstance");
        else if (b.action==@selector(assignMaterialMenu:)) {
            const auto receivers=materialTargets(_doc,NodeGraph(_doc),[self materialSelection]);
            b.enabled=receivers.issue.empty();
            b.toolTip=b.enabled?@"Bind a compatible shader to every selected surface":ns(receivers.issue);
        }
        else if (b.action==@selector(binaryCopy:) || b.action==@selector(newShader:) ||
                 b.action==@selector(pickFocus:) || b.action==@selector(renderSetup:)) b.enabled=!_path.empty();
    }
}
- (void)workspaceMenu:(NSMenuItem *)item {
    [_window makeKeyAndOrderFront:nil];
    _workspaces.selectedSegment=item.tag;
    [self changeWorkspace:_workspaces];
}
- (void)changeWorkspace:(NSSegmentedControl *)tabs {
    if (![_window makeFirstResponder:_viewport]) { tabs.selectedSegment=tabs.tag; return; }
    tabs.tag=tabs.selectedSegment;
    const auto workspace=Workspace(tabs.selectedSegment);
    [self buildActions];
    [self setInspectorTab:inspectorFor(workspace)];
    if (workspace==Workspace::nodes) [self showNodes:nil];
}
- (void)filterScope:(NSButton *)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    [_scope selectItemAtIndex:sender.tag]; _search.stringValue=@"";
    [self reloadList];
}
- (void)changeScope:(NSPopUpButton *)sender { [self reloadList]; }
- (void)agentSection:(NSButton *)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    [self showInteractions:nil];
    [_interactions showSection:sender.tag];
}
- (void)newShader:(id)sender {
    if (_path.empty() || ![_window makeFirstResponder:_viewport]) return;
    NSAlert *dialog=[NSAlert new];
    dialog.messageText=@"New shader";
    dialog.informativeText=@"Choose a starting surface. Fine-tune the parameters in Material.";
    auto form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,326,101)];
    auto preset=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(0,69,326,29) pullsDown:NO];
    for (auto p:surfaces) [preset addItemWithTitle:ns(p.label)];
    preset.accessibilityLabel=@"Shader preset";
    auto name=[[NSTextField alloc] initWithFrame:NSMakeRect(2,38,322,25)];
    name.placeholderString=@"Shader name (automatic if blank)";
    name.accessibilityLabel=@"Shader name";
    auto targets=[self materialSelection];
    auto assign=[NSButton checkboxWithTitle:[NSString stringWithFormat:@"Assign to selection (%zu)",targets.size()]
                                    target:nil action:nil];
    assign.frame=NSMakeRect(2,3,322,26);
    const auto receivers=materialTargets(_doc,NodeGraph(_doc),targets);
    assign.enabled=receivers.issue.empty() && !receivers.dielectricOnly;
    if (!assign.enabled) {
        NSString *reason=receivers.issue.empty()?@"Glass needs a dielectric. Use Assign… to choose one.":ns(receivers.issue);
        dialog.informativeText=[@"The new shader will be added to the library. " stringByAppendingString:reason];
    }
    assign.state=assign.enabled?NSControlStateValueOn:NSControlStateValueOff;
    [form addSubview:preset]; [form addSubview:name]; [form addSubview:assign]; dialog.accessoryView=form;
    [dialog addButtonWithTitle:@"Create"]; [dialog addButtonWithTitle:@"Cancel"];
    if ([dialog runModal]!=NSAlertFirstButtonReturn) return;
    try {
        const auto i=size_t(preset.indexOfSelectedItem);
        const auto title=name.stringValue.length?str(name.stringValue):suggestion(_doc,surfaces[i].name);
        if (!assign.state) targets.clear();
        const auto shader=addMaterial(_doc,shaderBlock(title,i),targets);
        if (targets.empty()) { _selection=shader; _group=nil; _search.stringValue=@""; }
        _inspectorTabs.selectedSegment=2;
        _viewport.pickingFocus=NO;
        [self sync:NO];
        _feedback.stringValue=[@"Created  ·  " stringByAppendingString:ns(title)];
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (void)assignMaterialMenu:(id)sender {
    if (![_window makeFirstResponder:_viewport] || ![self hasSelection]) return;
    auto menu=[NSMenu new];
    const NodeGraph graph(_doc);
    const auto receivers=materialTargets(_doc,graph,[self materialSelection]);
    if (!receivers.issue.empty()) { alert(ns(receivers.issue)); return; }
    for (size_t i=0;i<_doc.nodes().size();++i) if (receivers.allows(_doc,graph,i)) {
        auto row=[menu addItemWithTitle:ns(_doc.nodes()[i].name) action:@selector(applyExistingShader:) keyEquivalent:@""];
        row.target=self; row.tag=i;
    }
    if (!menu.numberOfItems) {
        alert(receivers.dielectricOnly?@"No active dielectric shaders are available for glass.":@"Create an active shader first.");
        return;
    }
    auto anchor=[sender isKindOfClass:NSButton.class]?(NSView *)sender:_actions;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,0) inView:anchor];
}
- (void)applyExistingShader:(NSMenuItem *)sender {
    try {
        if (assignMaterial(_doc,[self materialSelection],sender.tag)) {
            _viewport.pickingFocus=NO;
            _inspectorTabs.selectedSegment=2;
            [self sync:NO];
        }
    } catch (const std::exception &e) { alert(ns(e.what())); }
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    NSApp.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    [self menu];
    const auto available=NSScreen.mainScreen.visibleFrame;
    CGFloat w=std::min(1440.,available.size.width-48), h=std::min(916.,available.size.height-80);
    CGFloat left=213, right=293, bar=98, base=34, mid=w-left-right;
    _window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    _window.delegate=self; _window.releasedWhenClosed=NO; _window.contentMinSize=NSMakeSize(1190,610);
    auto host=_window.contentView;
    background(host,0x1c2026);
    const auto top=NSViewMinYMargin, bottom=NSViewMaxYMargin, trailing=NSViewMinXMargin;
    auto header=[[NSView alloc] initWithFrame:NSMakeRect(0,h-bar,w,bar)];
    background(header,0x22272e);
    header.autoresizingMask=top|NSViewWidthSizable; [host addSubview:header];
    auto logo=label(header,@"vxR",NSMakeRect(16,bar-41,46,29),22,YES);
    logo.textColor=rgb(0x75dec4);
    label(header,@"STUDIO",NSMakeRect(64,bar-37,65,19),12,YES);
    auto icon=[&](NSString *symbol,NSString *title,CGFloat x,SEL action) {
        auto b=button(header,title,NSMakeRect(x,bar-43,39,32),self,action);
        b.image=[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:title];
        b.imagePosition=NSImageOnly; b.toolTip=title; b.accessibilityLabel=title;
        return b;
    };
    icon(@"folder",@"Open scene (⌘O)",133,@selector(openScene:));
    icon(@"square.and.arrow.down",@"Save (⌘S)",173,@selector(saveAction:));
    icon(@"doc.on.doc",@"Save a copy (⇧⌘S)",213,@selector(saveCopy:));
    NSMutableArray *names=[NSMutableArray array];
    for (auto name:workspaceNames) [names addObject:ns(name)];
    _workspaces=[NSSegmentedControl segmentedControlWithLabels:names trackingMode:NSSegmentSwitchTrackingSelectOne
                                                        target:self action:@selector(changeWorkspace:)];
    _workspaces.frame=NSMakeRect((w-560)/2,bar-42,560,32);
    _workspaces.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin;
    _workspaces.segmentDistribution=NSSegmentDistributionFillEqually;
    _workspaces.selectedSegment=0;
    _workspaces.accessibilityLabel=@"Workspace";
    for (NSInteger i=0;i<_workspaces.segmentCount;++i)
        [_workspaces setToolTip:[NSString stringWithFormat:@"%@  (⌘%ld)",names[i],long(i+1)] forSegment:i];
    [header addSubview:_workspaces];
    _undo=icon(@"arrow.uturn.backward",@"Undo (⌘Z)",w-245,@selector(undo:));
    _redo=icon(@"arrow.uturn.forward",@"Redo (⇧⌘Z)",w-205,@selector(redo:));
    _undo.autoresizingMask=trailing; _redo.autoresizingMask=trailing;
    _render=button(header,@"Render Preview",NSMakeRect(w-155,bar-44,141,34),self,@selector(render:));
    _render.bezelColor=rgb(0x227a67); _render.autoresizingMask=trailing;
    _render.toolTip=@"Render the saved camera with current edits (⌘R)";
    _actions=[[NSView alloc] initWithFrame:NSMakeRect(0,0,w,44)];
    _actions.autoresizingMask=NSViewWidthSizable;
    background(_actions,0x191e24); [header addSubview:_actions];
    _feedback=label(header,@"",NSMakeRect(w-354,12,337,19),12);
    _feedback.alignment=NSTextAlignmentRight; _feedback.autoresizingMask=trailing;
    [self buildActions];

    label(host,@"SCENE",NSMakeRect(16,h-bar-34,82,20),11,YES).autoresizingMask=top;
    _count=label(host,@"",NSMakeRect(98,h-bar-34,99,20),11);
    _count.alignment=NSTextAlignmentRight; _count.autoresizingMask=top;
    _search=[[NSSearchField alloc] initWithFrame:NSMakeRect(12,h-bar-66,left-24,25)];
    _search.placeholderString=@"Filter nodes"; _search.delegate=self; _search.autoresizingMask=top;
    [host addSubview:_search];
    _scope=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(10,h-bar-98,left-20,28) pullsDown:NO];
    for (auto name:scopeNames) [_scope addItemWithTitle:ns(name)];
    _scope.target=self; _scope.action=@selector(changeScope:); _scope.autoresizingMask=top;
    _scope.accessibilityLabel=@"Scene list category";
    _scope.toolTip=@"Filter the scene list without hiding geometry in the viewport";
    [host addSubview:_scope];
    _groupsView=[[SavedGroupsView alloc] initWithFrame:NSMakeRect(0,base+48,left,60) editor:self];
    [host addSubview:_groupsView];
    CGFloat listY=NSMaxY(_groupsView.frame);
    NSScrollView *list=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,listY,left,h-bar-105-listY)];
    list.autoresizingMask=NSViewHeightSizable;
    list.hasVerticalScroller=YES; list.drawsBackground=NO;
    _tree=[[SceneList alloc] initWithFrame:list.bounds];
    auto col=[[NSTableColumn alloc] initWithIdentifier:@"item"];
    col.width=left-5; [_tree addTableColumn:col];
    _tree.allowsMultipleSelection=YES;
    _tree.rowHeight=41; _tree.headerView=nil; _tree.backgroundColor=NSColor.clearColor;
    _tree.style=NSTableViewStyleSourceList;
    _tree.delegate=self; _tree.dataSource=self; list.documentView=_tree; [host addSubview:list];
    button(host,@"＋ Mesh",NSMakeRect(5,base+8,67,30),self,@selector(addMesh:)).autoresizingMask=bottom;
    button(host,@"Sphere",NSMakeRect(73,base+8,60,30),self,@selector(addSphere:)).autoresizingMask=bottom;
    _duplicate=button(host,@"Duplicate",NSMakeRect(134,base+8,77,30),self,@selector(duplicate:)); _duplicate.autoresizingMask=bottom;

    _viewport=[[Viewport alloc] initWithFrame:NSMakeRect(left,base,mid,h-bar-base-44)];
    if (!_viewport) { NSLog(@"Cannot create an accelerated OpenGL 3.2 context"); exit(2); }
    _viewport.autoresizingMask=NSViewHeightSizable|NSViewWidthSizable;
    _viewport.editor=self; [host addSubview:_viewport];
    _tree.viewport=_viewport;
    [_viewport attachOverlay];
    _tools=[NSSegmentedControl segmentedControlWithLabels:@[@"Select",@"Move",@"Rotate",@"Scale"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(changeTool:)];
    _tools.frame=NSMakeRect(left+8,h-bar-36,243,28); _tools.autoresizingMask=top;
    for (int i=0;i<4;i++)
        [_tools setToolTip:@[@"Select only (Q)",@"Move on world axes (W)",@"Rotate around world axes (E)",
            @"Scale on local axes or group world axes (R)"][i] forSegment:i];
    [host addSubview:_tools];
    _tools.selectedSegment=int(Tool::Move); _viewport.tool=Tool::Move;
    auto modes=[NSSegmentedControl segmentedControlWithLabels:@[@"Solid",@"Wire"] trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(mode:)];
    modes.selectedSegment=0;
    modes.frame=NSMakeRect(left+261,h-bar-36,101,28); modes.autoresizingMask=top; [host addSubview:modes];
    _solo=[NSButton checkboxWithTitle:@"Solo" target:self action:@selector(toggleSolo:)];
    _solo.frame=NSMakeRect(left+377,h-bar-34,59,24); _solo.autoresizingMask=top;
    _solo.enabled=NO;
    _solo.toolTip=@"Show only the selection in OpenGL (S). Renders still use the full scene.";
    [host addSubview:_solo];
    button(host,@"Frame",NSMakeRect(w-right-238,h-bar-37,65,30),_viewport,@selector(frameSelection:)).autoresizingMask=top|trailing;
    button(host,@"Camera",NSMakeRect(w-right-174,h-bar-37,73,30),_viewport,@selector(cameraView:)).autoresizingMask=top|trailing;
    auto setView=button(host,@"Set Camera",NSMakeRect(w-right-102,h-bar-37,98,30),_viewport,@selector(applyView:));
    setView.autoresizingMask=top|trailing; setView.toolTip=@"Use the current view as the scene camera";
    _inspectorTabs=[NSSegmentedControl segmentedControlWithLabels:@[@"Node",@"Camera",@"Material"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(switchInspector:)];
    _inspectorTabs.frame=NSMakeRect(w-right+11,h-bar-36,right-22,29);
    _inspectorTabs.segmentDistribution=NSSegmentDistributionFillEqually;
    _inspectorTabs.selectedSegment=0;
    _inspectorTabs.autoresizingMask=trailing|top;
    [host addSubview:_inspectorTabs];
    _properties=[[NSScrollView alloc] initWithFrame:NSMakeRect(w-right,base,right,h-bar-base-43)];
    _properties.hasVerticalScroller=YES; _properties.drawsBackground=NO;
    _properties.autoresizingMask=trailing|NSViewHeightSizable; [host addSubview:_properties];
    auto hints=label(host,@"⌘ Click group    Q W E R Tools    ⇧ Snap    Esc Cancel    Drag orbit    ⇧ drag pan    Scroll dolly    F Frame    C Camera    P Focus",
                     NSMakeRect(16,6,w-440,20),11);
    hints.autoresizingMask=bottom|NSViewWidthSizable;
    _info=label(host,@"",NSMakeRect(w-427,6,410,20),11);
    _info.alignment=NSTextAlignmentRight; _info.autoresizingMask=bottom|trailing;
    [_window center]; [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    // File access may wait on a macOS permission dialog or network volume.
    // Leave Open and Quit usable while reading the initial document.
    _selection=-1;
    _window.title=@"vxR Studio";
    _saved=_doc.serialize();
    if (self.smoke) {
        [self openPath:self.initialPath];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,400*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            BOOL ok=[self runSmoke];
            std::cerr<<"Studio smoke "<<(ok?"passed":"failed")<<std::endl;
            exit(ok?0:1);
        });
    } else {
        [self loadInitialScene:self.initialPath];
        _wrangler=[[WranglerWindow alloc] initWithEditor:self];
        if (![_wrangler recover]) [self recoverInterruptedRender];
    }
}

- (void)recoverInterruptedRender {
    if (_closed || _workspace || _task || _resultPanel || _wrangler.running) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        auto candidate=latestInterruptedRender();
        if (!candidate) return;
        BOOL ab=[candidate[@"ab"] boolValue];
        NSString *folder=candidate[@"folder"];
        bool busy=recoveryBusy(fs::path(str(folder))/(ab?"runner.lock":"preview.lock"));
        dispatch_async(dispatch_get_main_queue(),^{
            if (self->_closed || self->_workspace || self->_task || self->_resultPanel || self->_wrangler.running) return;
            if (busy) {
                // A surviving child keeps its lease through exit or export.
                // Re-read the record after release before making any decision.
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_main_queue(),^{
                    [self recoverInterruptedRender];
                });
            } else if (ab) {
                [self reviewTrial:[folder stringByAppendingPathComponent:@"trial.json"]];
                [self->_workspace recoverIfInterrupted];
            } else if ([previewRecord(folder)[@"running"] isEqual:@YES]) {
                [self startPreview:folder];
            }
        });
    });
}

// Switching to Copper Court while the first read is waiting on macOS
// folder access must leave the recovery menus and Quit responsive too.
- (void)loadInitialScene:(NSString *)file {
    const NSUInteger request=++_initialRequest;
    const auto path=fs::absolute(str(file)).lexically_normal();
    _feedback.stringValue=@"Opening scene…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        try {
            auto loaded=std::make_shared<Document>(loadSceneFile(path));
            dispatch_async(dispatch_get_main_queue(),^{
                if (request==self->_initialRequest && self->_path.empty() && !self->_closed)
                    [self showDocument:std::move(*loaded) path:path];
            });
        } catch (const std::exception &e) {
            NSString *message=ns(e.what());
            dispatch_async(dispatch_get_main_queue(),^{
                if (request!=self->_initialRequest || !self->_path.empty() || self->_closed) return;
                self->_feedback.stringValue=@"Open a .vx or .vxb scene";
                self->_feedback.toolTip=message;
            });
        }
    });
}

- (BOOL)hasSelection { return _selection>=0 && size_t(_selection)<_doc.nodes().size(); }
- (void)status {
    _undo.enabled=_doc.canUndo(); _redo.enabled=_doc.canRedo();
    _window.documentEdited=_doc.serialize()!=_saved;
    if (!_task) _feedback.stringValue=_window.documentEdited ? @"Unsaved changes" : @"OpenGL  •  Modeling preview";
    _window.title=[ns(_path.filename().string()) stringByAppendingString:@"   —   vxR Studio"];
    _info.stringValue=_viewport.summary;
}
- (void)reloadList {
    _building=true;
    _rows.clear();
    NSMutableIndexSet *selected=[NSMutableIndexSet indexSet];
    NSInteger row=-1;
    auto search=_search.stringValue;
    const auto scope=Scope(_scope.indexOfSelectedItem);
    for (size_t i=0;i<_doc.nodes().size();++i) {
        const auto &n=_doc.nodes()[i];
        if (!matchesScope(n,scope)) continue;
        if (search.length && ![ns(n.name) localizedCaseInsensitiveContainsString:search] &&
            ![ns(n.type) localizedCaseInsensitiveContainsString:search] &&
            ![ns(n.get("shader")) localizedCaseInsensitiveContainsString:search] &&
            ![ns(n.get("conductor")) localizedCaseInsensitiveContainsString:search]) continue;
        if (_selection==NSInteger(i)) row=_rows.size();
        if (_selection==NSInteger(i) || [_group containsIndex:i]) [selected addIndex:_rows.size()];
        _rows.push_back(i);
    }
    _count.stringValue=[NSString stringWithFormat:@"%zu / %zu",_rows.size(),_doc.nodes().size()];
    [_tree reloadData];
    [_tree selectRowIndexes:selected byExtendingSelection:NO];
    if (row>=0) [_tree scrollRowToVisible:row];
    _building=false;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { return _rows.size(); }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    const auto &n=_doc.nodes()[_rows.at(row)];
    NSTableCellView *cell=[table makeViewWithIdentifier:@"item" owner:nil];
    if (!cell) {
        cell=[[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,190,41)];
        cell.identifier=@"item";
        auto icon=[[NSImageView alloc] initWithFrame:NSMakeRect(5,9,21,22)];
        [cell addSubview:icon];
        cell.imageView=icon;
        cell.textField=label(cell,@"",NSMakeRect(35,18,139,18),13,YES);
        label(cell,@"",NSMakeRect(35,3,139,15),10).tag=21;
    }
    cell.imageView.image=[NSImage imageWithSystemSymbolName:symbol(n.type) accessibilityDescription:ns(n.type)];
    cell.imageView.contentTintColor=rgb(n.type=="vxShader"?0xe4af78:0x8edecb);
    cell.textField.stringValue=ns(n.name);
    cell.toolTip=ns(n.name);
    ((NSTextField *)[cell viewWithTag:21]).stringValue=number(n,"prototype")?@"Mesh prototype":ns(n.type);
    cell.alphaValue=n.active()?1:.38;
    return cell;
}
- (NSIndexSet *)selectionIndexes {
    if (_group) return _group;
    return [self hasSelection] ? [NSIndexSet indexSetWithIndex:_selection] : [NSIndexSet indexSet];
}
- (void)selectNodes:(NSIndexSet *)nodes primary:(NSUInteger)primary updateList:(BOOL)update {
    if (_window.firstResponder==[_window fieldEditor:NO forObject:nil] && ![_window makeFirstResponder:_viewport]) {
        [self reloadList];
        return;
    }
    _group=nodes.count>1 ? [nodes copy] : nil;
    _selection=nodes.count ? NSInteger([nodes containsIndex:primary]?primary:nodes.lastIndex) : -1;
    _viewport.selectionIndexes=nodes;
    if (update) {
        if ([self hasSelection] && std::find(_rows.begin(),_rows.end(),_selection)==_rows.end()) {
            _search.stringValue=@"";
            if (!matchesScope(_doc.nodes()[_selection],Scope(_scope.indexOfSelectedItem)))
                [_scope selectItemAtIndex:0];
        }
        [self reloadList];
    }
    [self syncSolo];
    [self inspector];
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    if (_building) return;
    auto rows=_tree.selectedRowIndexes;
    NSMutableIndexSet *nodes=[NSMutableIndexSet indexSet];
    NSUInteger primary=NSNotFound;
    for (auto r=rows.firstIndex;r!=NSNotFound;r=[rows indexGreaterThanIndex:r]) {
        const auto node=_rows.at(r);
        if (rows.count>1 && ![_viewport canGroup:node]) continue;
        if (NSInteger(r)==_tree.clickedRow) primary=node;
        [nodes addIndex:node];
    }
    // Only drawable geometry participates in a range. Preserve AppKit's
    // anchor for ordinary shift-clicks by leaving valid row selections alone.
    [self selectNodes:nodes primary:primary updateList:nodes.count!=rows.count];
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==_search) [self reloadList];
}
- (void)selectGeometry:(id)sender {
    auto nodes=[NSMutableIndexSet indexSet];
    for (auto i:_rows) if ([_viewport canGroup:i]) [nodes addIndex:i];
    if (nodes.count) [self selectNodes:nodes primary:nodes.lastIndex updateList:YES];
}
- (void)pick:(NSInteger)index { [self pick:index extending:NO]; }
- (void)pick:(NSInteger)index extending:(BOOL)extending {
    if (index>=0 && size_t(index)>=_doc.nodes().size()) return;
    NSMutableIndexSet *nodes=[NSMutableIndexSet indexSet];
    if (extending) {
        if (index<0 || ![_viewport canGroup:index]) return;
        if ([self hasSelection] && [_viewport canGroup:_selection]) [nodes addIndexes:[self selectionIndexes]];
        if ([nodes containsIndex:index]) [nodes removeIndex:index];
        else [nodes addIndex:index];
    } else if (index>=0) [nodes addIndex:index];
    [self selectNodes:nodes primary:index>=0?NSUInteger(index):NSNotFound updateList:YES];
}
- (BOOL)canSaveGroup {
    return [self hasSelection] && [_viewport canGroup:_selection];
}
- (std::vector<size_t>)selectedGeometry {
    std::vector<size_t> indices;
    auto selected=[self selectionIndexes];
    indices.reserve(selected.count);
    for (auto i=selected.firstIndex;i!=NSNotFound;i=[selected indexGreaterThanIndex:i])
        if ([_viewport canGroup:i]) indices.push_back(i);
    return indices;
}
- (NSInteger)matchingGroup {
    const auto &groups=_doc.groups();
    if (groups.empty() || ![self canSaveGroup]) return -1;
    auto selected=[self selectionIndexes];
    std::unordered_set<std::string_view> names;
    NSInteger match=-1;
    for (size_t i=0;i<groups.size();++i) {
        const auto &g=groups[i];
        if (g.members.size()!=selected.count) continue;
        if (names.empty()) {
            names.reserve(selected.count);
            for (auto n=selected.firstIndex;n!=NSNotFound;n=[selected indexGreaterThanIndex:n])
                names.insert(_doc.nodes()[n].name);
        }
        if (!std::all_of(g.members.begin(),g.members.end(),[&](const auto &name) { return names.count(name); })) continue;
        if ([_preferredGroup isEqualToString:ns(g.name)]) return i;
        if (match<0) match=i;
    }
    return match;
}
- (void)refreshGroups {
    _matchedGroup=[self matchingGroup];
    [_groupsView refresh:_doc.groups() matching:_matchedGroup canCreate:[self canSaveGroup]];
    auto list=_tree.enclosingScrollView;
    auto r=list.frame;
    const auto top=NSMaxY(r);
    r.origin.y=NSMaxY(_groupsView.frame);
    r.size.height=top-r.origin.y;
    if (!NSEqualRects(r,list.frame)) {
        list.frame=r;
        if (_tree.selectedRow>=0) [_tree scrollRowToVisible:_tree.selectedRow];
    }
}
- (void)recallGroup:(id)sender {
    const auto index=size_t([sender tag]);
    if (index>=_doc.groups().size() || ![_window makeFirstResponder:_viewport]) return;
    const auto &g=_doc.groups()[index];
    auto nodes=[NSMutableIndexSet indexSet];
    for (auto i:_doc.groupIndices(index))
        if ([_viewport canGroup:i]) [nodes addIndex:i];
    _search.stringValue=@"";
    _preferredGroup=ns(g.name);
    [self selectNodes:nodes primary:nodes.lastIndex updateList:YES];
    [self status];
    if (nodes.count<g.members.size()) {
        _feedback.stringValue=[NSString stringWithFormat:@"%lu selected    ·    %zu missing or inactive",
            (unsigned long)nodes.count,g.members.size()-nodes.count];
    }
}
- (void)nameGroup:(NSInteger)index {
    if (![_window makeFirstResponder:_viewport]) return;
    const bool create=index<0;
    if ((create && ![self canSaveGroup]) || (!create && size_t(index)>=_doc.groups().size())) return;
    const auto indices=create?[self selectedGeometry]:std::vector<size_t>{};
    auto a=[NSAlert new];
    a.messageText=create?@"New group":@"Rename group";
    a.informativeText=create?[NSString stringWithFormat:@"Name this selection of %zu %@. Save the scene to keep it.",indices.size(),
        indices.size()==1?@"object":@"objects"]:@"Choose a new name for this group.";
    auto field=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,310,26)];
    field.placeholderString=@"Group name";
    field.stringValue=create?@"":ns(_doc.groups()[index].name);
    field.accessibilityLabel=@"Group name";
    a.accessoryView=field;
    [a addButtonWithTitle:create?@"Create Group":@"Rename"];
    [a addButtonWithTitle:@"Cancel"];
    a.window.initialFirstResponder=field;
    while ([a runModal]==NSAlertFirstButtonReturn) {
        NSString *name=[field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        try {
            if (create) _doc.createGroup(str(name),indices);
            else _doc.renameGroup(index,str(name));
            _preferredGroup=name;
            [self inspector];
            [self status];
            break;
        } catch (const std::exception &e) {
            a.informativeText=ns(e.what());
            NSBeep();
        }
    }
    [_window makeFirstResponder:_viewport];
}
- (void)newGroup:(id)sender { [self nameGroup:-1]; }
- (void)renameGroup:(id)sender { [self nameGroup:[sender tag]]; }
- (void)updateGroup:(id)sender {
    const auto index=size_t([sender tag]);
    if (index>=_doc.groups().size() || ![_window makeFirstResponder:_viewport] || ![self canSaveGroup]) return;
    const auto &g=_doc.groups()[index];
    const auto members=[self selectedGeometry];
    auto a=[NSAlert new];
    a.messageText=[NSString stringWithFormat:@"Update “%@”?",ns(g.name)];
    a.informativeText=[NSString stringWithFormat:@"Replace the saved selection with the current one? All objects stay in the scene.\n\nSaved    %zu      Selected    %zu",
        g.members.size(),members.size()];
    [a addButtonWithTitle:@"Update Group"]; [a addButtonWithTitle:@"Cancel"];
    if ([a runModal]!=NSAlertFirstButtonReturn) return;
    try {
        _doc.updateGroup(index,members);
        _preferredGroup=ns(_doc.groups()[index].name);
        [self inspector]; [self status];
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)deleteGroup:(id)sender {
    const auto index=size_t([sender tag]);
    if (index>=_doc.groups().size() || ![_window makeFirstResponder:_viewport]) return;
    auto a=[NSAlert new];
    a.messageText=[NSString stringWithFormat:@"Delete “%@”?",ns(_doc.groups()[index].name)];
    a.informativeText=@"Only the group will be removed. Its objects stay in the scene.";
    [a addButtonWithTitle:@"Cancel"]; [a addButtonWithTitle:@"Delete Group"];
    if ([a runModal]!=NSAlertSecondButtonReturn) return;
    try {
        _doc.deleteGroup(index);
        [self inspector]; [self status];
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)removeFromGroup:(NSButton *)sender { [self pick:sender.tag extending:YES]; }
- (void)inspectOne:(NSButton *)sender { [self pick:sender.tag]; }
- (void)inspectGroup:(NSView *)v width:(CGFloat)width {
    const BOOL named=_matchedGroup>=0;
    auto heading=named?ns(_doc.groups()[_matchedGroup].name):[NSString stringWithFormat:@"%lu objects selected",(unsigned long)_group.count];
    label(v,heading,NSMakeRect(15,3,width,25),18,YES).toolTip=heading;
    auto detail=named?[NSString stringWithFormat:@"%lu objects    ·    Shared pivot",(unsigned long)_group.count]:@"Shared pivot in world units";
    label(v,detail,NSMakeRect(15,41,width,19),12,YES);
    auto center=[_viewport groupPivot];
    double coords[]={center.x,center.y,center.z};
    for (int i=0;i<3;++i) {
        CGFloat x=15+i*(width+6)/3;
        label(v,@[@"X",@"Y",@"Z"][i],NSMakeRect(x,66,60,16),11,YES).textColor=rgb((unsigned[]){0xe69488,0x8bd5bc,0x8bb3ee}[i]);
        auto value=label(v,[NSString stringWithFormat:@"%.5g",coords[i]],NSMakeRect(x,85,(width-12)/3,21),13);
        value.toolTip=coordinateString(coords[i]);
    }
    const BOOL uniform=[_viewport uniformGroup];
    label(v,uniform?@"Uniform scale for this selection":@"Scale along world axes or uniformly",NSMakeRect(15,119,width,20),12);
    if (uniform) label(v,@"Primitive axes stay fixed during rotation",NSMakeRect(15,140,width,20),12);
    CGFloat y=uniform?180:160;
    label(v,@"MEMBERS",NSMakeRect(15,y,width,19),11,YES);
    y+=27;
    NSUInteger shown=0;
    for (auto i=_group.firstIndex;i!=NSNotFound && shown<12;i=[_group indexGreaterThanIndex:i],++shown) {
        const auto &n=_doc.nodes()[i];
        auto one=button(v,ns(n.name),NSMakeRect(12,y,width-30,28),self,@selector(inspectOne:));
        one.tag=i;
        one.toolTip=[NSString stringWithFormat:@"Select only %@ (%@)",ns(n.name),ns(n.type)];
        auto remove=button(v,@"−",NSMakeRect(15+width-32,y,33,28),self,@selector(removeFromGroup:));
        remove.tag=i;
        remove.toolTip=@"Remove from selection";
        y+=31;
    }
    if (_group.count>shown) {
        label(v,[NSString stringWithFormat:@"+ %lu more in the scene list",(unsigned long)(_group.count-shown)],
              NSMakeRect(15,y,width,22),12);
        y+=28;
    }
    label(v,@"⌘ click to add or remove objects",NSMakeRect(15,y+9,width,22),12);
    [v setFrameSize:NSMakeSize(width+20,y+45)];
}
- (NSTextField *)field:(NSView *)view key:(NSString *)key value:(NSString *)value rect:(NSRect)rect {
    auto input=[[NSTextField alloc] initWithFrame:rect];
    input.identifier=key; input.tag=_selection;
    input.stringValue=value; input.toolTip=value;
    input.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    input.bezelStyle=NSTextFieldSquareBezel;
    input.backgroundColor=rgb(0x12161a);
    input.cell.scrollable=YES;
    input.delegate=self;
    [view addSubview:input];
    return input;
}
- (std::vector<size_t>)materialSelection {
    auto nodes=[self selectionIndexes];
    std::vector<size_t> result;
    result.reserve(nodes.count);
    for (auto i=nodes.firstIndex;i!=NSNotFound;i=[nodes indexGreaterThanIndex:i]) result.push_back(i);
    return result;
}
- (void)setInspectorTab:(NSInteger)tab {
    if (![_window makeFirstResponder:_viewport]) {
        _inspectorTabs.selectedSegment=_inspectorTabs.tag;
        return;
    }
    if (tab!=1) _viewport.pickingFocus=NO;
    _inspectorTabs.selectedSegment=tab;
    [self inspector];
}
- (void)switchInspector:(NSSegmentedControl *)tabs { [self setInspectorTab:tabs.selectedSegment]; }
- (void)showCameraInspector:(id)sender { [self setInspectorTab:1]; }
- (void)showMaterialInspector:(id)sender { [self setInspectorTab:2]; }
- (void)pickFocus:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    try {
        const auto model=cameraControls(_doc);
        if (!model.pick) throw std::invalid_argument("Surface focus is unavailable for this specialty lens.");
        if (_inspectorTabs.selectedSegment!=1) [self showCameraInspector:nil];
        _viewport.pickingFocus=!_viewport.pickingFocus;
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (void)focusOn:(Vec)world node:(NSUInteger)node {
    if (_closed || _window.attachedSheet || _window.firstResponder!=_viewport || node>=_doc.nodes().size()) return;
    try {
        if (focusSurface(_doc,world,_path.parent_path())) [self sync:NO];
        const auto &camera=_doc.nodes()[activeCamera(_doc)];
        _feedback.stringValue=[NSString stringWithFormat:@"Focus   %@   ·   %.6g units",
            ns(_doc.nodes()[node].name),number(camera,"focusDistance",8)];
        _feedback.toolTip=[NSString stringWithFormat:@"Surface point   %.9g   %.9g   %.9g",world.x,world.y,world.z];
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (void)localMaterial:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    try {
        auto nodes=[self materialSelection];
        const auto material=inspectMaterial(_doc,nodes);
        if (applyRoughness(_doc,nodes,material.roughness,true)) [self sync:NO];
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (BOOL)inspector:(PhysicalInspector *)view node:(NSUInteger)node edit:(NSString *)field value:(NSString *)value {
    if (_building || _properties.documentView!=view) return YES;
    try {
        auto key=str(field);
        if (!editPhysical(_doc,node,key,str(value),_path.parent_path())) return YES;
        [_viewport load:_doc directory:_path.parent_path() reset:NO];
        [self syncSolo];
        [self refreshSceneTools];
        [self status];
        // Rebuild dependent controls after AppKit has finished the edit.
        if (key=="conductor" || key=="stopZMM" || key=="copperPatina" || key=="thinLens" ||
            (key=="color" && _doc.nodes()[node].type=="vxInstance")) {
            dispatch_async(dispatch_get_main_queue(),^{
                if (self->_properties.documentView!=view || self->_closed) return;
                NSPoint scroll=view.visibleRect.origin;
                [self inspector];
                [self->_properties.documentView scrollPoint:scroll];
            });
        }
        return YES;
    } catch (const std::exception &e) {
        _feedback.stringValue=ns(e.what());
        _feedback.toolTip=_feedback.stringValue;
        NSBeep();
        return NO;
    }
}
- (void)inspector {
    _inspectorTabs.tag=_inspectorTabs.selectedSegment;
    [self updateActions];
    [self refreshSceneTools];
    _building=true;
    [self refreshGroups];
    const CGFloat width=NSWidth(_properties.bounds)-30;
    InspectorView *v=[[InspectorView alloc] initWithFrame:NSMakeRect(0,0,width+20,1)];
    _duplicate.enabled=[self hasSelection] && !_group;
    if (_inspectorTabs.selectedSegment!=0) {
        try {
            const auto model=_inspectorTabs.selectedSegment==1?cameraControls(_doc):
                materialControls(_doc,[self materialSelection]);
            _properties.documentView=[[PhysicalInspector alloc] initWithWidth:width+20 controls:model editor:self];
        } catch (const std::exception &e) {
            auto info=[NSTextField wrappingLabelWithString:ns(e.what())];
            info.frame=NSMakeRect(15,12,width,85);
            [v addSubview:info];
            [v setFrameSize:NSMakeSize(width+20,106)];
            _properties.documentView=v;
        }
        [_properties.documentView scrollPoint:NSZeroPoint];
        _building=false;
        return;
    }
    _properties.documentView=v;
    if (![self hasSelection]) {
        label(v,@"Select an object to inspect it",NSMakeRect(15,12,width,25),13);
        [v setFrameSize:NSMakeSize(width+20,60)];
        _building=false; return;
    }
    if (_group) { [self inspectGroup:v width:width]; _building=false; return; }
    const auto &n=_doc.nodes()[_selection];
    label(v,ns(n.name),NSMakeRect(15,3,width-99,25),18,YES).toolTip=ns(n.name);
    label(v,ns(n.type),NSMakeRect(15+width-99,8,99,18),11).alignment=NSTextAlignmentRight;
    auto check=[NSButton checkboxWithTitle:@"Active" target:self action:@selector(toggle:)];
    check.state=n.active()?NSControlStateValueOn:NSControlStateValueOff;
    check.frame=NSMakeRect(15,33,90,22);
    [v addSubview:check];
    if (!n.get("shader").empty())
        button(v,@"Edit Shader",NSMakeRect(142,27,125,30),self,@selector(shader:));
    else if (n.type=="vxInstance")
        button(v,@"Show Prototype",NSMakeRect(136,27,135,30),self,@selector(showPrototype:));
    CGFloat y=70;
    if (n.type=="vxGeometry" || n.type=="vxInstance") {
        auto add=button(v,@"＋ Instance",NSMakeRect(12,y,121,29),self,@selector(newInstance:));
        add.enabled=n.active();
        add.toolTip=@"Create a linked placement at this position (⇧⌘D)";
        if (n.type=="vxInstance" || number(n,"prototype"))
            button(v,@"Select Instances",NSMakeRect(135,y,138,29),self,@selector(selectInstances:));
        y+=39;
    }
    if (movable(n)) {
        const auto p=Matrix::from(n).axis(3);
        const auto coord=@[coordinateString(p.x),coordinateString(p.y),coordinateString(p.z)];
        for (int i=0;i<3;++i) {
            CGFloat x=15+i*(width+6)/3;
            NSString *axis=@[@"X",@"Y",@"Z"][i];
            label(v,axis,NSMakeRect(x,y,60,16),11,YES).textColor=rgb((unsigned[]){0xe69488,0x8bd5bc,0x8bb3ee}[i]);
            [self field:v key:axis value:coord[i] rect:NSMakeRect(x,y+19,(width-12)/3,24)];
        }
        y+=56;
        if (n.type=="vxGeometry" || n.type=="vxInstance" || n.type=="vxHeightField") {
            button(v,@"↺ 15°",NSMakeRect(12,y,64,28),self,@selector(adjust:)).tag=1;
            button(v,@"↻ 15°",NSMakeRect(77,y,64,28),self,@selector(adjust:)).tag=2;
            button(v,@"× 0.9",NSMakeRect(143,y,64,28),self,@selector(adjust:)).tag=3;
            button(v,@"× 1.1",NSMakeRect(208,y,64,28),self,@selector(adjust:)).tag=4;
            y+=40;
        }
    }
    for (const auto &field:n.fields) {
        if (field.key=="name" || field.key=="type" || field.key=="active") continue;
        label(v,ns(field.key),NSMakeRect(15,y,width,17),12);
        if (field.key=="shader") {
            auto shaders=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(11,y+16,width+7,30) pullsDown:NO];
            const NodeGraph graph(_doc);
            const auto receivers=materialTargets(_doc,graph,{size_t(_selection)});
            for (size_t i=0;i<_doc.nodes().size();++i) if (receivers.allows(_doc,graph,i)) {
                [shaders addItemWithTitle:ns(_doc.nodes()[i].name)];
                shaders.lastItem.tag=i;
            }
            const auto current=ns(unquote(field.value));
            if (![shaders itemWithTitle:current]) {
                [shaders addItemWithTitle:current];
                shaders.lastItem.tag=-1;
            }
            [shaders selectItemWithTitle:current];
            shaders.target=self;
            shaders.enabled=receivers.issue.empty();
            if (!shaders.enabled) shaders.toolTip=ns(receivers.issue);
            shaders.action=@selector(assignShader:);
            [v addSubview:shaders];
        } else [self field:v key:ns(field.key) value:ns(field.value) rect:NSMakeRect(15,y+19,width,24)];
        y+=55;
    }
    button(v,@"＋ Attribute…",NSMakeRect(12,y,121,29),self,@selector(addField:));
    button(v,@"Delete Node…",NSMakeRect(144,y,129,29),self,@selector(remove:));
    [v setFrameSize:NSMakeSize(width+20,y+56)];
    _building=false;
}

- (void)sync:(BOOL)reset {
    if (reset) { _group=nil; _preferredGroup=nil; }
    if (_selection>=NSInteger(_doc.nodes().size())) _selection=NSInteger(_doc.nodes().size())-1;
    if (reset || ([self hasSelection] && !matchesScope(_doc.nodes()[_selection],Scope(_scope.indexOfSelectedItem))))
        [_scope selectItemAtIndex:0];
    [_viewport load:_doc directory:_path.parent_path() reset:reset];
    if (_group) {
        auto valid=[NSMutableIndexSet indexSet];
        for (auto i=_group.firstIndex;i!=NSNotFound;i=[_group indexGreaterThanIndex:i])
            if ([_viewport canGroup:i]) [valid addIndex:i];
        if (_selection<0 || ![valid containsIndex:_selection]) _selection=valid.count ? NSInteger(valid.lastIndex) : -1;
        _group=valid.count>1 ? valid : nil;
    }
    _viewport.selectionIndexes=[self selectionIndexes];
    if (reset) _viewport.solo=NO;
    [self syncSolo];
    [self reloadList]; [self inspector]; [self status];
}
- (BOOL)control:(NSControl *)control textShouldEndEditing:(NSText *)editor {
    if (_building || control==_search || control.tag!=_selection || ![self hasSelection]) return YES;
    const auto key=str(control.identifier), raw=str(editor.string);
    try {
        if (key=="X" || key=="Y" || key=="Z") {
            double x; char extra;
            std::istringstream stream(raw);
            if (!(stream>>x) || stream>>extra || !std::isfinite(x))
                throw std::invalid_argument("Enter one finite coordinate");
        } else _doc.validate(_selection,key,raw);
        return YES;
    } catch (const std::exception &e) {
        _feedback.stringValue=ns(e.what());
        NSBeep();
        return NO;
    }
}
- (void)controlTextDidEndEditing:(NSNotification *)note {
    NSTextField *input=note.object;
    if (_building || input==_search || input.tag!=_selection || ![self hasSelection]) return;
    try {
        const auto &node=_doc.nodes()[_selection];
        auto key=str(input.identifier);
        auto raw=str(input.stringValue);
        if (key=="X" || key=="Y" || key=="Z") {
            auto m=Matrix::from(node);
            double x; char extra;
            std::istringstream stream(raw);
            if (!(stream>>x) || stream>>extra || !std::isfinite(x))
                throw std::invalid_argument("Enter one finite coordinate");
            auto &value=m.m[12+key[0]-'X'];
            if (value==x) return;
            value=x; raw=m.str(); key="transform";
        }
        if (!_doc.set(_selection,key,raw)) return;
        const bool camera=node.type=="vxCamera";
        [_viewport load:_doc directory:_path.parent_path() reset:NO];
        [self syncSolo];
        [self refreshGroups];
        [self refreshSceneTools];
        if (camera && key=="transform") [_viewport cameraView:nil];
        [self status];
        input.toolTip=input.stringValue;
        if (key=="transform") {
            const auto m=Matrix::from(node);
            for (NSTextField *f in _properties.documentView.subviews) {
                if (![f isKindOfClass:NSTextField.class]) continue;
                if ([f.identifier isEqual:@"transform"]) f.stringValue=ns(m.str());
                else if ([f.identifier isEqual:@"X"]) f.stringValue=coordinateString(m.m[12]);
                else if ([f.identifier isEqual:@"Y"]) f.stringValue=coordinateString(m.m[13]);
                else if ([f.identifier isEqual:@"Z"]) f.stringValue=coordinateString(m.m[14]);
                else continue;
                f.toolTip=f.stringValue;
            }
        }
    } catch (const std::exception &e) {
        input.stringValue=input.toolTip;
        _feedback.stringValue=ns(e.what()); NSBeep();
    }
}
- (void)change:(const std::string &)key to:(const std::string &)value {
    if (![self hasSelection]) return;
    try { if (_doc.set(_selection,key,value)) [self sync:NO]; }
    catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)toggle:(NSButton *)b {
    if (![_window makeFirstResponder:_viewport]) { b.state=!b.state; return; }
    [self change:"active" to:b.state?"\"true\"":"\"false\""];
}
- (void)adjust:(NSButton *)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    Matrix m=Matrix::from(_doc.nodes()[_selection]);
    const auto center=[_viewport selectionCenter], pivot=m.point(center);
    for (int i=0;i<3;++i) {
        const auto a=m.axis(i);
        if (sender.tag<=2) {
            const double angle=(sender.tag==1?1:-1)*.2617993877991494;
            const double c=std::cos(angle),s=std::sin(angle);
            m.set(i,{a.x*c+a.z*s,a.y,a.z*c-a.x*s});
        } else m.set(i,a*(sender.tag==3?.9:1.1));
    }
    m.set(3,m.axis(3)+(pivot-m.point(center)));
    [self change:"transform" to:m.str()];
}
- (void)changeTool:(NSSegmentedControl *)sender { [self chooseTool:Tool(sender.selectedSegment)]; }
- (void)syncSolo {
    _solo.enabled=_viewport.canSolo;
    if (!_solo.enabled) _viewport.solo=NO;
    _solo.state=_viewport.solo ? NSControlStateValueOn : NSControlStateValueOff;
}
- (void)toggleSolo:(id)sender {
    if ([_window makeFirstResponder:_viewport] && _viewport.canSolo) _viewport.solo=!_viewport.solo;
    [self syncSolo];
}
- (void)chooseTool:(Tool)tool {
    if ([_window makeFirstResponder:_viewport]) _viewport.tool=tool;
    _tools.selectedSegment=int(_viewport.tool);
}
- (void)commitTransforms:(const PlacementEdits &)placements tool:(Tool)tool {
    NSIndexSet *expected=[self selectionIndexes];
    if (!expected.count || expected.count!=placements.size()) return;
    try {
        std::vector<NodeEdit> changes;
        changes.reserve(placements.size());
        for (const auto &[index,model]:placements) {
            if (![expected containsIndex:index]) return;
            const auto &node=_doc.nodes().at(index);
            auto fields=_group?groupEditsFor(node,model,tool):editsFor(node,model,tool);
            if (!fields.empty()) changes.push_back({index,std::move(fields)});
        }
        if (_doc.setBatch(changes)) [self sync:NO];
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (void)storeCamera:(const Matrix &)pose {
    if (![_window makeFirstResponder:_viewport]) return;
    for (NSInteger i=NSInteger(_doc.nodes().size())-1;i>=0;--i)
        if (_doc.nodes()[i].type=="vxCamera" && _doc.nodes()[i].active()) {
            [self pick:i]; [self change:"transform" to:pose.str()]; [_viewport cameraView:nil]; return;
        }
    alert(@"This scene has no active camera.");
}
- (void)assignShader:(NSPopUpButton *)button {
    if (![self hasSelection]) return;
    const auto provider=button.selectedItem.tag;
    if (provider>=0 && [_window makeFirstResponder:_viewport]) {
        try {
            if (connectNode(_doc,_selection,"shader",provider)) [self sync:NO];
            return;
        } catch (const std::exception &e) { alert(ns(e.what())); }
    }
    [button selectItemWithTitle:ns(unquote(_doc.nodes()[_selection].get("shader")))];
}
- (void)shader:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    const auto name=unquote(_doc.nodes()[_selection].get("shader"));
    for (size_t i=0;i<_doc.nodes().size();++i)
        if (_doc.nodes()[i].type=="vxShader" && _doc.nodes()[i].name==name) { [self pick:i]; return; }
    alert(@"The referenced shader is missing.");
}
- (void)mode:(NSSegmentedControl *)s { _viewport.wireframe=s.selectedSegment==1; _viewport.needsDisplay=YES; }
- (void)changeHistory:(BOOL)redo {
    // A structural undo can shift indices. Never silently retarget a group.
    const auto count=_doc.nodes().size();
    std::unordered_set<std::string> names;
    auto selected=[self selectionIndexes];
    for (auto i=selected.firstIndex;i!=NSNotFound;i=[selected indexGreaterThanIndex:i])
        names.insert(_doc.nodes()[i].name);
    if (!(redo?_doc.redo():_doc.undo())) return;
    if (count!=_doc.nodes().size()) {
        auto kept=[NSMutableIndexSet indexSet];
        for (size_t i=0;i<_doc.nodes().size();++i)
            if (names.count(_doc.nodes()[i].name)) [kept addIndex:i];
        _group=kept.count>1 ? kept : nil;
        _selection=kept.count ? NSInteger(kept.lastIndex) : -1;
    }
    [self sync:NO];
}
- (void)undo:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    [self changeHistory:NO];
}
- (void)redo:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    [self changeHistory:YES];
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    if (item.action==@selector(workspaceMenu:))
        item.state=item.tag==_workspaces.selectedSegment?NSControlStateValueOn:NSControlStateValueOff;
    if (item.action==@selector(saveCopy:) || item.action==@selector(textCopy:) || item.action==@selector(binaryCopy:))
        return !_path.empty();
    if (item.action==@selector(lastTrial:))
        return [NSUserDefaults.standardUserDefaults stringForKey:@"lastABTrial"]!=nil;
    if (item.action==@selector(newGroup:)) return [self canSaveGroup];
    if (item.action==@selector(newShader:)) return !_path.empty();
    if (item.action==@selector(assignMaterialMenu:))
        return [self hasSelection] && materialTargets(_doc,NodeGraph(_doc),[self materialSelection]).issue.empty();
    if (item.action==@selector(duplicate:) || item.action==@selector(remove:)) return [self hasSelection] && !_group;
    if (item.action==@selector(newInstance:)) {
        if (_group || ![self hasSelection]) return NO;
        const auto &n=_doc.nodes()[_selection];
        return n.active() && (n.type=="vxGeometry" || n.type=="vxInstance");
    }
    return YES;
}
- (void)newInstance:(id)sender {
    if (![_window makeFirstResponder:_viewport] || ![self hasSelection] || _group) return;
    try {
        _selection=addInstance(_doc,_selection);
        _search.stringValue=@"";
        [self sync:NO];
        [self chooseTool:Tool::Move];
        _feedback.stringValue=@"Instance created    ·    Drag to position";
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)selectInstances:(id)sender {
    if (![_window makeFirstResponder:_viewport] || ![self hasSelection] || _group) return;
    const auto &n=_doc.nodes()[_selection];
    const auto source=n.type=="vxInstance"?unquote(n.get("source")):n.name;
    auto nodes=[NSMutableIndexSet indexSet];
    for (size_t i=0;i<_doc.nodes().size();++i) {
        const auto &other=_doc.nodes()[i];
        if (other.type=="vxInstance" && [_viewport canGroup:i] && unquote(other.get("source"))==source)
            [nodes addIndex:i];
    }
    if (!nodes.count) { _feedback.stringValue=@"No visible instances of this mesh"; return; }
    _search.stringValue=@"";
    [self selectNodes:nodes primary:_selection updateList:YES];
}
- (void)showPrototype:(id)sender {
    if (![_window makeFirstResponder:_viewport] || ![self hasSelection] || _group) return;
    const auto source=unquote(_doc.nodes()[_selection].get("source"));
    for (size_t i=0;i<_doc.nodes().size();++i) {
        const auto &node=_doc.nodes()[i];
        if (node.name==source && node.type=="vxGeometry" && number(node,"prototype")) {
            [self pick:i];
            return;
        }
    }
    alert(@"This instance has no matching mesh prototype.");
}
- (void)duplicate:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    if (![self hasSelection] || _group) return;
    try {
        _selection=_doc.duplicate(_selection); _search.stringValue=@""; [self sync:NO];
        _feedback.stringValue=@"Duplicate created at the original position";
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)remove:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    if (![self hasSelection] || _group) return;
    NSAlert *a=[NSAlert new];
    a.messageText=[NSString stringWithFormat:@"Delete %@?",ns(_doc.nodes()[_selection].name)];
    a.informativeText=@"References from other nodes will remain. You can undo this edit.";
    [a addButtonWithTitle:@"Cancel"]; [a addButtonWithTitle:@"Delete"];
    if ([a runModal]==NSAlertSecondButtonReturn) { _doc.erase(_selection); [self sync:NO]; }
}
- (void)addMesh:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"ply"];
    panel.directoryURL=[NSURL fileURLWithPath:ns(_path.parent_path().string())];
    if ([panel runModal]==NSModalResponseOK) [self insertObject:panel.URL.path];
}
- (void)addSphere:(id)sender {
    if ([_window makeFirstResponder:_viewport]) [self insertObject:nil];
}
- (void)insertObject:(NSString *)file {
    std::unordered_set<std::string> names;
    std::string shader;
    Vec pos{};
    for (const auto &n:_doc.nodes()) {
        names.insert(n.name);
        if (n.active() && n.type=="vxShader" && shader.empty() &&
            (!file || (n.get("albedoMap").empty() && n.get("roughnessMap").empty()))) shader=n.name;
        if (n.active() && n.type=="vxCamera") pos=Camera::from(n,_path.parent_path()).pivot;
    }
    if (!file && shader.empty()) { alert(@"A sphere needs an active shader."); return; }
    const std::string base=file?"mesh":"sphere";
    std::string name=base;
    for (int i=1;names.count(name);++i) name=base+"_"+std::to_string(i);
    try {
        Matrix t; t.set(3,pos);
        auto block="node\n{\nname = \""+name+"\"\ntype = \""+(file?"vxGeometry":"vxSphere")+
            "\"\nactive = \"true\"\n    transform = "+t.str()+"\n";
        if (file) {
            const auto path=fs::path(str(file)).lexically_relative(_path.parent_path()).string();
            if (path.empty() || path.find_first_of("\"\r\n")!=std::string::npos)
                throw std::runtime_error("This filename cannot be represented in a vxR scene.");
            block+="    filePath = \""+path+"\"\n";
        } else block+="    radius = 0.5\n";
        if (!shader.empty()) block+="    shader = \""+shader+"\"\n";
        block+="    color = 196 168 104\n}\n";
        _selection=_doc.append(block); _group=nil; _search.stringValue=@""; [self sync:NO];
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (void)addField:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    auto a=[NSAlert new]; a.messageText=@"Add an attribute";
    a.informativeText=@"Use vxR syntax. Put quotes around string values.";
    NSTextField *field=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,304,25)];
    field.placeholderString=@"roughness = 0.35"; a.accessoryView=field;
    [a addButtonWithTitle:@"Add"]; [a addButtonWithTitle:@"Cancel"];
    if ([a runModal]==NSAlertFirstButtonReturn) {
        auto value=str(field.stringValue);
        auto pos=value.find('=');
        if (pos==std::string::npos) { alert(@"Enter a field and value separated by ="); return; }
        auto key=value.substr(0,pos);
        key.erase(key.find_last_not_of(" \t")+1);
        if (!_doc.nodes()[_selection].get(key).empty()) { alert(@"That field already exists."); return; }
        [self change:key to:value.substr(pos+1)];
    }
}

- (void)showDocument:(Document &&)next path:(const fs::path &)path {
        _inspectorTabs.selectedSegment=inspectorFor(Workspace(_workspaces.selectedSegment));
        _path=path; _doc=std::move(next); _saved=_doc.serialize();
        _draftRecipe=RenderRecipe::previewFor(_doc);
        _selection=0;
        for (size_t i=0;i<_doc.nodes().size();++i) {
            const auto &n=_doc.nodes()[i];
            if ((n.type=="vxInstance" || (n.type=="vxGeometry" && !number(n,"prototype"))) && n.active()) _selection=i;
        }
        _search.stringValue=@"";
        [self sync:YES];
        _feedback.stringValue=isBinaryScene(_path)?@"Studio binary  ·  VXB 1":@"Text scene  ·  VX 1.0";
        [_window makeFirstResponder:_viewport];
}
- (void)openPath:(NSString *)file {
    try {
        fs::path path=fs::absolute(str(file)).lexically_normal();
        [self showDocument:loadSceneFile(path) path:path];
    } catch(const std::exception &e) {
        if (self.smoke) { std::cerr<<e.what()<<'\n'; exit(2); }
        alert(ns(e.what()));
    }
}
- (BOOL)save {
    if (![_window makeFirstResponder:_viewport]) return NO;
    try {
        if (_path.empty() || readFile(_path)!=encodeSceneFile(_path,_saved))
            throw std::runtime_error("The original has changed on disk. Use Save a Copy to keep both versions.");
        auto text=_doc.serialize();
        writeFile(_path,encodeSceneFile(_path,text)); _saved=std::move(text);
        [self status]; _feedback.stringValue=@"Saved"; return YES;
    } catch(const std::exception &e) { alert(ns(e.what())); return NO; }
}
- (void)saveAction:(id)sender { [self save]; }
- (BOOL)mayClose {
    if (![_window makeFirstResponder:_viewport]) return NO;
    if (!_window.documentEdited) return YES;
    auto a=[NSAlert new]; a.messageText=@"Save your scene changes?";
    [a addButtonWithTitle:@"Save"]; [a addButtonWithTitle:@"Cancel"]; [a addButtonWithTitle:@"Discard"];
    auto choice=[a runModal];
    return choice==NSAlertThirdButtonReturn || (choice==NSAlertFirstButtonReturn && [self save]);
}
- (BOOL)mayExit {
    if (_quitWhenSaved) return NO;
    if (_wrangler.adding) { alert(@"Studio is saving a queued comparison. Try again when it finishes."); return NO; }
    if (_task || _workspace.ownsRun || _wrangler.running) {
        if (_task) [_resultPanel makeKeyAndOrderFront:nil];
        else if (_wrangler.running) [_wrangler showWindow:nil];
        else [_workspace showWindow:nil];
        auto a=[NSAlert new];
        a.messageText=@"Pause the render before quitting?";
        a.informativeText=_wrangler.running?@"This pauses the entire queue. Continue from Render → Render Wrangler.":
            _task?@"Recover this preview from Render → Resume Paused Preview.":
            @"Recover this comparison from Render → Paused A/B Trials. Completed stages will be kept.";
        [a addButtonWithTitle:@"Keep Rendering"];
        [a addButtonWithTitle:@"Pause and Quit"];
        if ([a runModal]!=NSAlertSecondButtonReturn) return NO;
        if (!_task && !_workspace.ownsRun && !_wrangler.running) return [self mayClose];
        // Cancel this termination request while the renderer releases its
        // files. Retry only after publication and still ask about scene edits.
        _quitWhenSaved=YES;
        if (_task) [self togglePreviewPause:nil];
        else if (_wrangler.running) [_wrangler pause:nil];
        else [_workspace pause:nil];
        return NO;
    }
    return [self mayClose];
}
- (void)renderDidEnd:(BOOL)saved {
    [_workspace refreshQueueControls];
    if (!_quitWhenSaved) return;
    _quitWhenSaved=NO;
    if (saved) dispatch_async(dispatch_get_main_queue(),^{ [NSApp terminate:nil]; });
}
- (BOOL)windowShouldClose:(NSWindow *)window { return [self mayExit]; }
- (void)windowWillClose:(NSNotification *)note {
    if (note.object==_window) {
        _closed=true; [_workspace stop]; [_workspace close]; [_resultPanel close];
        [_graph close]; [_particles close]; [_crowds close]; [_sheet close];
        [_interactions close];
    }
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    if (!_closed && ![self mayExit]) return NSTerminateCancel;
    [_workspace stop];
    return NSTerminateNow;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { return YES; }
- (void)openScene:(id)sender {
    auto panel=[NSOpenPanel openPanel]; panel.allowedFileTypes=@[@"vx",@"vxb"];
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"scenes").string())];
    if ([panel runModal]==NSModalResponseOK && [self mayClose]) [self openPath:panel.URL.path];
}
- (void)saveCopy:(id)sender { [self saveCopyAsBinary:isBinaryScene(_path)]; }
- (void)binaryCopy:(id)sender { [self saveCopyAsBinary:YES]; }
- (void)textCopy:(id)sender { [self saveCopyAsBinary:NO]; }
- (void)saveCopyAsBinary:(BOOL)binary {
    if (_path.empty()) return;
    if (![_window makeFirstResponder:_viewport]) return;
    auto panel=[NSSavePanel savePanel]; panel.allowedFileTypes=@[binary?@"vxb":@"vx"];
    panel.title=binary?@"Save Studio binary copy":@"Save vxR text copy";
    panel.nameFieldStringValue=ns(_path.stem().string()+(binary?"-copy.vxb":"-copy.vx"));
    panel.directoryURL=[NSURL fileURLWithPath:ns(_path.parent_path().string())];
    if ([panel runModal]!=NSModalResponseOK) return;
    try {
        const auto path=fs::path(str(panel.URL.path)).lexically_normal();
        if (path==_path) { [self save]; return; }
        const auto text=copyInDirectory(_doc,_path.parent_path(),path.parent_path());
        auto copy=Document::parse(text);
        if (isBinaryScene(path)!=bool(binary)) throw std::invalid_argument("Check the file extension.");
        writeFile(path,encodeSceneFile(path,text));
        // Rebasing paths does not change node order. Keep the working view,
        // inspector, selection and draft render settings through conversion.
        _path=path; _doc=std::move(copy); _saved=text;
        [self sync:NO];
        _feedback.stringValue=@"Editing the saved copy";
    } catch(const std::exception &e) { alert(ns(e.what())); }
}

- (void)openCourt:(id)sender {
    if (![self mayClose]) return;
    NSString *file=ns((root()/"editor/examples/Copper-Court.vx").string());
    if (_path.empty()) [self loadInitialScene:file];
    else [self openPath:file];
}
- (void)openSunCourt:(id)sender {
    if (![self mayClose]) return;
    [self openPath:ns((root()/"scenes/brutalist/court.vx").string())];
}
- (void)openFormwork:(id)sender {
    if (![self mayClose]) return;
    [self openPath:ns((root()/"scenes/brutalist/formwork.vx").string())];
}
- (void)openRelics:(id)sender {
    if (![self mayClose]) return;
    [self openPath:ns((root()/"scenes/brutalist/relics.vx").string())];
}
- (void)openAnamorphic:(id)sender {
    if ([self mayClose]) [self openPath:ns((root()/"scenes/brutalist/scope-venus.vx").string())];
}
- (NSString *)selectedPrototype {
    if (_group || ![self hasSelection]) return nil;
    const auto &n=_doc.nodes()[_selection];
    if (!n.active()) return nil;
    if (n.type=="vxGeometry" && number(n,"prototype")==1) return ns(n.name);
    if (n.type=="vxInstance") return ns(unquote(n.get("source")));
    return nil;
}
- (void)refreshSceneTools {
    if (_graph.window.visible) [_graph refresh:_doc selection:_selection];
    if (_particles.window.visible) [_particles setPrototype:[self selectedPrototype]];
    if (_crowds.window.visible) [_crowds setPrototype:[self selectedPrototype]];
}
- (void)showNodes:(id)sender {
    if (![_window makeFirstResponder:_viewport]) return;
    if (!_graph) _graph=[[NodeWindow alloc] initWithEditor:self];
    [_graph refresh:_doc selection:_selection];
    [_graph showWindow:nil];
}
- (void)selectGraphNode:(NSUInteger)index { [self pick:index]; }
- (void)inspectGraphNode:(id)sender {
    if ([self hasSelection] && _group) [self pick:_selection];
    [_window makeKeyAndOrderFront:nil];
}
- (void)connectOutput:(NSUInteger)provider input:(NSUInteger)consumer field:(NSString *)field {
    if (![_window makeFirstResponder:_viewport]) return;
    try {
        bool inherit=provider==NSNotFound;
        bool changed=inherit?inheritShader(_doc,consumer):connectNode(_doc,consumer,str(field),provider);
        if (!changed) { [_graph message:@"Already connected."]; return; }
        _selection=consumer; _group=nil; _search.stringValue=@"";
        [self sync:NO];
        [_graph message:inherit?@"Material inherited from the mesh prototype.":@"Connection updated. Undo restores the previous input."];
    } catch (const std::exception &e) { [_graph message:ns(e.what())]; }
}
- (BOOL)bake:(const InstanceSnapshot &)snapshot radius:(double)radius {
    if (![_window makeFirstResponder:_viewport]) return NO;
    try {
        if (snapshot.prototype!=str([self selectedPrototype]))
            throw std::runtime_error("Choose the current prototype again.");
        auto first=bakeInstances(_doc,snapshot,radius,_path.parent_path());
        _selection=first;
        _group=snapshot.instances.size()>1?[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(first,snapshot.instances.size())]:nil;
        _search.stringValue=@"";
        [self sync:NO];
        [_window makeKeyAndOrderFront:nil];
        return YES;
    } catch (const std::exception &e) { alert(ns(e.what())); return NO; }
}
- (void)showParticles:(id)sender { [self showSimulation:NO]; }
- (void)showCrowd:(id)sender { [self showSimulation:YES]; }
- (void)showInteractions:(id)sender {
    if (!_interactions) {
        _interactions=[InteractionWindow new];
        __weak Studio *weak=self;
        _interactions.renderStage=^(NSString *file) {
            [weak startPreview:nil interaction:file];
        };
        _interactions.openStage=^(NSString *file) {
            Studio *studio=weak;
            if (![studio mayClose]) return;
            if (studio->_path.empty()) [studio loadInitialScene:file];
            else [studio openPath:file];
            [studio->_window makeKeyAndOrderFront:nil];
        };
    }
    [_interactions showWindow:nil];
}
- (void)showSimulation:(BOOL)crowd {
    if (![_window makeFirstResponder:_viewport]) return;
    auto panel=crowd?_crowds:_particles;
    if (!panel) {
        panel=[[ParticleWindow alloc] initWithCrowd:crowd];
        if (crowd) _crowds=panel;
        else _particles=panel;
        __weak Studio *weak=self;
        panel.bake=^BOOL(const InstanceSnapshot &snapshot,double radius) {
            return [weak bake:snapshot radius:radius];
        };
    }
    [panel setPrototype:[self selectedPrototype]];
    [panel showWindow:nil];
}
- (void)showWrangler:(id)sender { [_wrangler showWindow:nil]; }
- (void)openSweep:(NSString *)identifier {
    if (!_sheet) _sheet=[[SweepWindow alloc] initWithEditor:self];
    [_sheet showSweep:identifier];
}
- (void)lastSweep:(id)sender { [self openSweep:nil]; }
- (void)enqueue:(const ABTrial &)trial sweep:(SweepRange)range completion:(void (^)(NSString *,NSUInteger))completion {
    [_wrangler enqueue:trial sweep:range completion:completion];
}
// Preparing a pin and reviewing saved files never launch a renderer.
// Keep the stricter worker guard on Run, Resume and Start Queue.
- (BOOL)wranglerRunning { return _wrangler.running; }
- (BOOL)draftAvailable {
    if (_closed || _quitWhenSaved) return NO;
    if (_workspace.ownsRun) { [_workspace showWindow:nil]; return NO; }
    if (_task) {
        [_resultPanel makeKeyAndOrderFront:nil];
        alert(@"Pause or finish Render Preview before starting an A/B trial.");
        return NO;
    }
    return [_window makeFirstResponder:_viewport];
}
- (BOOL)trialAvailable {
    if (_wrangler.running) { [_wrangler showWindow:nil]; return NO; }
    return [self draftAvailable];
}
- (void)presentTrial:(const ABTrial &)trial {
    auto next=[[ABWorkspace alloc] initWithTrial:trial editor:self];
    [_workspace close];
    _workspace=next;
    [_workspace showWindow:nil];
}
- (void)pinSelectionFromWrangler:(BOOL)fromWrangler {
    if (![self draftAvailable]) return;
    try {
        auto selected=[self selectionIndexes];
        std::vector<size_t> targets;
        for (auto i=selected.firstIndex;i!=NSNotFound;i=[selected indexGreaterThanIndex:i])
            targets.push_back(i);
        auto trial=ABTrial::pin(_doc,_path,targets);
        if (confirmFrame(_doc,RenderRecipe{},true)) [self presentTrial:trial];
    } catch (const std::exception &e) {
        if (!fromWrangler) { alert(ns(e.what())); return; }
        [_window makeKeyAndOrderFront:nil];
        _feedback.stringValue=[NSString stringWithFormat:@"%@   ·   Pin A (⌘B)",ns(e.what())];
        _feedback.toolTip=_feedback.stringValue;
    }
}
- (void)pinA:(id)sender { [self pinSelectionFromWrangler:NO]; }
- (void)composeComparison:(id)sender {
    if (_workspace.canCompose) [_workspace showWindow:nil];
    else [self pinSelectionFromWrangler:YES];
}
- (void)reviewTrial:(NSString *)path {
    try {
        auto trial=ABTrial::open(str(path));
        if (!fs::exists(trial.directory/"results.json")) {
            for (NSDictionary *job in [ABQueue snapshot][@"jobs"]) {
                if (trial.directory==[ABQueue directory:job]) { [_wrangler showWindow:nil]; return; }
            }
        }
        if (_path==trial.source && _doc.serialize()==trial.scene.serialize()) {
            auto indices=[NSMutableIndexSet indexSet];
            for (auto i:trial.material.targets) [indices addIndex:i];
            [self selectNodes:indices primary:indices.lastIndex updateList:YES];
        }
        [self presentTrial:trial];
    } catch (const std::exception &e) { alert(ns(e.what())); }
}
- (void)lastTrial:(id)sender {
    if ([self draftAvailable]) [self reviewTrial:[NSUserDefaults.standardUserDefaults stringForKey:@"lastABTrial"]];
}
- (void)openRecentTrial:(NSMenuItem *)sender {
    if ([self draftAvailable]) [self reviewTrial:sender.representedObject];
}
- (void)trialMenu:(NSButton *)sender {
    auto menu=[NSMenu new];
    [self populateTrials:menu pausedOnly:NO];
    if (menu.numberOfItems) [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"Open Trial…" action:@selector(openTrial:) keyEquivalent:@""].target=self;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,NSHeight(sender.bounds)) inView:sender];
}
- (void)populateTrials:(NSMenu *)menu pausedOnly:(BOOL)pausedOnly {
    // Read only the small recipes. An entire UHD trial can exceed a gigabyte.
    auto files=NSFileManager.defaultManager;
    auto base=ns((root()/"images/editor/ab").string());
    NSMutableArray<NSDictionary *> *entries=[NSMutableArray array];
    for (NSString *folder in [files contentsOfDirectoryAtPath:base error:nil]) {
        NSString *path=[[base stringByAppendingPathComponent:folder] stringByAppendingPathComponent:@"trial.json"];
        auto attrs=[files attributesOfItemAtPath:path error:nil];
        if ([attrs.fileType isEqual:NSFileTypeRegular] && attrs.fileModificationDate && attrs.fileSize<1024*1024)
            [entries addObject:@{@"path":path,@"date":attrs.fileModificationDate}];
    }
    [entries sortUsingDescriptors:@[[NSSortDescriptor sortDescriptorWithKey:@"date" ascending:NO]]];
    [menu removeAllItems];
    for (NSDictionary *entry in entries) {
        if (!pausedOnly && menu.numberOfItems==12) break;
        NSString *path=entry[@"path"];
        if (pausedOnly && ![files fileExistsAtPath:[path.stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"paused.json"]]) continue;
        auto bytes=[NSData dataWithContentsOfFile:path];
        NSDictionary *info=bytes?[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil]:nil;
        if (![info isKindOfClass:NSDictionary.class] || ![info[@"format"] isEqual:@"vxRStudio.AB.1"] ||
            ![info[@"source"] isKindOfClass:NSString.class] || ![info[@"inputsSHA256"] isKindOfClass:NSDictionary.class] ||
            ![info[@"baseline"] isKindOfClass:NSNumber.class] || ![info[@"roughness"] isKindOfClass:NSNumber.class]) continue;
        ABTrial run;
        run.directory=str(path.stringByDeletingLastPathComponent);
        run.local=[info[@"local"] isEqual:@YES];
        const BOOL uhd=[info[@"inputsSHA256"][@"settings"] isEqual:previewSettings(true)];
        auto date=[NSDateFormatter localizedStringFromDate:entry[@"date"] dateStyle:NSDateFormatterShortStyle
                                                timeStyle:NSDateFormatterShortStyle];
        NSString *status=@"";
        BOOL paused=NO;
        if (![files fileExistsAtPath:ns((run.directory/"results.json").string())]) {
            if ([info[@"queued"] isEqual:@YES] && !run.paused() && !run.progress().active) continue;
            auto progress=run.progress();
            paused=!progress.active && run.paused();
            status=paused?[NSString stringWithFormat:@"   ·   %@   %@ %.1f%%",run.interrupted()?@"Interrupted":@"Paused",progress.label ?: @"A",progress.percent]:
                progress.active?@"   ·   Rendering":@"   ·   Incomplete";
        }
        if (pausedOnly && !paused) continue;
        auto title=[NSString stringWithFormat:@"%@    %@    %.4g → %.4g    ·    %@%@",
            [[info[@"source"] lastPathComponent] stringByDeletingPathExtension],uhd?@"4K":@"Preview",
            [info[@"baseline"] doubleValue],[info[@"roughness"] doubleValue],date,status];
        auto item=[menu addItemWithTitle:title action:@selector(openRecentTrial:) keyEquivalent:@""];
        item.target=self; item.representedObject=path; item.toolTip=path;
    }
    if (pausedOnly && !menu.numberOfItems) [menu addItemWithTitle:@"No paused trials" action:nil keyEquivalent:@""];
}
- (void)openTrial:(id)sender {
    if (![self draftAvailable]) return;
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"json"]; panel.message=@"Choose a saved trial.json";
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"images/editor/ab").string())];
    if ([panel runModal]==NSModalResponseOK) [self reviewTrial:panel.URL.path];
}
- (BOOL)promoteTrial:(const ABTrial &)trial {
    if (![_window makeFirstResponder:_viewport]) return NO;
    try {
        if (_path!=trial.source || _doc.serialize()!=trial.scene.serialize())
            throw std::runtime_error("Open the unchanged pinned scene or pin a fresh A. The editor has not been changed.");
        trial.verifyInputs();
        trial.verifySnapshots();
        if (applyRoughness(_doc,trial.material.targets,trial.roughness,trial.local)) {
            [self sync:NO];
            _feedback.stringValue=@"Applied B   ·   Undo to restore A";
        }
        [_window makeKeyAndOrderFront:nil];
        return YES;
    } catch (const std::exception &e) { alert(ns(e.what())); return NO; }
}

- (void)reveal:(id)sender {
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:_previewPath]]];
}
- (void)menuNeedsUpdate:(NSMenu *)menu {
    if (menu==_pausedTrials) { [self populateTrials:menu pausedOnly:YES]; return; }
    if (menu!=_pausedPreviews) return;
    [menu removeAllItems];
    if (_task || _workspace.running || _wrangler.running) {
        [menu addItemWithTitle:@"Pause or finish the current render first" action:nil keyEquivalent:@""];
        return;
    }
    auto files=NSFileManager.defaultManager;
    NSString *base=ns((root()/"images/editor").string());
    auto entries=[NSMutableArray array];
    for (NSString *name in [files contentsOfDirectoryAtPath:base error:nil]) {
        if (![[NSUUID alloc] initWithUUIDString:name]) continue;
        NSString *folder=[base stringByAppendingPathComponent:name];
        if (![[files attributesOfItemAtPath:folder error:nil].fileType isEqual:NSFileTypeDirectory]) continue;
        auto record=previewRecord(folder);
        if (!record) continue;
        auto file=[folder stringByAppendingPathComponent:@"paused.plist"];
        auto date=[files attributesOfItemAtPath:file error:nil].fileModificationDate;
        if (date) [entries addObject:@{@"folder":folder,@"name":record[@"name"],@"date":date}];
    }
    [entries sortUsingDescriptors:@[[NSSortDescriptor sortDescriptorWithKey:@"date" ascending:NO]]];
    for (NSDictionary *entry in entries) {
        auto date=[NSDateFormatter localizedStringFromDate:entry[@"date"] dateStyle:NSDateFormatterShortStyle
                                                 timeStyle:NSDateFormatterMediumStyle];
        auto title=[NSString stringWithFormat:@"%@    ·    %@",entry[@"name"],date];
        auto item=[menu addItemWithTitle:title action:@selector(resumePreview:) keyEquivalent:@""];
        item.target=self;
        item.representedObject=entry[@"folder"];
        item.toolTip=entry[@"folder"];
    }
    if (!entries.count) [menu addItemWithTitle:@"No paused previews" action:nil keyEquivalent:@""];
}
- (void)inspectA:(NSString *)a b:(NSString *)b content:(ABCanvasContent *)content
           marks:(NSArray *)marks origin:(NSString *)origin {
    if (!_rawInspector) _rawInspector=[RenderInspector new];
    [_rawInspector showA:a b:b content:content marks:marks origin:origin];
}
- (void)openMasters:(id)sender {
    auto panel=[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"npy"];
    panel.title=@"Inspect one RGB64 master or compare two";
    panel.message=@"Choose one or two vxR NPY files. Matching light paths are discovered alongside the masters.";
    panel.allowsMultipleSelection=YES;
    panel.directoryURL=[NSURL fileURLWithPath:ns((root()/"images").string())];
    if ([panel runModal]!=NSModalResponseOK || !panel.URLs.count) return;
    if (panel.URLs.count>2) { alert(@"Select at most two RGB64 masters."); return; }
    [self inspectA:panel.URLs.firstObject.path b:panel.URLs.lastObject.path content:nil marks:nil
            origin:@"Imported    ·    Render settings unverified"];
}
- (void)inspectPreview:(id)sender {
    auto path=[_previewPath.stringByDeletingPathExtension stringByAppendingPathExtension:@"npy"];
    [self inspectA:path b:path content:nil marks:nil origin:@"Studio still    ·    RGB64"];
}
- (void)renderSetup:(id)sender {
    if (![_window makeFirstResponder:_viewport] || _window.attachedSheet) return;
    auto panel=[[RenderSetup alloc] initWithDocument:_doc name:ns(_path.filename().string()) recipe:_draftRecipe];
    [_window makeKeyAndOrderFront:nil];
    [_window beginSheet:panel.window completionHandler:^(NSModalResponse result) {
        const auto action=static_cast<SetupAction>(result);
        if (action==SetupAction::cancel) return;
        self->_draftRecipe=panel.recipe;
        switch (action) {
            case SetupAction::render: [self startPreview:nil interaction:nil recipe:panel.recipe]; break;
            case SetupAction::node:
                self->_inspectorTabs.selectedSegment=0;
                self->_viewport.pickingFocus=NO;
                [self pick:panel.nodeIndex];
                break;
            case SetupAction::compare: [self pinA:nil]; break;
            case SetupAction::graph: [self showNodes:nil]; break;
            case SetupAction::queue: [self showWrangler:nil]; break;
            case SetupAction::sweep: [self lastSweep:nil]; break;
            case SetupAction::inspect: [self openMasters:nil]; break;
            case SetupAction::cancel: break;
        }
    }];
}
- (void)watchPreview:(NSString *)path previous:(NSString *)previous {
    _previewPath=path;
    _pausedFolder=nil;
    if (!_resultPanel) {
        _resultPanel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,800,555)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable
            backing:NSBackingStoreBuffered defer:NO];
        _resultPanel.title=@"vxR    /    Render Preview";
        _resultPanel.releasedWhenClosed=NO;
        _resultPanel.minSize=NSMakeSize(765,340);
        [_resultPanel center];
        auto v=_resultPanel.contentView;
        background(v,0x12151a);
        _livePreview=[[LiveRenderView alloc] initWithFrame:NSMakeRect(0,44,800,511)];
        _livePreview.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
        [v addSubview:_livePreview];
        _previewInfo=label(v,@"",NSMakeRect(15,12,283,19),12);
        _previewInfo.autoresizingMask=NSViewWidthSizable;
        _inspectPreview=button(v,@"Inspect RGB64",NSMakeRect(299,6,125,31),self,@selector(inspectPreview:));
        _inspectPreview.autoresizingMask=NSViewMinXMargin;
        _pausePreview=button(v,@"Pause",NSMakeRect(426,6,110,31),self,@selector(togglePreviewPause:));
        _stopPreview=button(v,@"Stop Render",NSMakeRect(540,6,123,31),self,@selector(stopPreview:));
        _revealPreview=button(v,@"Reveal Files",NSMakeRect(667,6,121,31),self,@selector(reveal:));
        _pausePreview.autoresizingMask=_stopPreview.autoresizingMask=_revealPreview.autoresizingMask=NSViewMinXMargin;
    }
    _stopping=_pausing=NO;
    _pauseItem.hidden=_pausePreview.hidden=NO;
    _pausePreview.enabled=YES;
    _pausePreview.title=@"Pause";
    _stopPreview.title=@"Stop Render";
    _stopPreview.hidden=NO;
    _stopPreview.enabled=YES;
    _revealPreview.enabled=NO;
    _inspectPreview.enabled=NO;
    _previewInfo.stringValue=[NSString stringWithFormat:@"%u × %u   ·   %@%u spp   ·   %u worker%@",
        _activeRecipe.width,_activeRecipe.height,_activeRecipe.adaptive?@"≤ ":@"",_activeRecipe.samples,
        _activeRecipe.workers,_activeRecipe.workers==1?@"":@"s"];
    [_livePreview begin:_activeRecipe.paths?@"Render + paths":@"Render Preview"];
    if (previous) {
        [_livePreview refresh:previous width:_activeRecipe.width height:_activeRecipe.height];
        [_livePreview restoring];
    }
    __weak Studio *weak=self;
    _previewTimer=[NSTimer scheduledTimerWithTimeInterval:.5 repeats:YES block:^(NSTimer *){
        [weak refreshPreview];
    }];
    [_resultPanel makeKeyAndOrderFront:nil];
}
- (void)refreshPreview {
    [_livePreview refresh:[_previewPath.stringByDeletingPathExtension stringByAppendingPathExtension:@"vxlive"]
                   width:_activeRecipe.width height:_activeRecipe.height];
}
- (void)stopPreview:(id)sender {
    if (!_task) { [_resultPanel close]; return; }
    if (_stopping || !_task.running) return;
    try { publishRecovery(fs::path(str(_previewPath)).parent_path()/"stop.request",NSData.data); }
    catch (const std::exception &e) { alert(ns(e.what())); return; }
    _stopping=YES;
    _pausePreview.enabled=_stopPreview.enabled=NO;
    _stopPreview.title=@"Stopping…";
    _feedback.stringValue=@"Stopping preview…";
    [_task terminate];
}
- (void)togglePreviewPause:(id)sender {
    if (!_task) { if (_pausedFolder) [self startPreview:_pausedFolder]; return; }
    if (_stopping || !_task.running) return;
    try { publishRecovery(fs::path(str(_previewPath)).parent_path()/"pause.request",NSData.data); }
    catch (const std::exception &e) { _quitWhenSaved=NO; alert(ns(e.what())); return; }
    _pausing=_stopping=YES;
    _pausePreview.enabled=_stopPreview.enabled=NO;
    _pausePreview.title=@"Pausing…";
    _feedback.stringValue=@"Saving preview progress…";
    [_task terminate];
}
- (void)resumePreview:(NSMenuItem *)sender {
    [self startPreview:sender.representedObject];
}
- (void)render:(id)sender {
    if (_task) { [self stopPreview:sender]; return; }
    if (![_window makeFirstResponder:_viewport]) return;
    [self startPreview:nil];
}
- (void)startPreview:(NSString *)paused {
    [self startPreview:paused interaction:nil];
}
- (void)startPreview:(NSString *)paused interaction:(NSString *)interaction {
    [self startPreview:paused interaction:interaction recipe:(interaction||paused)?RenderRecipe{}:RenderRecipe::previewFor(_doc)];
}
- (void)startPreview:(NSString *)paused interaction:(NSString *)interaction recipe:(RenderRecipe)recipe {
    if (_wrangler.running) { [_wrangler showWindow:nil]; return; }
    if (_workspace.running) { [_workspace showWindow:nil]; return; }
    if (_task) { [_resultPanel makeKeyAndOrderFront:nil]; return; }
    try {
        const auto renderer=root()/"build/vxR";
        if (!fs::is_regular_file(renderer)) throw std::runtime_error("Build the vxR renderer at build/vxR first.");
        auto dir=paused?fs::path(str(paused)):root()/"images/editor"/str(NSUUID.UUID.UUIDString);
        if (!paused) {
            // Interaction previews never replace the working document or touch its undo stack.
            std::optional<Document> staged;
            if (interaction) staged=Document::parse(readFile(str(interaction)));
            const Document &source=staged?*staged:_doc;
            auto base=interaction?fs::path(str(interaction)).parent_path():_path.parent_path();
            validatePreview(source);
            recipe.validate();
            if (!confirmFrame(source,recipe,false)) return;
            if (!fs::create_directories(dir)) throw std::runtime_error("The preview folder already exists.");
            writeFile(dir/"preview.vx",copyInDirectory(source,base,dir));
            if (interaction) for (auto log:{"interaction.json","comparison.json"})
                writeFile(dir/log,readFile(base/log));
        }
        if (!fs::is_directory(fs::symlink_status(dir))) throw std::runtime_error("Missing preview folder.");
        // Keep the lease through publication, including the gap after the
        // renderer closes the checkpoint and before image export finishes.
        int fd=::open((dir/"preview.lock").c_str(),O_RDWR|O_CREAT|O_EXLOCK|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC,0600);
        if (fd<0) throw std::runtime_error("This preview is busy or its folder is unavailable.");
        auto lease=[[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES];
        const auto path=dir/"preview.vx";
        auto folder=ns(dir.string());
        auto checkpoint=ns((dir/"preview.vxcheck").string());
        auto marker=[folder stringByAppendingPathComponent:@"paused.plist"];
        auto digest=previewSceneDigest(ns(path.string()));
        auto binary=previewSceneDigest(ns(renderer.string()));
        NSDictionary *state=paused?previewRecord(folder):nil;
        NSString *previous=nil;
        if (paused) {
            if (![state[@"digest"] isEqual:digest]) throw std::runtime_error("The paused snapshot has changed or is unavailable.");
            recipe=state[@"recipe"]?RenderRecipe::decode(state[@"recipe"]):RenderRecipe{};
            if (state[@"renderer"] && ![state[@"renderer"] isEqual:binary])
                throw std::runtime_error("The renderer changed. Restore the original executable or start a fresh preview.");
            auto attrs=[NSFileManager.defaultManager attributesOfItemAtPath:checkpoint error:nil];
            if ((attrs && (![attrs.fileType isEqual:NSFileTypeRegular] ||
                           [attrs[NSFileReferenceCount] unsignedIntegerValue]!=1)) ||
                attrs.fileSize<[state[@"bytes"] unsignedLongLongValue])
                throw std::runtime_error("The saved preview checkpoint is missing or truncated.");
            previous=[folder stringByAppendingPathComponent:state[@"live"]];
        }
        NSString *name=paused?state[@"name"]:(interaction.lastPathComponent ?: ns(_path.filename().string()));
        auto stem=paused?"resume-"+str(NSUUID.UUID.UUIDString):std::string("preview");
        NSString *output=ns((dir/(stem+".png")).string());
        NSString *live=ns((dir/(stem+".vxlive")).string());
        NSString *log=ns((dir/(stem+".log")).string());
        [NSFileManager.defaultManager createFileAtPath:log contents:nil attributes:nil];
        auto handle=[NSFileHandle fileHandleForWritingAtPath:log];
        if (!handle) throw std::runtime_error("Cannot open the preview log.");
        NSTask *task=[NSTask new];
        task.executableURL=[NSURL fileURLWithPath:ns(renderer.string())];
        task.currentDirectoryURL=[NSURL fileURLWithPath:ns(root().string())];
        task.arguments=recipe.arguments(path,output,live,checkpoint);
        bindLiveRenderer(task,lease);
        task.standardOutput=handle; task.standardError=handle;
        auto record=@{@"format":@"vxRStudio.Preview.2",@"name":name,@"digest":digest,@"recipe":recipe.encode(),
                      @"renderer":binary,@"bytes":state[@"bytes"] ?: @0,
                      @"live":live.lastPathComponent,@"running":@YES};
        if (!paused) {
            syncRecoveryFile(path); syncRecoveryFile(dir.parent_path());
            writePreviewRecord([folder stringByAppendingPathComponent:@"render.plist"],recipe.encode());
        }
        writePreviewRecord(marker,record);
        fs::remove(dir/"pause.request");
        task.terminationHandler=^(NSTask *finished){
            // Keep the checkpoint lease while flushing the large masters.
            // NSTask delivers completion on a background queue.
            BOOL exported=finished.terminationStatus==0 && [NSFileManager.defaultManager fileExistsAtPath:output];
            NSString *flushError=nil;
            if (exported) try {
                for (auto ext:{"png","exr","npy"}) syncRecoveryFile(dir/(stem+"."+ext));
                if (recipe.paths) for (auto suffix:renderLayerNames)
                    syncRecoveryFile(layerPath(dir/(stem+".npy"),suffix));
                if (recipe.stats) syncRecoveryFile(dir/(stem+".stats.json"));
                syncRecoveryFile(dir);
            } catch(const std::exception &e) { flushError=ns(e.what()); }
            dispatch_async(dispatch_get_main_queue(),^{
                [self->_previewTimer invalidate]; self->_previewTimer=nil;
                [self refreshPreview];
                self->_task=nil; self->_renderItem.title=self->_render.title=@"Render Preview";
                BOOL saved=exported && !flushError;
                auto files=NSFileManager.defaultManager;
                BOOL parked=NO;
                NSString *storageError=flushError;
                try {
                    if (saved || (self->_stopping && !self->_pausing)) {
                        fs::remove(dir/"paused.plist");
                        syncRecoveryFile(dir);
                        fs::remove(dir/"preview.vxcheck");
                    } else {
                        // A child failure while Studio is still healthy needs
                        // manual review, not a restart loop on every launch.
                        if (fs::exists(dir/"preview.vxcheck")) syncRecoveryFile(dir/"preview.vxcheck");
                        NSMutableDictionary *sealed=[record mutableCopy];
                        sealed[@"running"]=@NO;
                        sealed[@"bytes"]=@([files attributesOfItemAtPath:checkpoint error:nil].fileSize);
                        sealed[@"live"]=([files fileExistsAtPath:live]?live:(previous ?: live)).lastPathComponent;
                        writePreviewRecord(marker,sealed);
                        fs::remove(dir/"pause.request");
                        parked=self->_pausing;
                    }
                } catch (const std::exception &e) {
                    storageError=ns(e.what());
                    saved=NO;
                }
                [lease closeFile];
                [self renderDidEnd:saved || parked];
                self->_pauseItem.hidden=YES;
                self->_pausedFolder=parked?folder:nil;
                self->_pausePreview.hidden=!parked;
                self->_pausePreview.title=@"Resume";
                self->_pausePreview.enabled=YES;
                if (parked) [self->_livePreview paused];
                else [self->_livePreview finish:saved?output:nil stopped:self->_stopping && !self->_pausing];
                self->_stopPreview.enabled=YES;
                self->_stopPreview.title=@"Close";
                self->_revealPreview.enabled=YES;
                self->_inspectPreview.enabled=saved;
                if (saved) {
                    self->_feedback.stringValue=@"Preview saved in images/editor";
                    [self->_resultPanel orderFront:nil];
                } else if (parked) {
                    self->_previewPath=marker;
                    self->_feedback.stringValue=@"Paused • Render → Resume Paused Preview";
                } else {
                    self->_previewPath=log;
                    self->_feedback.stringValue=storageError ?: (self->_pausing?@"Could not save pause record. See the preview folder.":
                        self->_stopping?@"Preview stopped":paused?@"Resume failed. See the render log.":@"Preview failed. See the render log.");
                    self->_feedback.toolTip=log;
                }
            });
        };
        NSError *error=nil;
        if (![task launchAndReturnError:&error]) throw std::runtime_error(str(error.localizedDescription));
        _activeRecipe=recipe;
        _task=task; _renderItem.title=_render.title=@"Stop Render";
        [self watchPreview:output previous:previous];
        _feedback.stringValue=_previewInfo.stringValue;
        _feedback.toolTip=log;
        _resultPanel.title=name.length?[@"vxR    /    Render Preview    /    " stringByAppendingString:name]:
                                      @"vxR    /    Render Preview";
    } catch(const std::exception &e) { alert(ns(e.what())); }
}
- (BOOL)runSmoke {
    try {
        if (![self hasSelection]) return NO;
        const auto before=_doc.serialize();
        const auto png=fs::path(str(self.smoke));
        const auto copy=fs::path(png).replace_extension(".vx");
        if (png.extension()!=".png" || fs::exists(png) || fs::exists(copy)) {
            std::cerr<<"Smoke test requires a fresh PNG and VX destination\n";
            return NO;
        }
        if (movable(_doc.nodes()[_selection])) {
            [_viewport translateSelection:{.1,0,0}];
            if (_doc.serialize()==before) return NO;
            writeFile(copy,copyInDirectory(_doc,_path.parent_path(),copy.parent_path()));
            [self undo:nil];
            if (_doc.serialize()!=before) return NO;
        }
        NSLog(@"%@",_viewport.summary);
        return [_viewport snapshot:self.smoke];
    } catch(const std::exception &e) { std::cerr<<e.what()<<'\n'; return NO; }
}
@end

int main(int argc,const char **argv) {
    @autoreleasepool {
        if (argc>1 && !strcmp(argv[1],"--inspect-scene")) {
            try {
                if (argc!=3) throw std::invalid_argument("Usage: vxRStudio --inspect-scene scene.vx[b]");
                const auto path=fs::absolute(argv[2]).lexically_normal();
                const auto begin=std::chrono::steady_clock::now();
                const auto doc=loadSceneFile(path);
                const std::chrono::duration<double,std::milli> elapsed=std::chrono::steady_clock::now()-begin;
                std::cout<<(isBinaryScene(path)?"VXB 1":"VX 1.0")<<", "<<fs::file_size(path)
                         <<" bytes, "<<doc.nodes().size()<<" nodes, "<<doc.groups().size()
                         <<" groups, "<<elapsed.count()<<" ms to read and validate the document";
                rusage usage{};
                if (!getrusage(RUSAGE_SELF,&usage))
                    std::cout<<", "<<usage.ru_maxrss<<" bytes peak process RSS";
                std::cout<<'\n';
                return 0;
            } catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
        }
        if (argc>1 && !strcmp(argv[1],"--convert-scene")) {
            try {
                if (argc!=4) throw std::invalid_argument("Usage: vxRStudio --convert-scene input.vx output.vxb");
                convertScene(fs::absolute(argv[2]).lexically_normal(),fs::absolute(argv[3]).lexically_normal());
                return 0;
            } catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
        }
        const bool resume=argc>1 && !strcmp(argv[1],"--resume-ab");
        if (argc>1 && (resume || !strcmp(argv[1],"--replay-ab"))) {
            try {
                if (resume && argc!=3)
                    throw std::runtime_error("Usage: vxRStudio --resume-ab /path/to/trial.json");
                if (argc!=3 && !(argc==4 && !strcmp(argv[3],"--4k")))
                    throw std::runtime_error("Usage: vxRStudio --replay-ab /path/to/trial.json [--4k]");
                auto trial=ABTrial::open(fs::absolute(argv[2]).lexically_normal());
                const auto previous=trial.directory;
                if (resume && !trial.paused()) throw std::runtime_error("Choose a paused trial.");
                if (fs::exists(previous/"results.json")) trial.verifyResults();
                bool promote=argc==4 && !trial.uhd();
                if (promote) trial.setUHD(true);
                auto running=&trial;
                __block bool announced=false;
                auto update=^(NSString *status,BOOL){
                    if (!announced && running->directory!=previous && !running->directory.empty()) {
                        std::cerr<<"Trial file  "<<(running->directory/"trial.json").string()<<'\n';
                        announced=true;
                    }
                    std::cerr<<str(status)<<'\n';
                };
                if (resume) [[ABRunner new] resume:trial progress:update];
                else [[ABRunner new] run:trial progress:update];
                std::cout<<trial.directory.string()<<'\n';
                if (trial.paused()) {
                    std::cout<<"Paused. Reopen this trial in Studio or use --resume-ab.\n";
                    return 0;
                }
                if (!resume && !promote && fs::exists(previous/"results.json")) {
                    for (const auto name:{"A.npy","B.npy"})
                        if (readFile(previous/name)!=readFile(trial.directory/name))
                            throw std::runtime_error(std::string("Replay differs from saved ")+name);
                    std::cout<<"A and B match the saved RGB64 masters byte for byte.\n";
                }
                return 0;
            } catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
        }
        NSApplication *app=NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        __attribute__((objc_precise_lifetime)) Studio *studio=[Studio new];
        studio.initialPath=ns((root()/"scenes/brutalist/court.vx").string());
        for (int i=1;i<argc;++i) {
            if (!strcmp(argv[i],"--smoke") && i+1<argc) studio.smoke=ns(fs::absolute(argv[++i]).string());
            else if (argv[i][0]!='-') studio.initialPath=ns(fs::absolute(argv[i]).string());
        }
        app.delegate=studio;
        [app run];
    }
    return 0;
}
