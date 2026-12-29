#pragma once
#import <Foundation/Foundation.h>
#include "Scene.h"
#include <fstream>
#include <stdexcept>

namespace studio {
inline NSString *ns(const std::string &s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
inline std::string str(NSString *s) { return s.UTF8String ?: ""; }
inline std::filesystem::path root() { return std::filesystem::path(STUDIO_ROOT).lexically_normal(); }

inline void writeFile(const std::filesystem::path &path,const std::string &bytes) {
    NSError *error=nil;
    if (![[NSData dataWithBytes:bytes.data() length:bytes.size()] writeToFile:ns(path.string())
            options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
}

inline std::string readFile(const std::filesystem::path &path) {
    if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("Expected a file at "+path.string());
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

// Use the same sampling, acceleration and worker budget for a preview and each trial leg.
inline NSArray<NSString *> *previewSettings(bool uhd=false) {
    return @[@"--threads",@"2",@"--accel",@"bvh",@"--res",uhd?@"3840x2160":@"640x360",
             @"--samples",@"16",@"--seed",@"271828",@"--quiet"];
}
inline NSArray<NSString *> *previewArguments(const std::filesystem::path &scene, NSString *png,bool uhd=false,
                                            NSString *livePath=nil, NSString *checkpoint=nil) {
    auto args=[NSMutableArray arrayWithObjects:@"-r",@"-scene",ns(scene.string()),nil];
    [args addObjectsFromArray:previewSettings(uhd)];
    [args addObjectsFromArray:@[@"--out",png,@"--live-view",livePath ?:
        [png.stringByDeletingPathExtension stringByAppendingPathExtension:@"vxlive"]]];
    if (checkpoint) [args addObjectsFromArray:@[@"--checkpoint",checkpoint]];
    return args;
}
} // namespace studio
