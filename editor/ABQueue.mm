#import "ABQueue.h"
#import "Recovery.h"
#include "../source/RenderWrangler.h"
#include <cmath>
#include <thread>

using namespace studio;
namespace fs=std::filesystem;
namespace {
fs::path base() { return root()/"images/editor"; }
fs::path manifest() { return base()/"wrangler.json"; }
struct Lease {
    int fd;
    Lease() {
        if (fs::create_directories(base())) syncRecoveryFile(base().parent_path());
        fd=::open((base()/"wrangler.lock").c_str(),O_RDWR|O_CREAT|O_EXLOCK|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW,0600);
        if (fd<0) throw std::runtime_error("Cannot lock Render Wrangler. Check for another running copy.");
    }
    Lease(const Lease &)=delete;
    ~Lease() { ::close(fd); }
};
// The runner lease above excludes other consumers for the entire run.
// This second lock covers only a read-modify-publish of the manifest.
// Never hold it while pinning assets, checking images or running a child.
struct Edit {
    int fd;
    Edit() {
        if (fs::create_directories(base())) syncRecoveryFile(base().parent_path());
        do {
            fd=::open((base()/"wrangler.edit.lock").c_str(),O_RDWR|O_CREAT|O_EXLOCK|O_CLOEXEC|O_NOFOLLOW,0600);
        } while (fd<0 && errno==EINTR);
        if (fd<0) throw std::runtime_error("Cannot lock the Render Wrangler list.");
    }
    Edit(const Edit &)=delete;
    ~Edit() { ::close(fd); }
};
NSDictionary *state(NSArray *jobs,NSUInteger completed,NSString *status,NSString *message=@"",NSString *seal=@"") {
    return @{@"format":@"vxRStudio.Wrangler.1",@"jobs":[jobs copy],@"completed":@(completed),
             @"state":status,@"message":message,@"resumeSeal":seal};
}
// The active trial can still be sealed while an explicit Resume rechecks
// earlier jobs. Only authorize that exact pause record across a second crash.
NSString *pauseSeal(const fs::path &dir) {
    auto path=dir/"paused.json";
    if (!fs::is_regular_file(fs::symlink_status(path)) || fs::file_size(path)>65536) return @"";
    auto data=[NSData dataWithContentsOfFile:ns(path.string())];
    return [data base64EncodedStringWithOptions:0] ?: @"";
}
void writeRecord(const fs::path &file,NSDictionary *record) {
    NSError *error=nil;
    NSData *json=[NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingSortedKeys error:&error];
    if (!json) throw std::runtime_error(str(error.localizedDescription));
    if (json.length>4*1024*1024) throw std::runtime_error("Queue metadata is too large.");
    publishRecovery(file,json);
}
NSDictionary *readRecord(const fs::path &file) {
    if (!fs::is_regular_file(fs::symlink_status(file)) || fs::file_size(file)>4*1024*1024)
        throw std::runtime_error("Unexpected Render Wrangler metadata file.");
    auto bytes=[NSData dataWithContentsOfFile:ns(file.string())];
    id doc=bytes?[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil]:nil;
    if (![doc isKindOfClass:NSDictionary.class])
        throw std::runtime_error("Cannot read Render Wrangler metadata.");
    return doc;
}
void save(NSDictionary *record,NSDictionary *previous,NSString *newSweep=nil) {
    NSMutableDictionary *updated=[record mutableCopy];
    NSArray *published=previous[@"sweeps"] ?: @[];
    if (newSweep) published=[published arrayByAddingObject:newSweep];
    if (published.count) updated[@"sweeps"]=published;
    writeRecord(manifest(),updated);
}
void requireIdle(NSDictionary *record) {
    if ([record[@"state"] isEqual:@"running"])
        throw std::runtime_error("Resume the interrupted queue before changing its jobs.");
}
bool isUUID(NSString *value) {
    return [value isKindOfClass:NSString.class] && [[[NSUUID alloc] initWithUUIDString:value].UUIDString isEqual:value];
}
void validateJobs(NSArray *jobs,NSSet *published) {
    auto invalid=[] { throw std::runtime_error("Invalid Render Wrangler job metadata."); };
    auto ids=[NSMutableSet set];
    for (NSDictionary *j in jobs) {
        if (![j isKindOfClass:NSDictionary.class]) invalid();
        for (NSString *key in @[@"id",@"digest",@"scene",@"shader"])
            if (![j[key] isKindOfClass:NSString.class]) invalid();
        for (NSString *key in @[@"baseline",@"roughness",@"local",@"uhd"])
            if (![j[key] isKindOfClass:NSNumber.class]) invalid();
        if (!isUUID(j[@"id"]) || [ids containsObject:j[@"id"]] || [j[@"digest"] length]!=44) invalid();
        [ids addObject:j[@"id"]];
        if (j[@"sweep"] || j[@"step"] || j[@"steps"]) {
            NSNumber *index=j[@"step"], *count=j[@"steps"];
            if (!isUUID(j[@"sweep"]) || ![published containsObject:j[@"sweep"]] ||
                ![index isKindOfClass:NSNumber.class] || ![count isKindOfClass:NSNumber.class] ||
                index.doubleValue!=index.unsignedIntegerValue || count.doubleValue!=count.unsignedIntegerValue ||
                count.unsignedIntegerValue<2 || count.unsignedIntegerValue>15 ||
                index.unsignedIntegerValue>=count.unsignedIntegerValue) invalid();
        }
    }
}
void validate(NSDictionary *record) {
    auto invalid=[] { throw std::runtime_error("Invalid wrangler.json. Restore the queue file to continue."); };
    if (![record[@"format"] isEqual:@"vxRStudio.Wrangler.1"] ||
        ![record[@"completed"] isKindOfClass:NSNumber.class] || ![record[@"jobs"] isKindOfClass:NSArray.class] ||
        ![record[@"message"] isKindOfClass:NSString.class] ||
        (record[@"resumeSeal"] && ![record[@"resumeSeal"] isKindOfClass:NSString.class]) ||
        ![@[@"ready",@"running",@"paused",@"finished",@"failed"] containsObject:record[@"state"]]) invalid();
    NSArray *jobs=record[@"jobs"];
    NSNumber *completed=record[@"completed"];
    if (completed.doubleValue!=completed.unsignedIntegerValue || completed.unsignedIntegerValue>jobs.count ||
        ([record[@"state"] isEqual:@"finished"]!=(jobs.count>0 && jobs.count==completed.unsignedIntegerValue)) ||
        (!jobs.count && ![record[@"state"] isEqual:@"ready"])) invalid();
    NSArray *sweeps=record[@"sweeps"] ?: @[];
    if (![sweeps isKindOfClass:NSArray.class]) invalid();
    auto published=[NSMutableSet set];
    for (NSString *identifier in sweeps) {
        if (!isUUID(identifier) || [published containsObject:identifier]) invalid();
        [published addObject:identifier];
    }
    validateJobs(jobs,published);
}
ABTrial openJob(NSDictionary *job) {
    auto t=ABTrial::openQueued([ABQueue directory:job]/"trial.json",str(job[@"digest"]));
    if (t.uhd()!=[job[@"uhd"] boolValue] || t.local!=[job[@"local"] boolValue] ||
        ![job[@"scene"] isEqual:ns(t.source.stem().string())] ||
        ![job[@"shader"] isEqual:ns(t.scene.nodes().at(t.material.shader).name)] ||
        t.roughness!=[job[@"roughness"] doubleValue] || t.material.roughness!=[job[@"baseline"] doubleValue])
        throw std::runtime_error("The queued settings differ from the saved trial.");
    return t;
}

NSDictionary *pin(ABTrial &trial) {
    auto digest=trial.prepareQueued();
    return @{@"id":ns(trial.directory.filename().string()),@"digest":ns(digest),
        @"scene":ns(trial.source.stem().string()),@"shader":ns(trial.scene.nodes().at(trial.material.shader).name),
        @"baseline":@(trial.material.roughness),@"roughness":@(trial.roughness),@"local":@(trial.local),@"uhd":@(trial.uhd())};
}

void append(NSArray *pins,NSString *identifier=nil) {
    Edit lock;
    auto old=[ABQueue snapshot];
    if (identifier) {
        // Flush the immutable sheet first. Only the atomic queue update below
        // makes this ID visible, including to latestSweep after a crash.
        auto dir=base()/"sweeps";
        if (fs::create_directories(dir)) syncRecoveryFile(base());
        writeRecord(dir/(str(identifier)+".json"),@{@"format":@"vxRStudio.Sweep.1",@"jobs":pins});
    }
    auto jobs=[old[@"jobs"] arrayByAddingObjectsFromArray:pins];
    NSString *status=[old[@"state"] isEqual:@"finished"]?@"ready":old[@"state"];
    save(state(jobs,[old[@"completed"] unsignedIntegerValue],status,old[@"message"],old[@"resumeSeal"] ?: @""),
         old,identifier);
}

std::vector<double> sweepValues(double from,double to,NSUInteger count) {
    if (!(from>=0 && from<to && to<=1) || count<2 || count>15)
        throw std::runtime_error("Choose 2 to 15 roughness values with 0 ≤ From < To ≤ 1.");
    // For common decimal endpoints interpolate integer numerators, then
    // round only once to binary64. At most 14 * 10^14, safely below 2^53.
    double scale=1;
    while (scale<=1e14 && (std::round(from*scale)/scale!=from || std::round(to*scale)/scale!=to))
        scale*=10;
    std::vector<double> values{from};
    for (NSUInteger i=1;i<count;++i) {
        double value=to;
        if (i<count-1) {
            if (scale<=1e14)
                value=((count-1-i)*std::round(from*scale)+i*std::round(to*scale))/((count-1)*scale);
            else value=from+(to-from)*i/(count-1);
        }
        if (value<=values.back())
            throw std::runtime_error("The roughness interval is too small for that many distinct values.");
        values.push_back(value);
    }
    return values;
}
}

