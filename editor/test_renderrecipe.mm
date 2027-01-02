#import "RenderRecipe.h"
#include <cmath>
#include <iostream>

using namespace studio;
namespace {
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

void reject(NSDictionary *record) {
    try { RenderRecipe::decode(record); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error(str(record.description)+" should have been rejected");
}

void verify() {
    const std::filesystem::path scene="/tmp/Studio test.vx";
    NSString *png=@"/tmp/a.png", *live=@"/tmp/run.vxlive", *journal=@"/tmp/a.vxcheck";
    RenderRecipe r;
    // Legacy previews need the identical invocation, including stats mode.
    CHECK([r.arguments(scene,png,live,journal) isEqual:previewArguments(scene,png,false,live,journal)]);
    CHECK([r.arguments(scene,png,nil,nil) isEqual:previewArguments(scene,png)]);
    for (unsigned width:{640,1280,1920,3840}) {
        r.width=width; r.height=width*9/16;
        auto restored=RenderRecipe::decode(r.encode());
        CHECK(restored.width==r.width && restored.height==r.height);
    }
    CHECK([r.arguments(scene,png,live,journal) isEqual:previewArguments(scene,png,true,live,journal)]);
    const auto scope=Document::parse("#vxR scene\n#format ascii 1.0\nnode\n{\nname = \"settings\"\n"
         "type = \"vxRenderSettings\"\nresolution = 4096 1716\n}\n");
    auto quick=RenderRecipe::previewFor(scope);
    CHECK(quick.width==640 && quick.height==268 && quick.workers==2);
    const auto gate=SceneFrame::from(scope);
    CHECK(!gate.differs(640,268) && !gate.differs(2048,858) && !gate.differs(4096,1716));
    CHECK(gate.differs(3840,2160) && gate.differs(640,360));
    const SceneFrame wide{640,360};
    CHECK(!wide.differs(3840,2160) && wide.differs(4096,1716));
    CHECK(!SceneFrame{}.differs(640,360));
    auto scaled=scope;
    CHECK(scaled.set(0,"resolution","3840 1608"));
    CHECK(RenderRecipe::previewFor(scaled).height==268);
    CHECK(scaled.set(0,"resolution","640 360"));
    CHECK(RenderRecipe::previewFor(scaled).height==360);
    for (auto frame:frames) {
        quick.width=frame.width; quick.height=frame.height;
        const auto saved=RenderRecipe::decode(quick.encode());
        CHECK(saved.width==quick.width && saved.height==quick.height);
        CHECK([saved.arguments(scene,png,live,journal) containsObject:
            ns(std::to_string(quick.width)+"x"+std::to_string(quick.height))]);
    }

    r.denoise=r.mis=false;
    r.seed=0;
    r.workers=r.samples=1;
    auto raw=r.arguments(scene,png,live,journal);
    CHECK([raw containsObject:@"--no-denoise"] && [raw containsObject:@"--no-mis"]);
    CHECK(![raw containsObject:@"--adaptive"] && ![raw containsObject:@"--rng"]);
    CHECK([raw[[raw indexOfObject:@"--seed"]+1] isEqual:@"0"]);
    r.mis=true;
    r.samples=4096; r.workers=8; r.seed=UINT32_MAX;
    r.paths=r.stats=r.splitGlass=r.pathRng=true;
    r.caustics=1;
    CHECK([r.arguments(scene,png,live,journal) containsObject:@"--caustics"]);
    r.caustics=2;
    r.adaptive=std::nextafter(.085,1.);
    auto bytes=[NSPropertyListSerialization dataWithPropertyList:r.encode()
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    auto restored=RenderRecipe::decode([NSPropertyListSerialization propertyListWithData:bytes
        options:NSPropertyListImmutable format:nil error:nil]);
    CHECK([r.encode() isEqual:restored.encode()]);
    auto args=restored.arguments(scene,png,live,journal);
    CHECK([args containsObject:@"--manifold"] && ![args containsObject:@"--caustics"]);
    CHECK([args containsObject:@"--light-paths"] && [args containsObject:@"--split-glass"]);
    CHECK([args[[args indexOfObject:@"--rng"]+1] isEqual:@"path"]);
    CHECK([args[[args indexOfObject:@"--seed"]+1] isEqual:@"4294967295"]);
    CHECK([args[[args indexOfObject:@"--stats-out"]+1] isEqual:@"/tmp/a.stats.json"]);
    CHECK(args[[args indexOfObject:@"--adaptive"]+1].doubleValue==r.adaptive);

    reject(nil);
    for (NSString *key in r.encode()) {
        NSMutableDictionary *copy=[r.encode() mutableCopy];
        [copy removeObjectForKey:key];
        reject(copy);
        copy[key]=@"1";
        reject(copy);
    }
    for (NSDictionary *mutation in @[
        @{@"extra":@"--out"}, @{@"height":@720}, @{@"width":@0},
        @{@"seed":@(-1)}, @{@"seed":@(1ULL<<32)}, @{@"seed":@YES}, @{@"mis":@1},
        @{@"workers":@9}, @{@"workers":@0}, @{@"workers":@1.2},
        @{@"samples":@0}, @{@"samples":@4097}, @{@"samples":@80},
        @{@"adaptive":@YES}, @{@"adaptive":@0.009}, @{@"adaptive":@1.01},
        @{@"adaptive":@(NAN)}, @{@"adaptive":@(INFINITY)}, @{@"caustics":@3},
        @{@"mis":@NO,@"splitGlass":@NO}, @{@"mis":@NO,@"caustics":@0}]) {
        NSMutableDictionary *copy=[r.encode() mutableCopy];
        [copy addEntriesFromDictionary:mutation];
        reject(copy);
    }
}
}

int main() {
    @autoreleasepool {
        try { verify(); }
        catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
        std::cout<<"Preview flags, checkpoint settings and strict property lists passed\n";
    }
}
