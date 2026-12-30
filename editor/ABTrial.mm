#import "ABTrial.h"
#import "Recovery.h"
#import <CommonCrypto/CommonDigest.h>
#include "ABPixels.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <copyfile.h>
#include <sstream>
#include <unistd.h>

using namespace studio;
namespace fs=std::filesystem;

namespace {
enum class Start { Fresh, Prepared, Resume };

// Hold an advisory lock through all legs, including quiet stretches during
// denoising, export and hashing. Closing or crashing releases it automatically.
struct RunLock {
    int fd;
    explicit RunLock(const fs::path &directory,Start mode)
        : fd(::open((directory/"runner.lock").c_str(),
                    (mode==Start::Resume?0:mode==Start::Prepared?O_CREAT:O_CREAT|O_EXCL)|
                    O_RDWR|O_EXLOCK|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW,0600)) {
        if (fd<0) throw std::runtime_error("Cannot lock this trial. Check for another running copy.");
    }
    RunLock(const RunLock &)=delete;
    RunLock &operator=(const RunLock &)=delete;
    ~RunLock() { ::close(fd); }
};

void requireQueuedFolder(const fs::path &dir) {
    if (![[NSUUID alloc] initWithUUIDString:ns(dir.filename().string())] ||
        !fs::is_directory(fs::symlink_status(dir)) ||
        !fs::equivalent(dir.parent_path(),root()/"images/editor/ab"))
        throw std::runtime_error("Expected a queued Studio trial from this workspace.");
}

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
    NSMutableDictionary *inputs=[@{@"assets":hashes,@"vxR":digest(root()/"build/vxR"),
                                   @"settings":previewSettings(trial.uhd())} mutableCopy];
    // --accel sets the scene accelerator only. Match Grid and GeoGrid's
    // separate traversal overrides in the environment bindLiveRenderer uses.
    // Omit defaults to preserve existing pins made with auto / BVH.
    auto env=NSProcessInfo.processInfo.environment;
    if ([env[@"VXR_GRID"] isEqual:@"ref"]) inputs[@"VXR_GRID"]=@"ref";
    if ([env[@"VXR_MESH"] isEqual:@"ref"] || [env[@"VXR_MESH"] isEqual:@"csr"])
        inputs[@"VXR_MESH"]=env[@"VXR_MESH"];
    return inputs.copy;
}