@implementation ABQueue {
    ABRunner *_worker;
    dispatch_group_t _additions;
    NSArray *_jobs;
    NSUInteger _completed;
    BOOL _pausing,_stopping;
}
+ (fs::path)directory:(NSDictionary *)job { return base()/"ab"/str(job[@"id"]); }

+ (NSDictionary *)snapshot {
    auto file=manifest();
    if (!fs::exists(fs::symlink_status(file))) return state(@[],0,@"ready");
    auto doc=readRecord(file);
    validate(doc);
    return doc;
}

+ (NSString *)enqueue:(ABTrial)trial {
    auto job=pin(trial);
    append(@[job]);
    return job[@"id"];
}

+ (NSArray<NSDictionary *> *)enqueueSweep:(ABTrial)trial from:(double)from to:(double)to count:(NSUInteger)count {
    auto values=sweepValues(from,to,count);
    auto identifier=NSUUID.UUID.UUIDString;
    auto jobs=[NSMutableArray arrayWithCapacity:count];
    // Reuse the trial so prepareQueued checks every step against the first
    // pin's renderer and asset fingerprints, outside the queue edit lock.
    for (NSUInteger i=0;i<count;++i) {
        @autoreleasepool {
            trial.roughness=values[i];
            NSMutableDictionary *job=[pin(trial) mutableCopy];
            job[@"sweep"]=identifier;
            job[@"step"]=@(i);
            job[@"steps"]=@(count);
            [jobs addObject:[job copy]];
        }
    }
    append(jobs,identifier);
    return [jobs copy];
}

