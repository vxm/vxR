#import "ABQueue.h"
#import "Recovery.h"
#include "../source/RenderWrangler.h"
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
void save(NSDictionary *record) {
    NSError *error=nil;
    NSData *json=[NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingSortedKeys error:&error];
    if (!json) throw std::runtime_error(str(error.localizedDescription));
    if (json.length>4*1024*1024) throw std::runtime_error("Queue metadata is too large.");
    publishRecovery(manifest(),json);
}
void requireIdle(NSDictionary *record) {
    if ([record[@"state"] isEqual:@"running"])
        throw std::runtime_error("Resume the interrupted queue before changing its jobs.");
}
void validate(NSDictionary *record) {
    auto invalid=[] { throw std::runtime_error("Invalid wrangler.json. Restore the queue file to continue."); };
    if (![record isKindOfClass:NSDictionary.class] || ![record[@"format"] isEqual:@"vxRStudio.Wrangler.1"] ||
        ![record[@"completed"] isKindOfClass:NSNumber.class] || ![record[@"jobs"] isKindOfClass:NSArray.class] ||
        ![record[@"message"] isKindOfClass:NSString.class] ||
        (record[@"resumeSeal"] && ![record[@"resumeSeal"] isKindOfClass:NSString.class]) ||
        ![@[@"ready",@"running",@"paused",@"finished",@"failed"] containsObject:record[@"state"]]) invalid();
    NSArray *jobs=record[@"jobs"];
    NSNumber *completed=record[@"completed"];
    if (completed.doubleValue!=completed.unsignedIntegerValue || completed.unsignedIntegerValue>jobs.count ||
        ([record[@"state"] isEqual:@"finished"]!=(jobs.count>0 && jobs.count==completed.unsignedIntegerValue)) ||
        (!jobs.count && ![record[@"state"] isEqual:@"ready"])) invalid();
    auto ids=[NSMutableSet set];
    for (NSDictionary *j in jobs) {
        if (![j isKindOfClass:NSDictionary.class]) invalid();
        for (NSString *key in @[@"id",@"digest",@"scene",@"shader"])
            if (![j[key] isKindOfClass:NSString.class]) invalid();
        for (NSString *key in @[@"baseline",@"roughness",@"local",@"uhd"])
            if (![j[key] isKindOfClass:NSNumber.class]) invalid();
        if (![[[NSUUID alloc] initWithUUIDString:j[@"id"]].UUIDString isEqual:j[@"id"]] ||
            [ids containsObject:j[@"id"]] || [j[@"digest"] length]!=44) invalid();
        [ids addObject:j[@"id"]];
    }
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
    auto type=fs::symlink_status(file);
    if (!fs::exists(type)) return state(@[],0,@"ready");
    if (!fs::is_regular_file(type) || fs::file_size(file)>4*1024*1024)
        throw std::runtime_error("Unexpected Render Wrangler queue file.");
    auto bytes=[NSData dataWithContentsOfFile:ns(file.string())];
    id doc=bytes?[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil]:nil;
    validate(doc);
    return doc;
}

+ (NSString *)enqueue:(ABTrial)trial {
    auto digest=trial.prepareQueued();
    auto identifier=ns(trial.directory.filename().string());
    Edit lock;
    auto old=[self snapshot];
    NSMutableArray *jobs=[old[@"jobs"] mutableCopy];
    [jobs addObject:@{@"id":identifier,@"digest":ns(digest),
        @"scene":ns(trial.source.stem().string()),@"shader":ns(trial.scene.nodes().at(trial.material.shader).name),
        @"baseline":@(trial.material.roughness),@"roughness":@(trial.roughness),@"local":@(trial.local),@"uhd":@(trial.uhd())}];
    NSString *status=[old[@"state"] isEqual:@"finished"]?@"ready":old[@"state"];
    save(state(jobs,[old[@"completed"] unsignedIntegerValue],status,old[@"message"],old[@"resumeSeal"] ?: @""));
    return identifier;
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
    save(updated);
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
    save(state(jobs,completed,status,reset?@"":old[@"message"]));
}

+ (void)clearCompleted {
    Lease lease;
    Edit lock;
    auto old=[self snapshot];
    requireIdle(old);
    NSArray *jobs=old[@"jobs"];
    auto count=[old[@"completed"] unsignedIntegerValue];
    save(state([jobs subarrayWithRange:NSMakeRange(count,jobs.count-count)],0,
               count==jobs.count?@"ready":old[@"state"],old[@"message"]));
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
    save(state(jobs,cursor,status,message));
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
        save([self halted]?state(jobs,completed,@"paused"):state(jobs,completed,@"running",@"",seal));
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