void writeJSON(const fs::path &path,id value) {
    NSError *error=nil;
    NSData *data=[NSJSONSerialization dataWithJSONObject:value
              options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:&error];
    if (!data) throw std::runtime_error(str(error.localizedDescription));
    publishRecovery(path,data);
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

NSArray *checkedMarks(NSArray *points,const ABTrial &trial) {
    if (![points isKindOfClass:NSArray.class] || points.count>3)
        throw std::runtime_error("Invalid trial markers.");
    for (NSArray *p in points) {
        if (![p isKindOfClass:NSArray.class] || p.count!=2) throw std::runtime_error("Invalid marker.");
        for (int i=0;i<2;i++) {
            NSNumber *v=p[i];
            if (![v isKindOfClass:NSNumber.class] || v.doubleValue!=v.intValue ||
                v.intValue<0 || v.intValue>=(i?trial.height():trial.width())) throw std::runtime_error("Invalid marker coordinate.");
        }
    }
    return [points copy];
}

NSArray *names(const ABTrial &trial) {
    auto result=[NSMutableArray array];
    for (auto index:trial.material.targets) [result addObject:ns(trial.scene.nodes().at(index).name)];
    return result;
}

NSArray<NSString *> *stages(const ABTrial &trial) {
    return trial.local ? @[@"A",@"Repeat",@"Binding",@"B"] : @[@"A",@"Repeat",@"B"];
}

NSDictionary *outputs(const ABTrial &trial,NSUInteger completed=4) {
    auto files=[NSMutableDictionary dictionary];
    for (NSString *stage in stages(trial)) {
        if (!completed) break;
        --completed;
        for (const auto ext:{".png",".npy",".exr"}) {
            const auto name=str(stage)+ext;
            files[ns(name)]=digest(trial.directory/name);
        }
    }
    return files;
}

ABPixels checkPair(const ABTrial &trial,const std::string &leg,bool requireEqual) {
    const auto &dir=trial.directory;
    auto p=ABPixels::load(dir/"A.npy",dir/(leg+".npy"));
    if (p.width!=size_t(trial.width()) || p.height!=size_t(trial.height())) throw std::runtime_error("Unexpected render dimensions.");
    if (requireEqual && !p.identical)
        throw std::runtime_error(leg+" control differs from A. Comparison stopped. Inspect the raw files.");
    return p;
}

NSDictionary *measurements(const ABPixels &pixels,NSArray *points) {
    auto patches=[NSMutableArray array];
    auto rgb=[](ABRGB v){ return @[@(v[0]),@(v[1]),@(v[2])]; };
    for (NSArray *p in points) {
        size_t x=[p[0] unsignedIntegerValue],y=[p[1] unsignedIntegerValue];
        auto a=pixels.meanA(x,y),b=pixels.meanB(x,y),delta=pixels.meanDelta(x,y);
        [patches addObject:@{@"center":p,@"A":rgb(a),@"B":rgb(b),@"B-A":rgb(delta),
                             @"Y_A":@(luminance(a)),@"Y_B":@(luminance(b)),@"deltaY":@(luminance(delta))}];
    }
    return @{@"points":points,@"patchSize":@(pixels.patchSize()),@"width":@(pixels.width),
             @"height":@(pixels.height),@"patches":patches,@"linearRGB64RMSE":@(pixels.rmse),
             @"maxAbsoluteDifference":@(pixels.maxAbs),@"identical":@(pixels.identical)};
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

void ABTrial::setUHD(bool enabled) {
    if (enabled==uhd_) return;
    // Each preview pixel covers six UHD pixels per axis. Choose the upper
    // middle pixel so [center-27, center+27) spans the original 9x9 footprint.
    auto converted=[NSMutableArray array];
    auto remap=[enabled](NSNumber *v){ return @(enabled ? v.intValue*6+3 : v.intValue/6); };
    for (NSArray *p in checkedMarks(marks,*this))
        [converted addObject:@[remap(p[0]),remap(p[1])]];
    if (inputs) {
        if (![inputs[@"settings"] isEqual:previewSettings(uhd_)])
            throw std::runtime_error("Saved render settings do not match the selected resolution.");
        NSMutableDictionary *updated=[inputs mutableCopy];
        updated[@"settings"]=previewSettings(enabled);
        inputs=updated;
    }
    detachOutputs(); // A new size always starts a new run.
    uhd_=enabled;
    marks=converted.copy;
}

void ABTrial::prepare() { prepare(false); }

std::string ABTrial::prepareQueued() {
    prepare(true);
    queuedDigest_=str(digest(directory/"trial.json"));
    return queuedDigest_;
}

void ABTrial::prepare(bool queued) {
    queuedDigest_.clear();
    const auto b=variant(roughness);
    if (inputs) verifyInputs();
    else inputs=fingerprint(*this);
    liveView=true;
    checkpointing=true;
    directory=root()/"images/editor/ab"/str(NSUUID.UUID.UUIDString);
    if (!fs::create_directories(directory)) throw std::runtime_error("Trial folder already exists.");
    auto snapshot=[&](const char *file,const Document &doc){
        writeFile(directory/file,copyInDirectory(doc,source.parent_path(),directory));
    };
    writeFile(directory/"pinned.vx",scene.serialize());
    snapshot("A.vx",scene);
    if (local) snapshot("Binding.vx",variant(material.roughness));
    snapshot("B.vx",b);
    // Queue entries must be durable even if Studio exits before the first run.
    for (auto name:{"pinned.vx","A.vx","B.vx"}) syncRecoveryFile(directory/name);
    if (local) syncRecoveryFile(directory/"Binding.vx");
    syncRecoveryFile(directory.parent_path());
    saveMarks(marks);
    writeJSON(directory/"trial.json",@{@"format":@"vxRStudio.AB.1",@"source":ns(source.string()),
        @"pinnedSHA256":digest(directory/"pinned.vx"),@"inputsSHA256":inputs,
        @"targets":names(*this),@"local":@(local),@"roughness":@(roughness),@"liveView":@1,@"checkpoints":@1,
        @"prediction":prediction,@"baseline":@(material.roughness),@"queued":@(queued)});
}

void ABTrial::saveMarks(NSArray *points,const ABPixels *displayed) {
    marks=checkedMarks(points,*this);
    if (directory.empty()) return;
    if (!fs::exists(directory/"results.json")) {
        writeJSON(directory/"marks.json",@{@"points":marks,@"width":@(width()),
            @"height":@(height()),@"patchSize":@(uhd_?54:9)});
        return;
    }
    // Refuse to attach new measurements to a replaced master.
    NSDictionary *files=readJSON(directory/"results.json")[@"files"];
    for (const auto file:{"A.npy","B.npy"})
        if (![files isKindOfClass:NSDictionary.class] || ![files[ns(file)] isEqual:digest(directory/file)])
            throw std::runtime_error("A raw master changed. Markers were not saved.");
    if (displayed) {
        if (displayed->width!=size_t(width()) || displayed->height!=size_t(height()))
            throw std::runtime_error("Displayed image size differs from the saved trial.");
        writeJSON(directory/"marks.json",measurements(*displayed,marks));
    } else writeJSON(directory/"marks.json",measurements(checkPair(*this,"B",false),marks));
}

// The renderer already logs progress. Read only the tail, including for a
// trial launched on the command line. The log never authorizes a result.
ABProgress ABTrial::progress() const {
    ABProgress p;
    if (directory.empty()) return p;
    int fd=::open((directory/"runner.lock").c_str(),O_RDONLY|O_SHLOCK|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
    const bool legacy=fd<0 && errno==ENOENT;
    p.active=fd<0 && errno==EWOULDBLOCK;
    if (fd>=0) ::close(fd);
    p.count=local?4:3;
    for (NSString *name in @[@"B",@"Binding",@"Repeat",@"A"]) {
        if (!local && [name isEqual:@"Binding"]) continue;
        NSString *file=ns((directory/(str(name)+".log")).string());
        auto attr=[NSFileManager.defaultManager attributesOfItemAtPath:file error:nil];
        if (!attr) continue;
        p.leg=[name isEqual:@"A"]?1:[name isEqual:@"Repeat"]?2:[name isEqual:@"Binding"]?3:p.count;
        p.name=name;
        p.label=[name isEqual:@"Repeat"]?@"A/A repeat":[name isEqual:@"Binding"]?@"Binding control":name;
        std::ifstream in(file.fileSystemRepresentation,std::ios::binary);
        if (attr.fileSize>4096) in.seekg(-4096,std::ios::end);
        const std::string tag="Render progress ";
        for (std::string line; std::getline(in,line);) {
            if (line.find("Finished render :")!=std::string::npos) p.exporting=true;
            const auto start=line.find(tag);
            if (start==std::string::npos) continue;
            double n;
            char symbol;
            if (std::istringstream(line.substr(start+tag.size()))>>n>>symbol && symbol=='%' && n>=0 && n<=100)
                p.percent=n;
        }
        // Pre-lock runners can be silent for over 30 seconds during UHD output.
        if (legacy) p.active=attr.fileModificationDate.timeIntervalSinceNow > (p.exporting ? -180 : -30);
        break;
    }
    return p;
}

// An attached viewer never signals a PID from a file. Only the owning runner
// can terminate its own NSTask. Every run has a fresh directory.
bool ABTrial::stopRequested() const {
    return !directory.empty() && [NSFileManager.defaultManager fileExistsAtPath:ns((directory/"stop.request").string())];
}
static void request(const ABTrial &t,const char *file) {
    if (!t.liveView || t.directory.empty() || !fs::is_regular_file(t.directory/"runner.lock") ||
        !t.progress().active || fs::exists(t.directory/"results.json"))
        throw std::runtime_error("No active Studio runner is accepting requests.");
    publishRecovery(t.directory/file,NSData.data);
}
void ABTrial::requestStop() const { request(*this,"stop.request"); }
void ABTrial::requestPause() const {
    if (!checkpointing) throw std::runtime_error("This runner predates pause support.");
    request(*this,"pause.request");
}
bool ABTrial::paused() const {
    std::error_code ec;
    return checkpointing && !directory.empty() && fs::is_regular_file(directory/"paused.json",ec)
        && !fs::exists(directory/"results.json",ec) && !stopRequested();
}
bool ABTrial::interrupted() const {
    if (!paused()) return false;
    try {
        return !fs::exists(directory/"pause.request") &&
            [readJSON(directory/"paused.json")[@"format"] isEqual:@"vxRStudio.Running.1"];
    } catch (const std::exception &) { return false; }
}

ABTrial ABTrial::openQueued(const fs::path &recipe,const std::string &expectedDigest) {
    requireQueuedFolder(recipe.parent_path());
    if (recipe.filename()!="trial.json" || !fs::is_regular_file(fs::symlink_status(recipe)) ||
        expectedDigest!=str(digest(recipe)) || ![readJSON(recipe)[@"queued"] isEqual:@YES])
        throw std::runtime_error("Missing or changed queued recipe.");
    auto trial=open(recipe);
    trial.queuedDigest_=expectedDigest;
    return trial;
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
    t.uhd_=[t.inputs[@"settings"] isEqual:previewSettings(true)];
    if (![t.inputs[@"settings"] isEqual:previewSettings(t.uhd_)])
        throw std::runtime_error("Unsupported trial resolution or render settings.");
    t.local=[info[@"local"] boolValue];
    t.liveView=[info[@"liveView"] isEqual:@1];
    t.checkpointing=[info[@"checkpoints"] isEqual:@1];
    t.roughness=[info[@"roughness"] doubleValue];
    t.prediction=info[@"prediction"];
    auto markers=readJSON(dir/"marks.json");
    // Older 640 × 360 trials saved coordinates without a raster size.
    if ((t.uhd_ || markers[@"width"] || markers[@"height"] || markers[@"patchSize"]) &&
        (![markers[@"width"] isEqual:@(t.width())] || ![markers[@"height"] isEqual:@(t.height())] ||
         ![markers[@"patchSize"] isEqual:@(t.uhd_?54:9)]))
        throw std::runtime_error("Saved patch dimensions do not match the trial.");
    t.marks=checkedMarks(markers[@"points"],t);
    if (![names(t) isEqual:info[@"targets"]] || ![info[@"baseline"] isEqual:@(t.material.roughness)])
        throw std::runtime_error("Saved targets or base roughness changed.");
    t.verifySnapshots();
    return t;
}

void ABTrial::verifySnapshots() const {
    if (readFile(directory/"pinned.vx")!=scene.serialize())
        throw std::runtime_error("The pinned scene changed during this trial.");
    auto check=[&](const char *file,const Document &doc) {
        if (readFile(directory/file)!=copyInDirectory(doc,source.parent_path(),directory))
            throw std::runtime_error(std::string(file)+" does not match the saved recipe.");
    };
    check("A.vx",scene);
    check("B.vx",variant(roughness));
    if (local) check("Binding.vx",variant(material.roughness));
}

double ABTrial::verifyResults(NSString **baselineHash) const {
    if (!fs::exists(directory/"results.json")) throw std::runtime_error("Incomplete run. Render again to compare.");
    verifySnapshots();
    NSDictionary *files=readJSON(directory/"results.json")[@"files"];
    if (![files isEqual:outputs(*this)])
        throw std::runtime_error("A saved result has changed. Render again to compare.");
    checkPair(*this,"Repeat",true);
    if (local) checkPair(*this,"Binding",true);
    auto error=checkPair(*this,"B",false).rmse;
    if (baselineHash) *baselineHash=files[@"A.npy"];
    return error;
}

NSDictionary *ABTrial::times() const {
    NSDictionary *t=readJSON(directory/"results.json")[@"processSeconds"];
    if (![t isKindOfClass:NSDictionary.class] || ![t[@"A"] isKindOfClass:NSNumber.class] ||
        ![t[@"B"] isKindOfClass:NSNumber.class]) return nil;
    return t;
}

NSString *ABTrial::png(const char *leg) const {
    return ns((directory/(std::string(leg)+".png")).string());
}

namespace {
void checkOutputPath(const fs::path &path) {
    auto status=fs::symlink_status(path);
    if (status.type()!=fs::file_type::not_found &&
        (!fs::is_regular_file(status) || fs::hard_link_count(path)!=1))
        throw std::runtime_error("Unexpected file in the trial folder — "+path.filename().string());
}
// A crash before publication can leave a lock but cannot have launched vxR.
// Check again under that lock before treating the folder as unstarted.
void requireUnstarted(const fs::path &dir) {
    auto absent=[&](const fs::path &file) {
        if (fs::symlink_status(dir/file).type()!=fs::file_type::not_found)
            throw std::runtime_error("Queued trial already has work or was stopped. Check "+file.string());
    };
    for (auto file:{"stop.request","paused.json","results.json"}) absent(file);
    for (const std::string leg:{"A","Repeat","Binding","B"})
        for (auto ext:{".vxcheck",".log",".vxlive",".last.vxlive",".png",".npy",".exr"}) absent(leg+ext);
}
id checkpointHash(const fs::path &path) {
    checkOutputPath(path);
    return fs::exists(path)?(id)digest(path):NSNull.null;
}
void requireRecoveryFolder(const ABTrial &t) {
    const auto &dir=t.directory;
    if (!t.paused() || !fs::is_directory(fs::symlink_status(dir)) ||
        !fs::equivalent(dir.parent_path(),root()/"images/editor/ab"))
        throw std::runtime_error("Choose a paused Studio trial from this workspace.");
}
NSDictionary *verifiedPause(const ABTrial &t) {
    const auto &dir=t.directory;
    t.verifyInputs();
    t.verifySnapshots();
    auto state=readJSON(dir/"paused.json");
    auto list=stages(t);
    auto index=[list indexOfObject:state[@"stage"] ?: @""];
    NSDictionary *times=state[@"processSeconds"];
    NSNumber *elapsed=state[@"elapsed"];
    bool running=[state[@"format"] isEqual:@"vxRStudio.Running.1"];
    if ((!running && ![state[@"format"] isEqual:@"vxRStudio.Pause.1"]) || index==NSNotFound ||
        ![state[@"recipe"] isEqual:digest(dir/"trial.json")] ||
        ![times isKindOfClass:NSDictionary.class] || times.count!=index ||
        ![elapsed isKindOfClass:NSNumber.class] || !std::isfinite(elapsed.doubleValue) || elapsed.doubleValue<0)
        throw std::runtime_error("The paused trial record or recipe has changed.");
    for (NSUInteger i=0;i<index;++i) {
        NSNumber *value=times[list[i]];
        if (![value isKindOfClass:NSNumber.class] || !std::isfinite(value.doubleValue) || value.doubleValue<0)
            throw std::runtime_error("Invalid stage time.");
    }
    if (![state[@"files"] isEqual:outputs(t,index)])
        throw std::runtime_error("A completed stage has changed. Cannot resume.");
    for (NSUInteger i=1;i<index;++i) checkPair(t,str(list[i]),true);
    const auto leg=str(list[index]);
    // Sealed pauses are immutable. While running, the journal grows after
    // publication. vxR checks its header and every complete span on restore.
    const auto checkpoint=dir/(leg+".vxcheck");
    checkOutputPath(checkpoint);
    if (!running && ![state[@"checkpoint"] isEqual:checkpointHash(checkpoint)])
        throw std::runtime_error("The pixel checkpoint is missing or changed. Cannot resume.");
    if (running) {
        NSNumber *start=state[@"started"];
        if (![start isKindOfClass:NSNumber.class] || !std::isfinite(start.doubleValue) || start.doubleValue<=0)
            throw std::runtime_error("Invalid recovery start time.");
        // Use the last renderer activity, excluding time the computer was off.
        double last=start.doubleValue;
        for (auto path:{checkpoint,dir/(leg+".log")}) {
            auto attrs=[NSFileManager.defaultManager attributesOfItemAtPath:ns(path.string()) error:nil];
            last=std::max(last,attrs.fileModificationDate.timeIntervalSince1970);
        }
        NSMutableDictionary *recovered=[state mutableCopy];
        recovered[@"elapsed"]=@(elapsed.doubleValue+(last-start.doubleValue));
        return recovered;
    }
    return state;
}
}
void ABTrial::verifyPause() const { requireRecoveryFolder(*this); verifiedPause(*this); }

@implementation ABRunner {
    NSTask *_task;
    fs::path _directory;
    fs::path _controls;
    std::string _targetDigest;
    NSDictionary *_controlFiles;
    BOOL _cancelled,_pausing;
}
- (BOOL)useControlsFrom:(const ABTrial &)source forTrial:(const ABTrial &)trial {
    _controls.clear();
    if (trial.queuedDigest().empty() || source.directory==trial.directory ||
        source.source!=trial.source || source.local!=trial.local ||
        source.material.targets!=trial.material.targets || ![source.inputs isEqual:trial.inputs] ||
        source.scene.serialize()!=trial.scene.serialize()) return NO;
    requireQueuedFolder(source.directory);
    source.verifySnapshots();
    trial.verifySnapshots();
    if (readFile(source.directory/"A.vx")!=readFile(trial.directory/"A.vx") ||
        (trial.local && readFile(source.directory/"Binding.vx")!=readFile(trial.directory/"Binding.vx"))) return NO;
    _controlFiles=readJSON(source.directory/"results.json")[@"files"];
    if (![_controlFiles isKindOfClass:NSDictionary.class]) throw std::runtime_error("Missing control fingerprints.");
    _controls=source.directory;
    _targetDigest=trial.queuedDigest();
    return YES;
}
- (void)cancel {
    @synchronized(self) {
        if (!_directory.empty() && !_cancelled && !fs::exists(_directory/"stop.request"))
            publishRecovery(_directory/"stop.request",NSData.data);
        _cancelled=YES;
        if (_task.running) [_task terminate];
    }
}
- (void)pause {
    @synchronized(self) {
        if (!_directory.empty() && !_pausing && !fs::exists(_directory/"pause.request"))
            publishRecovery(_directory/"pause.request",NSData.data);
        _pausing=YES;
        if (_task.running) [_task terminate];
    }
}
- (void)run:(ABTrial &)trial progress:(void (^)(NSString *,BOOL))progress {
    [self execute:trial mode:Start::Fresh progress:progress];
}
- (void)startPrepared:(ABTrial &)trial progress:(void (^)(NSString *,BOOL))progress {
    [self execute:trial mode:Start::Prepared progress:progress];
}
- (void)resume:(ABTrial &)trial progress:(void (^)(NSString *,BOOL))progress {
    [self execute:trial mode:Start::Resume progress:progress];
}
- (void)execute:(ABTrial &)request mode:(Start)mode progress:(void (^)(NSString *,BOOL))progress {
    const bool resuming=mode==Start::Resume;
    if (mode==Start::Fresh) {
        progress(@"Checking scene and asset fingerprints…",NO);
        request.prepare();
    } else if (mode==Start::Prepared) {
        requireQueuedFolder(request.directory);
        checkOutputPath(request.directory/"runner.lock");
    }
    auto dir=request.directory;
    const auto pauseFile=dir/"pause.request";
    const bool pending=resuming && fs::exists(pauseFile) && !request.progress().active;
    RunLock running(dir,mode);
    // Reopen the exact queued pin after taking ownership. A draft may have
    // changed since enqueueing, or a different runner may have finished it.
    ABTrial pinned;
    if (mode==Start::Prepared) {
        requireUnstarted(dir);
        pinned=ABTrial::openQueued(dir/"trial.json",request.queuedDigest());
    }
    auto &trial=mode==Start::Prepared?pinned:request;
    if (resuming) {
        requireRecoveryFolder(trial);
        // Manual resume after a crash while handling Pause. Do not consume
        // a new request received after acquiring the lease.
        if (pending && [readJSON(dir/"paused.json")[@"format"] isEqual:@"vxRStudio.Running.1"])
            fs::remove(pauseFile);
    }
    // Stop can arrive while the previous 4K masters are being hashed.
    // Persist requests as soon as we own the folder, before verification.
    @synchronized(self) {
        _directory=dir;
        if (_cancelled) publishRecovery(dir/"stop.request",NSData.data);
        else if (_pausing) publishRecovery(pauseFile,NSData.data);
    }
    if (mode==Start::Prepared) {
        progress(@"Checking queued scene and asset fingerprints…",NO);
        trial.verifyInputs();
    } else if (resuming) progress(@"Checking saved stages and pixels…",NO);
    auto list=stages(trial);
    NSDictionary *saved=nil;
    if (resuming) {
        try { saved=verifiedPause(trial); }
        catch (const std::exception &) {
            // Leave rejected automatic jobs for manual inspection.
            if (trial.interrupted()) publishRecovery(pauseFile,NSData.data);
            throw;
        }
    }
    const auto first=saved?[list indexOfObject:saved[@"stage"]]:0;
    NSMutableDictionary *times=saved?[saved[@"processSeconds"] mutableCopy]:[NSMutableDictionary dictionary];
    NSMutableDictionary *files=saved?[saved[@"files"] mutableCopy]:[NSMutableDictionary dictionary];
    auto recipe=digest(dir/"trial.json");
    if (!trial.queuedDigest().empty() && str(recipe)!=trial.queuedDigest())
        throw std::runtime_error("The queued recipe changed during verification.");
    const bool reuse=mode==Start::Prepared && !_controls.empty() && _targetDigest==trial.queuedDigest();
    NSString *controlsFrom=saved[@"controlsFrom"] ?: @"";
    // A viewer may already have requested another pause during verification.
    // Only the writer that seals a pause consumes that request.
    for (NSUInteger i=first;i<list.count;++i) {
        const auto leg=str(list[i]);
        const auto checkpoint=dir/(leg+".vxcheck");
        const auto live=dir/(leg+".vxlive");
        const bool continuing=resuming && i==first;
        for (auto ext:{".vxcheck",".log",".vxlive",".png",".npy",".exr"})
            checkOutputPath(dir/(leg+ext));
        trial.verifySnapshots();
        const double prior=continuing?[saved[@"elapsed"] doubleValue]:0;
        // This state is the commit point for all previous stages. Until it
        // is durable, the preceding checkpoint can always re-export its leg.
        writeJSON(dir/"paused.json",@{@"format":@"vxRStudio.Running.1",@"recipe":recipe,
            @"stage":list[i],@"elapsed":@(prior),@"processSeconds":times,@"files":files,@"controlsFrom":controlsFrom,
            @"started":@(NSDate.date.timeIntervalSince1970),@"automatic":@(self.automaticRecovery)});
        if (i>0) {
            auto previous=str(list[i-1]);
            fs::remove(dir/(previous+".vxcheck"));
            fs::remove(dir/(previous+".last.vxlive"));
        }
        NSString *title=leg=="Repeat"?@"A/A repeat":leg=="Binding"?@"Local shader control":ns(leg);
        // Each copy is made under the ordinary running record. If interrupted,
        // resume verifies the committed prefix and can retrace the unfinished
        // leg. Clones share storage on APFS but never share writable inodes.
        if (reuse && leg!="B" && !trial.stopRequested() && !fs::exists(pauseFile)) {
            progress([NSString stringWithFormat:@"%lu / %lu    Verifying saved %@…",i+1,list.count,title],i>0);
            for (auto ext:{".png",".npy",".exr"}) {
                auto name=leg+ext;
                auto destination=dir/name;
                if (copyfile((_controls/name).c_str(),destination.c_str(),nullptr,
                             COPYFILE_DATA|COPYFILE_CLONE|COPYFILE_EXCL|COPYFILE_NOFOLLOW)!=0)
                    throw std::system_error(errno,std::generic_category(),"Cannot copy "+name);
                checkOutputPath(destination);
                syncRecoveryFile(destination);
                auto hash=digest(destination);
                if (![hash isEqual:_controlFiles[ns(name)]])
                    throw std::runtime_error("Saved control changed during reuse. Check "+name);
                files[ns(name)]=hash;
            }
            if (leg!="A") checkPair(trial,leg,true);
            times[list[i]]=@0;
            controlsFrom=ns(_controls.filename().string());
            continue;
        }
        progress([NSString stringWithFormat:@"%lu / %lu    %@ %@…",i+1,list.count,
                  continuing?@"Resuming":@"Rendering",title],i>0);
        int fd=::open((dir/(leg+".log")).c_str(),O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0600);
        if (fd<0) throw std::runtime_error("Cannot open render log.");
        auto handle=[[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES];
        NSTask *task=[NSTask new];
        task.executableURL=[NSURL fileURLWithPath:ns((root()/"build/vxR").string())];
        task.currentDirectoryURL=[NSURL fileURLWithPath:ns(root().string())];
        bindLiveRenderer(task,[[NSFileHandle alloc] initWithFileDescriptor:running.fd closeOnDealloc:NO]);
        task.arguments=previewArguments(dir/(leg=="Repeat"?"A.vx":leg+".vx"),trial.png(leg.c_str()),
                                        trial.uhd(),nil,ns(checkpoint.string()));
        task.standardOutput=handle; task.standardError=handle;
        const auto start=NSProcessInfo.processInfo.systemUptime;
        dispatch_semaphore_t ended=dispatch_semaphore_create(0);
        task.terminationHandler=^(NSTask *){ dispatch_semaphore_signal(ended); };
        @synchronized(self) {
            // Stop during verification must go through the same cleanup as
            // Stop during rendering, even when no child was launched.
            if (!_cancelled && !trial.stopRequested() && !_pausing && !fs::exists(pauseFile)) {
                if (continuing && fs::exists(live)) fs::rename(live,dir/(leg+".last.vxlive"));
                NSError *error=nil;
                if (![task launchAndReturnError:&error]) throw std::runtime_error(str(error.localizedDescription));
                _task=task;
            }
        }
        while (_task && dispatch_semaphore_wait(ended,dispatch_time(DISPATCH_TIME_NOW,250*NSEC_PER_MSEC))) {
            if (trial.stopRequested() || fs::exists(pauseFile)) {
                if (trial.stopRequested()) [self cancel];
                else [self pause];
                dispatch_semaphore_wait(ended,DISPATCH_TIME_FOREVER);
                break;
            }
        }
        [handle closeFile];
        const auto elapsed=prior+NSProcessInfo.processInfo.systemUptime-start;
        bool parked;
        @synchronized(self) {
            _task=nil;
            if (_cancelled || trial.stopRequested()) {
                fs::remove(dir/"paused.json");
                fs::remove(checkpoint);
                throw std::runtime_error("Trial stopped.");
            }
            parked=_pausing || fs::exists(pauseFile);
        }
        if (parked || task.terminationStatus!=0) {
            // The child has exited and cannot append while the checkpoint is sealed.
            // A failed export can also leave a longer checkpoint. Keep it
            // retryable, subject to the same full validation on next launch.
            if (fs::exists(checkpoint)) syncRecoveryFile(checkpoint);
            writeJSON(dir/"paused.json",@{@"format":@"vxRStudio.Pause.1",@"recipe":recipe,
                @"stage":list[i],@"elapsed":@(elapsed),@"processSeconds":times,
                @"files":files,@"checkpoint":checkpointHash(checkpoint),@"controlsFrom":controlsFrom});
            fs::remove(pauseFile);
            if (!parked) throw std::runtime_error("Render failed. See "+leg+".log before retrying.");
            return;
        }
        times[list[i]]=@(elapsed);
        if (leg=="B") {
            auto pair=checkPair(trial,leg,false);
            // Use the latest markers, including those placed while A was visible.
            auto points=checkedMarks(readJSON(dir/"marks.json")[@"points"],trial);
            writeJSON(dir/"marks.json",measurements(pair,points));
        }
        else if (leg!="A") checkPair(trial,leg,true);
        for (const auto ext:{".png",".npy",".exr"}) {
            auto name=leg+ext;
            checkOutputPath(dir/name);
            syncRecoveryFile(dir/name);
            files[ns(name)]=digest(dir/name);
        }
    }
    trial.verifyInputs();
    if (![files isEqual:outputs(trial)] || ![recipe isEqual:digest(dir/"trial.json")])
        throw std::runtime_error("An earlier result or the trial recipe changed during rendering.");
    trial.verifySnapshots();
    @synchronized(self) {
        if (_cancelled || trial.stopRequested()) throw std::runtime_error("Trial stopped.");
        writeJSON(dir/"results.json",@{@"files":files,@"processSeconds":times,@"controlsFrom":controlsFrom});
        _directory.clear();
        fs::remove(dir/"paused.json");
        fs::remove(dir/"B.vxcheck");
        fs::remove(dir/"B.last.vxlive");
    }
}
@end