+ (NSArray<NSDictionary *> *)sweepJobs:(NSString *)identifier {
    if (!isUUID(identifier) || ![[self snapshot][@"sweeps"] containsObject:identifier])
        throw std::runtime_error("Unknown Render Wrangler sweep.");
    auto sheet=readRecord(base()/"sweeps"/(str(identifier)+".json"));
    NSArray *jobs=sheet[@"jobs"];
    auto invalid=[] { throw std::runtime_error("Invalid roughness sweep metadata."); };
    if (![sheet[@"format"] isEqual:@"vxRStudio.Sweep.1"] || ![jobs isKindOfClass:NSArray.class] ||
        jobs.count<2 || jobs.count>15) invalid();
    validateJobs(jobs,[NSSet setWithObject:identifier]);
    for (NSUInteger i=0;i<jobs.count;++i) {
        NSDictionary *job=jobs[i];
        if (![job[@"step"] isEqual:@(i)] || ![job[@"steps"] isEqual:@(jobs.count)] ||
            !(0<=[job[@"roughness"] doubleValue] && [job[@"roughness"] doubleValue]<=1) ||
            (i && [job[@"roughness"] doubleValue]<=[jobs[i-1][@"roughness"] doubleValue])) invalid();
        for (NSString *key in @[@"scene",@"shader",@"baseline",@"local",@"uhd"])
            if (![job[key] isEqual:jobs[0][key]]) invalid();
    }
    return jobs;
}

