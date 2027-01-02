#pragma once
#import "StudioIO.h"
#include <cstdint>

namespace studio {

// A paused job owns its settings. Paths always come from the current
// preview directory, never from an argument list in the recovery record.
struct RenderRecipe {
    unsigned width=640, height=360, samples=16, workers=2;
    std::uint32_t seed=271828;
    bool denoise=true, mis=true;
    double adaptive=0;
    bool paths=false, stats=false, splitGlass=false, pathRng=false;
    unsigned caustics=0; // 0 off, 1 sphere cone, 2 sphere cone with manifold.

    void validate() const {
        if (!((width==640 && height==360) || (width==1280 && height==720) ||
              (width==1920 && height==1080) || (width==3840 && height==2160)))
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
