#import "ABTrial.h"
#import <CommonCrypto/CommonDigest.h>
#include <iostream>

using namespace studio;
namespace fs = std::filesystem;

namespace {
void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

template<class F> void reject(F action, const char *why) {
    try { action(); } catch (const std::runtime_error &) { return; }
    throw std::runtime_error(why);
}

// This target uses the current directory as STUDIO_ROOT. Never touch a real build.
struct Fixture {
    fs::path previous = fs::current_path();
    fs::path dir = fs::temp_directory_path() / str(NSUUID.UUID.UUIDString);
    Fixture() {
        check(fs::create_directory(dir), "Cannot create test directory");
        fs::current_path(dir);
    }
    ~Fixture() {
        std::error_code ec;
        fs::current_path(previous, ec);
        fs::remove_all(dir, ec);
    }
};

// Handcrafted files let the verifier distinguish a digest mismatch from an
// authentic control that differs from A, without executing a renderer.
void results(const ABTrial &t, const std::string &badControl = {}) {
    std::string pixels("\x93NUMPY\x01\x00\x76\x00", 10);
    pixels += "{'descr': '<f8', 'fortran_order': False, 'shape': (360, 640, 3), }";
    pixels.resize(127, ' ');
    pixels += '\n';
    pixels.resize(128 + 640*360*24, '\0');
    auto files = [NSMutableDictionary dictionary];
    for (const std::string leg : {"A", "Repeat", "Binding", "B"}) {
        pixels[135] = leg == "B" || leg == badControl ? '\x3f' : 0;
        for (const std::string ext : {".npy", ".exr", ".png"}) {
            const auto file = leg + ext;
            const auto &bytes = ext == ".npy" ? pixels : leg;
            writeFile(t.directory/file, bytes);
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256(bytes.data(), CC_LONG(bytes.size()), digest);
            files[ns(file)] = [[NSData dataWithBytes:digest length:sizeof digest] base64EncodedStringWithOptions:0];
        }
    }
    auto json = [NSJSONSerialization dataWithJSONObject:@{@"files":files} options:0 error:nil];
    check([json writeToFile:ns((t.directory/"results.json").string()) atomically:YES], "Cannot write fixture results");
}

void run() {
    Fixture f;
    check(root() == fs::current_path(), "Expected a disposable STUDIO_ROOT");
    fs::create_directory("build");
    writeFile("build/vxR", "dummy");
    writeFile("material.png", "asset");
    const auto source = root()/"scene.vx";
    const std::string text = "#vxR scene\n#format ascii 1.0\n"
        "node\n{\nname = \"settings\"\ntype = \"vxRenderSettings\"\n}\n"
        "node\n{\nname = \"metal\"\ntype = \"vxShader\"\nroughness = 0.33\nalbedoMap = \"material.png\"\n}\n"
        "node\n{\nname = \"first\"\ntype = \"vxSphere\"\nshader = \"metal\"\n}\n"
        "node\n{\nname = \"second\"\ntype = \"vxSphere\"\nshader = \"metal\"\n}\n";
    writeFile(source, text);
    auto doc = Document::parse(text);
    doc.createGroup("Pair", {2, 3}); // unsaved edit
    auto trial = ABTrial::pin(doc, source, {2, 3});
    trial.prediction = @"Softer highlights on both spheres";
    trial.roughness = .48;
    trial.prepare();
    const auto recipe = trial.directory/"trial.json";
    trial.saveMarks(@[@[@0,@0], @[@639,@359], @[@32,@128]]);
    reject([&]{ trial.saveMarks(@[@[@640,@359]]); }, "Accepted out-of-range marker");
    reject([&]{ trial.saveMarks(@[@[@1,@2.5]]); }, "Accepted fractional marker");
    auto replay = ABTrial::open(recipe);
    check(replay.local && replay.material.targets == doc.groupIndices(0) &&
          replay.scene.serialize() == doc.serialize() && replay.roughness == .48 &&
          [replay.prediction isEqual:trial.prediction] && [replay.marks isEqual:trial.marks] &&
          replay.marks.count == 3, "Lost trial settings or pinned edits");
    reject([&]{ replay.verifyResults(); }, "Accepted missing results");
    results(replay);
    replay.verifyResults();
    replay.saveMarks(replay.marks);
    auto data=[NSData dataWithContentsOfFile:ns((trial.directory/"marks.json").string())];
    NSDictionary *stats=[NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    // The first channel of B at (0,0) has a single nonzero high byte (0x3f).
    // The corner marker's 9x9 footprint clips to 5x5.
    double expected=.2126*(0x1p-15/25.);
    check([stats[@"patches"] count]==3 && [stats[@"linearRGB64RMSE"] doubleValue]>0 &&
          [stats[@"patches"][0][@"deltaY"] doubleValue]==expected &&
          [stats[@"patches"][1][@"deltaY"] doubleValue]==0,"Incorrect raw patch report");
    writeFile(trial.directory/"A.npy","replaced");
    reject([&]{ replay.saveMarks(@[]); }, "Wrote a new report for changed masters");
    results(replay);
    writeFile(trial.directory/"B.exr", "changed");
    reject([&]{ replay.verifyResults(); }, "Accepted modified output");
    for (auto leg : {"Binding","Repeat"}) {
        results(replay, leg);
        reject([&]{ replay.verifyResults(); }, "Accepted a different control image");
    }
    for (auto path : {"material.png","build/vxR"}) {
        const auto saved = readFile(path);
        writeFile(path, "changed");
        reject([&]{ replay.prepare(); }, "Replayed with changed inputs");
        writeFile(path, saved);
    }
    replay.prepare();
    check(replay.directory != trial.directory && ABTrial::open(replay.directory/"trial.json").scene.serialize()
          == doc.serialize(), "Replay overwrote the first trial or changed A");
    for (auto file : {"pinned.vx","A.vx","Binding.vx","B.vx"}) {
        const auto path = trial.directory/file;
        const auto saved = readFile(path);
        writeFile(path, saved + "\n");
        reject([&]{ ABTrial::open(recipe); }, "Accepted a modified saved scene");
        writeFile(path, saved);
    }
    check(readFile(source) == text, "Trial modified the original scene");
}
} // namespace

int main() {
    @autoreleasepool {
        try { run(); }
        catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
    }
    return 0;
}