+ (NSArray<NSDictionary *> *)latestSweep {
    NSString *identifier=[[self snapshot][@"sweeps"] lastObject];
    return identifier?[self sweepJobs:identifier]:@[];
}

+ (ABTrial)openSweepJob:(NSDictionary *)job {
    if (![job[@"step"] isKindOfClass:NSNumber.class]) throw std::runtime_error("Invalid sweep step.");
    auto jobs=[self sweepJobs:job[@"sweep"]];
    auto step=[job[@"step"] unsignedIntegerValue];
    if (step>=jobs.count || ![job isEqual:jobs[step]]) throw std::runtime_error("The sweep record changed.");
    return openJob(job);
}

- (void)scheduleAddition:(dispatch_block_t)save {
    @synchronized(self) {
        if (!_additions) _additions=dispatch_group_create();
        dispatch_group_async(_additions,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),save);
    }
}

+ (NSUInteger)firstWaiting:(NSDictionary *)snapshot {
    NSUInteger cursor=[snapshot[@"completed"] unsignedIntegerValue];
    if (cursor==[snapshot[@"jobs"] count] || [snapshot[@"state"] isEqual:@"ready"]) return cursor;
    return cursor+1; // Running, parked or failed. Keep the recovery point in place.
}

+ (ABTrial)draftForJob:(NSDictionary *)job {
    if (![[self snapshot][@"jobs"] containsObject:job])
        throw std::runtime_error("This comparison is no longer in the queue.");
    auto draft=openJob(job);
    draft.detachOutputs();
    return draft;
}

+ (void)moveJob:(NSString *)identifier beforeJob:(NSString *)target {
    Edit lock;
    auto old=[self snapshot];
    NSArray *jobs=old[@"jobs"];
    NSArray *ids=[jobs valueForKey:@"id"];
    NSUInteger first=[self firstWaiting:old];
    NSUInteger from=[ids indexOfObject:identifier];
    NSUInteger to=target?[ids indexOfObject:target]:jobs.count;
    if (from==NSNotFound || to==NSNotFound || from<first || to<first)
        throw std::runtime_error("The queue advanced. Choose a waiting comparison.");
    if (to==from || to==from+1) return;
    NSMutableArray *order=[jobs mutableCopy];
    [order removeObjectAtIndex:from];
    [order insertObject:jobs[from] atIndex:to-(from<to)];
    NSMutableDictionary *updated=[old mutableCopy];
    updated[@"jobs"]=order;
    save(updated,old);
}

