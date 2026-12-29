#import "ABTrial.h"
#import <CommonCrypto/CommonDigest.h>
#include "ABPixels.h"
#include <algorithm>
#include <array>
#include <cmath>

using namespace studio;
namespace fs=std::filesystem;

namespace {
NSString *digest(const fs::path &path) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("Missing file — "+path.string());
    std::ifstream input(path,std::ios::binary);
    CC_SHA256_CTX ctx;
    CC_SHA256_Init(&ctx);
    std::array<char,65536> buf;
    while (input.read(buf.data(),buf.size()) || input.gcount())
        CC_SHA256_Update(&ctx,buf.data(),static_cast<CC_LONG>(input.gcount()));
    if (!input.eof()) throw std::runtime_error("Cannot read "+path.string());
    unsigned char bytes[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(bytes,&ctx);
    return [[NSData dataWithBytes:bytes length:sizeof bytes] base64EncodedStringWithOptions:0];
}

NSDictionary *fingerprint(const ABTrial &trial) {
    auto hashes=[NSMutableDictionary dictionary];
    for (const auto &p:sceneAssets(trial.scene,trial.source.parent_path()))
        hashes[ns(p.string())]=digest(p);
    return @{@"assets":hashes,@"vxR":digest(root()/"build/vxR"),@"settings":previewSettings()};
}

void writeJSON(const fs::path &path,id value) {
    NSError *error=nil;
    NSData *data=[NSJSONSerialization dataWithJSONObject:value
              options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:&error];
    if (!data || ![data writeToFile:ns(path.string()) options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
}

NSDictionary *readJSON(const fs::path &path) {
    if (!fs::is_regular_file(path) || fs::file_size(path)>16*1024*1024)
        throw std::runtime_error("Missing or oversized record — "+path.filename().string());
    auto data=[NSData dataWithContentsOfFile:ns(path.string())];
    id obj=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nil]:nil;
    if (![obj isKindOfClass:NSDictionary.class])
        throw std::runtime_error("Invalid JSON in "+path.filename().string());
    return obj;
}

NSArray *checkedMarks(NSArray *points) {
    if (![points isKindOfClass:NSArray.class] || points.count>3)
        throw std::runtime_error("Invalid trial markers.");
    for (NSArray *p in points) {
        if (![p isKindOfClass:NSArray.class] || p.count!=2) throw std::runtime_error("Invalid marker.");
        for (int i=0;i<2;i++) {
            NSNumber *v=p[i];
            if (![v isKindOfClass:NSNumber.class] || v.doubleValue!=v.intValue ||
                v.intValue<0 || v.intValue>=(i?360:640)) throw std::runtime_error("Invalid marker coordinate.");
        }
    }
    return [points copy];
}

NSArray *names(const ABTrial &trial) {
    auto result=[NSMutableArray array];
    for (auto index:trial.material.targets) [result addObject:ns(trial.scene.nodes().at(index).name)];
    return result;
}

NSDictionary *outputs(const ABTrial &trial) {
    auto files=[NSMutableDictionary dictionary];
    for (const std::string leg:{"A","Repeat","Binding","B"}) {
        if (leg=="Binding" && !trial.local) continue;
        for (const auto ext:{".png",".npy",".exr"}) {
            const auto name=leg+ext;
            files[ns(name)]=digest(trial.directory/name);
        }
    }
    return files;
}

void checkPair(const fs::path &dir,const std::string &leg,bool requireEqual) {
    auto p=ABPixels::load(dir/"A.npy",dir/(leg+".npy"));
    if (p.width!=640 || p.height!=360) throw std::runtime_error("Unexpected render dimensions.");
    if (requireEqual && !p.identical)
        throw std::runtime_error(leg+" control differs from A. Comparison stopped. Inspect the raw files.");
}
} // namespace

ABTrial ABTrial::pin(const Document &d,const fs::path &path,const std::vector<size_t> &selection) {
    if (!path.is_absolute()) throw std::runtime_error("Open a scene before pinning A.");
    validatePreview(d);
    ABTrial t;
    t.source=path;
    t.scene=Document::parse(d.serialize());
    t.material=inspectMaterial(t.scene,selection);
    t.roughness=std::min(1.,t.material.roughness+.15);
    return t;
}

Document ABTrial::variant(double value) const {
    auto doc=scene;
    applyRoughness(doc,material.targets,value,local);
    return doc;
}

void ABTrial::verifyInputs() const {
    if (inputs && ![inputs isEqual:fingerprint(*this)])
        throw std::runtime_error("Renderer, settings or assets changed. Pin a new trial for these inputs.");
}

void ABTrial::prepare() {
    const auto b=variant(roughness);
    if (inputs) verifyInputs();
    else inputs=fingerprint(*this);
    directory=root()/"images/editor/ab"/str(NSUUID.UUID.UUIDString);
    if (!fs::create_directories(directory)) throw std::runtime_error("Trial folder already exists.");
    auto snapshot=[&](const char *file,const Document &doc){
        writeFile(directory/file,copyInDirectory(doc,source.parent_path(),directory));
    };
    writeFile(directory/"pinned.vx",scene.serialize());
    snapshot("A.vx",scene);
    if (local) snapshot("Binding.vx",variant(material.roughness));
    snapshot("B.vx",b);
    writeJSON(directory/"trial.json",@{@"format":@"vxRStudio.AB.1",@"source":ns(source.string()),
        @"pinnedSHA256":digest(directory/"pinned.vx"),@"inputsSHA256":inputs,
        @"targets":names(*this),@"local":@(local),@"roughness":@(roughness),
        @"prediction":prediction,@"baseline":@(material.roughness)});
    saveMarks(marks);
}

void ABTrial::saveMarks(NSArray *points) {
    marks=checkedMarks(points);
    if (!directory.empty()) writeJSON(directory/"marks.json",@{@"points":marks});
}

ABTrial ABTrial::open(const fs::path &recipe) {
    if (recipe.filename()!="trial.json") throw std::runtime_error("Choose a Studio trial.json file.");
    const auto dir=recipe.parent_path();
    auto info=readJSON(recipe);
    if (![info[@"format"] isEqual:@"vxRStudio.AB.1"] || ![info[@"source"] isKindOfClass:NSString.class] ||
        ![info[@"targets"] isKindOfClass:NSArray.class] || ![info[@"local"] isKindOfClass:NSNumber.class] ||
        ![info[@"roughness"] isKindOfClass:NSNumber.class] || ![info[@"prediction"] isKindOfClass:NSString.class] ||
        ![info[@"inputsSHA256"] isKindOfClass:NSDictionary.class] ||
        ![info[@"pinnedSHA256"] isEqual:digest(dir/"pinned.vx")])
        throw std::runtime_error("Invalid trial or modified pin.");
    auto doc=Document::parse(readFile(dir/"pinned.vx"));
    std::vector<size_t> selection;
    for (size_t i=0;i<doc.nodes().size();++i)
        if ([info[@"targets"] containsObject:ns(doc.nodes()[i].name)]) selection.push_back(i);
    auto t=pin(doc,str(info[@"source"]),selection);
    t.directory=dir;
    t.inputs=info[@"inputsSHA256"];
    t.local=[info[@"local"] boolValue];
    t.roughness=[info[@"roughness"] doubleValue];
    t.prediction=info[@"prediction"];
    t.marks=checkedMarks(readJSON(dir/"marks.json")[@"points"]);
    if (![names(t) isEqual:info[@"targets"]] || ![info[@"baseline"] isEqual:@(t.material.roughness)])
        throw std::runtime_error("Saved targets or base roughness changed.");
    auto check=[&](const char *file,const Document &scene) {
        if (readFile(dir/file)!=copyInDirectory(scene,t.source.parent_path(),dir))
            throw std::runtime_error(std::string(file)+" does not match the saved recipe.");
    };
    check("A.vx",t.scene);
    check("B.vx",t.variant(t.roughness));
    if (t.local) check("Binding.vx",t.variant(t.material.roughness));
    return t;
}

void ABTrial::verifyResults() const {
    if (!fs::exists(directory/"results.json")) throw std::runtime_error("Incomplete run. Render again to compare.");
    if (![readJSON(directory/"results.json")[@"files"] isEqual:outputs(*this)])
        throw std::runtime_error("A saved result has changed. Render again to compare.");
    checkPair(directory,"Repeat",true);
    if (local) checkPair(directory,"Binding",true);
    checkPair(directory,"B",false);
}

NSString *ABTrial::png(const char *leg) const {
    return ns((directory/(std::string(leg)+".png")).string());
}

@implementation ABRunner {
    NSTask *_task;
    BOOL _cancelled;
}
- (void)cancel {
    @synchronized(self) {
        _cancelled=YES;
        if (_task.running) [_task terminate];
    }
}
- (void)run:(ABTrial &)trial progress:(void (^)(NSString *,BOOL))progress {
    progress(@"Checking scene and asset fingerprints…",NO);
    trial.prepare();
    auto dir=trial.directory;
    auto times=[NSMutableDictionary dictionary];
    unsigned i=0;
    for (const std::string leg:{"A","Repeat","Binding","B"}) {
        if (leg=="Binding" && !trial.local) continue;
        NSString *title=leg=="Repeat"?@"A/A repeat":leg=="Binding"?@"Local shader control":ns(leg);
        ++i;
        progress([NSString stringWithFormat:@"%u / %d    Rendering %@…",i,trial.local?4:3,title],i==2);
        NSString *log=ns((dir/(leg+".log")).string());
        [NSFileManager.defaultManager createFileAtPath:log contents:nil attributes:nil];
        auto handle=[NSFileHandle fileHandleForWritingAtPath:log];
        if (!handle) throw std::runtime_error("Cannot open render log.");
        NSTask *task=[NSTask new];
        task.executableURL=[NSURL fileURLWithPath:ns((root()/"build/vxR").string())];
        task.currentDirectoryURL=[NSURL fileURLWithPath:ns(root().string())];
        task.arguments=previewArguments(dir/(leg=="Repeat"?"A.vx":leg+".vx"),trial.png(leg.c_str()));
        task.standardOutput=handle; task.standardError=handle;
        const auto start=NSProcessInfo.processInfo.systemUptime;
        @synchronized(self) {
            if (_cancelled) throw std::runtime_error("Trial stopped.");
            NSError *error=nil;
            if (![task launchAndReturnError:&error]) throw std::runtime_error(str(error.localizedDescription));
            _task=task;
        }
        [task waitUntilExit];
        [handle closeFile];
        @synchronized(self) {
            _task=nil;
            if (_cancelled) throw std::runtime_error("Trial stopped.");
        }
        times[ns(leg)]=@(NSProcessInfo.processInfo.systemUptime-start);
        if (task.terminationStatus!=0) throw std::runtime_error("Render failed. See "+leg+".log.");
        if (leg!="A") checkPair(dir,leg,leg!="B");
    }
    trial.verifyInputs();
    writeJSON(dir/"results.json",@{@"files":outputs(trial),@"processSeconds":times});
}
@end
