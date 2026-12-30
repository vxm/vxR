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

+ (void)enqueue:(ABTrial)trial {
    Lease lease;
    auto old=[self snapshot];
    requireIdle(old);
    NSMutableArray *jobs=[old[@"jobs"] mutableCopy];
    auto digest=trial.prepareQueued();
    [jobs addObject:@{@"id":ns(trial.directory.filename().string()),@"digest":ns(digest),
        @"scene":ns(trial.source.stem().string()),@"shader":ns(trial.scene.nodes().at(trial.material.shader).name),
        @"baseline":@(trial.material.roughness),@"roughness":@(trial.roughness),@"local":@(trial.local),@"uhd":@(trial.uhd())}];
    NSString *status=[old[@"state"] isEqual:@"finished"]?@"ready":old[@"state"];
    save(state(jobs,[old[@"completed"] unsignedIntegerValue],status,old[@"message"]));
}

+ (void)removeJob:(NSString *)identifier {
    Lease lease;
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
    auto old=[self snapshot];
    requireIdle(old);
    NSArray *jobs=old[@"jobs"];
    auto count=[old[@"completed"] unsignedIntegerValue];
    save(state([jobs subarrayWithRange:NSMakeRange(count,jobs.count-count)],0,
               count==jobs.count?@"ready":old[@"state"],old[@"message"]));
}

// Persist intent even during previous-stage verification and between jobs.
- (void)pause {
    @synchronized(self) {
        if (_jobs) save(state(_jobs,_completed,@"paused"));
        _pausing=YES;
        [_worker pause];
    }
}
- (BOOL)stopJob:(NSString *)identifier {
    @synchronized(self) {
        // The confirmation sheet may still be open when the worker advances.
        if (!_worker || _completed>=_jobs.count || ![_jobs[_completed][@"id"] isEqual:identifier]) return NO;
        save(state(_jobs,_completed,@"paused"));
        _stopping=YES;
        [_worker cancel];
        return YES;
    }
}
- (BOOL)halted { @synchronized(self) { return _pausing || _stopping; } }

- (void)runAutomatic:(BOOL)automatic progress:(void (^)(NSUInteger,NSString *))progress {
    Lease lease;
    auto old=[ABQueue snapshot];
    NSArray *jobs=old[@"jobs"];
    auto completed=[old[@"completed"] unsignedIntegerValue];
    if (completed==jobs.count || (automatic && ![old[@"state"] isEqual:@"running"])) return;
    vxr::RenderWrangler queue(jobs.count,completed);
    @synchronized(self) {
        _completed=completed;
        _jobs=jobs;
    }
    try {
        auto firstDir=[ABQueue directory:jobs[completed]];
        NSString *seal=automatic?(old[@"resumeSeal"] ?: @""):pauseSeal(firstDir);
        @synchronized(self) {
            save([self halted]?state(jobs,completed,@"paused"):state(jobs,completed,@"running",@"",seal));
        }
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
                @synchronized(self) {
                    auto next=i+1;
                    save(state(jobs,next,next==jobs.count?@"finished":[self halted]?@"paused":@"running"));
                    _completed=next;
                    if (next==jobs.count) _jobs=nil;
                }
                return true;
            }
        });
        @synchronized(self) {
            if (!queue.finished()) save(state(jobs,queue.completed(),@"paused"));
            _jobs=nil;
        }
    } catch (const std::exception &e) {
        @synchronized(self) {
            _worker=nil;
            _jobs=nil;
            if (_stopping) {
                save(state(jobs,_completed,@"paused",@"Stopped. Remove this comparison to continue."));
                return;
            }
            save(state(jobs,_completed,@"failed",ns(e.what())));
        }
        throw;
    }
}
@end