+ (void)removeJob:(NSString *)identifier {
    Lease lease;
    Edit lock;
    auto old=[self snapshot];
    requireIdle(old);
    NSMutableArray *jobs=[old[@"jobs"] mutableCopy];
    NSUInteger index=[[jobs valueForKey:@"id"] indexOfObject:identifier];
    if (index==NSNotFound) throw std::runtime_error("This entry is no longer in the queue.");
    auto completed=[old[@"completed"] unsignedIntegerValue];
    [jobs removeObjectAtIndex:index];
    bool reset=index==completed;
    if (index<completed) --completed;
    NSString *status=!jobs.count?@"ready":jobs.count==completed?@"finished":reset?@"ready":old[@"state"];
    save(state(jobs,completed,status,reset?@"":old[@"message"]),old);
}

+ (void)clearCompleted {
    Lease lease;
    Edit lock;
    auto old=[self snapshot];
    requireIdle(old);
    NSArray *jobs=old[@"jobs"];
    auto count=[old[@"completed"] unsignedIntegerValue];
    save(state([jobs subarrayWithRange:NSMakeRange(count,jobs.count-count)],0,
               count==jobs.count?@"ready":old[@"state"],old[@"message"]),old);
}

// Called under the owner's monitor. Always merge the latest waiting rows,
// including on pause and failure. The just-finished job and the verified
// prefix must still match the snapshot used to launch the child.
- (NSArray *)publish:(NSString *)status advance:(BOOL)advance message:(NSString *)message {
    Edit lock;
    auto latest=[ABQueue snapshot];
    NSArray *jobs=latest[@"jobs"];
    if ([latest[@"completed"] unsignedIntegerValue]!=_completed || jobs.count<_jobs.count ||
        ![[jobs subarrayWithRange:NSMakeRange(0,_completed+1)]
            isEqual:[_jobs subarrayWithRange:NSMakeRange(0,_completed+1)]])
        throw std::runtime_error("The active comparison or completed queue entries changed.");
    auto cursor=_completed+(advance?1:0);
    if (cursor==jobs.count) status=@"finished";
    save(state(jobs,cursor,status,message),latest);
    _completed=cursor;
    _jobs=cursor==jobs.count?nil:jobs;
    return jobs;
}

- (NSArray *)advance {
    // Registration and the final commit are serialized. A slow fingerprint
    // must not strand a new comparison in a fresh, unstarted queue. Wait
    // outside both locks so the save, pause and stop can still make progress.
    for (;;) {
        dispatch_group_t saves;
        @synchronized(self) {
            saves=_additions;
            if (_completed+1<_jobs.count || !saves || dispatch_group_wait(saves,DISPATCH_TIME_NOW)==0)
                return [self publish:[self halted]?@"paused":@"running" advance:YES message:@""];
        }
        dispatch_group_wait(saves,DISPATCH_TIME_FOREVER);
    }
}

// Persist intent even during previous-stage verification and between jobs.
- (void)pause {
    @synchronized(self) {
        if (_jobs) [self publish:@"paused" advance:NO message:@""];
        _pausing=YES;
        [_worker pause];
    }
}
- (BOOL)stopJob:(NSString *)identifier {
    @synchronized(self) {
        // The confirmation sheet may still be open when the worker advances.
        if (!_worker || _completed>=_jobs.count || ![_jobs[_completed][@"id"] isEqual:identifier]) return NO;
        [self publish:@"paused" advance:NO message:@""];
        _stopping=YES;
        [_worker cancel];
        return YES;
    }
}
- (BOOL)halted { @synchronized(self) { return _pausing || _stopping; } }

