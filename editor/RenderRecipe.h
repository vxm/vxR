#pragma once
#import "StudioIO.h"
#include <cstdint>
#include <cmath>
#include <sstream>

namespace studio {

struct FrameSize { unsigned width,height; const char *name; };
inline constexpr FrameSize frames[] = {
    {640,360,"Preview"}, {1280,720,"HD"}, {1920,1080,"Full HD"}, {3840,2160,"4K UHD"},
    {640,268,"Scope preview"}, {2048,858,"2K Scope"}, {4096,1716,"4K Scope"}
};

struct SceneFrame {
    unsigned width=0,height=0;
    static SceneFrame from(const Document &doc) {
        for (const auto &n:doc.nodes()) if (n.active() && n.type=="vxRenderSettings") {
            std::istringstream stream(n.get("resolution"));
            SceneFrame f;
            if (stream>>f.width>>f.height && f.width && f.height) return f;
            break;
        }
        return {};
    }
    // Allow rounding to whole pixels in the small Scope preview. The camera
    // gate is fixed. Changing only the output raster can stretch that gate.
    bool differs(unsigned w,unsigned h) const {
        return width && height && std::abs(double(w)*height/(double(h)*width)-1)>.002;
    }
};

// A paused job owns its settings. Paths always come from the current
// preview directory, never from an argument list in the recovery record.
struct RenderRecipe {
    unsigned width=640, height=360, samples=16, workers=2;
    std::uint32_t seed=271828;
    bool denoise=true, mis=true;
    double adaptive=0;
    bool paths=false, stats=false, splitGlass=false, pathRng=false;
    unsigned caustics=0; // 0 off, 1 sphere cone, 2 sphere cone with manifold.

    static RenderRecipe previewFor(const Document &doc) {
        RenderRecipe result;
        const auto frame=SceneFrame::from(doc);
        if (frame.width && !frame.differs(640,268)) result.height=268;
        return result;
    }

    void validate() const {
        bool supported=false;
        for (auto f:frames) if (width==f.width && height==f.height) supported=true;
        if (!supported)
            throw std::invalid_argument("Choose a supported preview resolution.");
        if (!samples || samples>4096) throw std::invalid_argument("Use 1 to 4096 samples per pixel.");
        if (!workers || workers>8) throw std::invalid_argument("Use 1 to 8 render workers.");
        if (caustics>2) throw std::invalid_argument("Choose a supported caustic sampling method.");
        if (!mis && (splitGlass || caustics))
            throw std::invalid_argument("Glass splitting and caustic sampling require MIS.");
        if (adaptive!=0) {
            if (!(adaptive>=.01 && adaptive<=1))
                throw std::invalid_argument("Choose an adaptive tolerance between 0.01 and 1.");
            if (samples<=80)
                throw std::invalid_argument("Adaptive sampling needs at least 81 samples per pixel.");
        }
    }

    NSDictionary *encode() const {
        validate();
        return @{@"width":@(width), @"height":@(height), @"samples":@(samples),
                 @"workers":@(workers), @"seed":@(seed), @"denoise":@(denoise),
                 @"mis":@(mis), @"adaptive":@(adaptive), @"paths":@(paths), @"stats":@(stats),
                 @"splitGlass":@(splitGlass), @"pathRng":@(pathRng), @"caustics":@(caustics)};
    }

    static RenderRecipe decode(NSDictionary *record) {
        const std::invalid_argument invalid("Missing or invalid preview settings.");
        if (![record isKindOfClass:NSDictionary.class] || record.count!=13) throw invalid;
        auto numeric=[&](NSString *key,bool flag=false) -> NSNumber * {
            NSNumber *n=record[key];
            if (![n isKindOfClass:NSNumber.class] ||
                (CFGetTypeID((__bridge CFTypeRef)n)==CFBooleanGetTypeID())!=flag) throw invalid;
            return n;
        };
        auto integer=[&](NSString *key) {
            NSNumber *n=numeric(key);
            if (CFNumberIsFloatType((__bridge CFNumberRef)n) || n.longLongValue<0 ||
                n.unsignedLongLongValue>UINT32_MAX) throw invalid;
            return n.unsignedIntValue;
        };
        RenderRecipe r;
        r.width=integer(@"width"); r.height=integer(@"height");
        r.samples=integer(@"samples"); r.workers=integer(@"workers");
        r.seed=integer(@"seed");
        r.denoise=numeric(@"denoise",true).boolValue;
        r.mis=numeric(@"mis",true).boolValue;
        r.adaptive=numeric(@"adaptive").doubleValue;
        r.paths=numeric(@"paths",true).boolValue;
        r.stats=numeric(@"stats",true).boolValue;
        r.splitGlass=numeric(@"splitGlass",true).boolValue;
        r.pathRng=numeric(@"pathRng",true).boolValue;
        r.caustics=integer(@"caustics");
        r.validate();
        return r;
    }

    NSArray<NSString *> *arguments(const std::filesystem::path &scene,NSString *png,
                                   NSString *live,NSString *checkpoint) const {
        validate();
        auto stem=png.stringByDeletingPathExtension;
        NSMutableArray<NSString *> *args=[@[@"-r",@"-scene",ns(scene.string()),@"--threads",@(workers).stringValue,
                     @"--accel",@"bvh",@"--res",[NSString stringWithFormat:@"%ux%u",width,height],
                     @"--samples",@(samples).stringValue,@"--seed",@(seed).stringValue,@"--quiet",
                     @"--out",png,@"--live-view",live ?: [stem stringByAppendingPathExtension:@"vxlive"]] mutableCopy];
        if (checkpoint) [args addObjectsFromArray:@[@"--checkpoint",checkpoint]];
        if (!denoise) [args addObject:@"--no-denoise"];
        if (!mis) [args addObject:@"--no-mis"];
        if (adaptive) [args addObjectsFromArray:@[@"--adaptive",[NSString stringWithFormat:@"%.17g",adaptive]]];
        if (paths) [args addObject:@"--light-paths"];
        if (splitGlass) [args addObject:@"--split-glass"];
        if (caustics) [args addObject:caustics==2?@"--manifold":@"--caustics"];
        if (pathRng) [args addObjectsFromArray:@[@"--rng",@"path"]];
        // Statistics mode belongs to the renderer checkpoint fingerprint.
        if (stats) [args addObjectsFromArray:@[@"--stats-out",[stem stringByAppendingString:@".stats.json"]]];
        return args;
    }
};
} // namespace studio