- (void)runAutomatic:(BOOL)automatic progress:(void (^)(NSUInteger,NSString *))progress {
    Lease lease;
    NSArray *jobs;
    NSUInteger completed;
    NSString *seal;
    @synchronized(self) {
        Edit lock;
        auto old=[ABQueue snapshot];
        jobs=old[@"jobs"];
        completed=[old[@"completed"] unsignedIntegerValue];
        if (completed==jobs.count || (automatic && ![old[@"state"] isEqual:@"running"])) return;
        seal=automatic?(old[@"resumeSeal"] ?: @""):pauseSeal([ABQueue directory:jobs[completed]]);
        save([self halted]?state(jobs,completed,@"paused"):state(jobs,completed,@"running",@"",seal),old);
        _completed=completed;
        _jobs=jobs;
    }
    vxr::RenderWrangler queue(jobs.count,completed);
    try {
        for (NSUInteger i=0;i<completed && ![self halted];++i) {
            @autoreleasepool {
                progress(completed,[NSString stringWithFormat:@"Verifying completed comparison %lu…",i+1]);
                openJob(jobs[i]).verifyResults();
            }
        }
        queue.run([&](NSUInteger i) -> bool {
            @autoreleasepool {
                if ([self halted]) return false;
                auto trial=openJob(jobs[i]);
                auto dir=trial.directory;
                // A surviving child owns the trial lease through final export.
                if (recoveryBusy(dir/"runner.lock")) {
                    progress(i,@"Waiting for the previous renderer…");
                    while (recoveryBusy(dir/"runner.lock") && ![self halted])
                        std::this_thread::sleep_for(std::chrono::milliseconds(200));
                }
                if ([self halted]) return false;
                if (fs::exists(dir/"results.json")) {
                    // Crash between publishing the trial and advancing the queue.
                    progress(i,@"Checking saved outputs…");
                    trial.verifyResults();
                } else {
                    if (trial.stopRequested()) throw std::runtime_error("Stopped comparison. Remove its row to continue.");
                    if (automatic) {
                        if (fs::exists(dir/"pause.request")) return false;
                        if (trial.paused() && !trial.interrupted() &&
                            !(i==completed && seal.length && [pauseSeal(dir) isEqual:seal])) return false;
                    }
                    if (!automatic && !trial.paused()) fs::remove(dir/"pause.request");
                    ABRunner *runner=[ABRunner new];
                    if (jobs[i][@"sweep"] && !trial.paused()) {
                        for (NSUInteger k=i;k>0;--k) {
                            NSDictionary *candidate=jobs[k-1];
                            if ([candidate[@"scene"] isEqual:jobs[i][@"scene"]] &&
                                [candidate[@"uhd"] isEqual:jobs[i][@"uhd"]] &&
                                [candidate[@"local"] isEqual:jobs[i][@"local"]] &&
                                [runner useControlsFrom:openJob(candidate) forTrial:trial]) break;
                        }
                    }
                    @synchronized(self) {
                        if ([self halted]) return false;
                        _worker=runner;
                    }
                    auto update=^(NSString *label,BOOL) { progress(i,label); };
                    if (trial.paused()) [runner resume:trial progress:update];
                    else [runner startPrepared:trial progress:update];
                    @synchronized(self) { _worker=nil; }
                    if (trial.paused()) return false;
                    if (!fs::exists(dir/"results.json")) throw std::runtime_error("Trial did not publish results.");
                }
                jobs=[self advance];
                queue.extendTo(jobs.count);
                return true;
            }
        });
        @synchronized(self) {
            if (!queue.finished()) [self publish:@"paused" advance:NO message:@""];
            _jobs=nil;
        }
    } catch (const std::exception &e) {
        @synchronized(self) {
            _worker=nil;
            if (_stopping) {
                [self publish:@"paused" advance:NO message:@"Stopped. Remove this comparison to continue."];
                _jobs=nil;
                return;
            }
            [self publish:@"failed" advance:NO message:ns(e.what())];
            _jobs=nil;
        }
        throw;
    }
}
@end
