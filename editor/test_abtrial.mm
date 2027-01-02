#import "ABTrial.h"
#include "SceneFile.h"
#import <CommonCrypto/CommonDigest.h>
#include <chrono>
#include <cstdlib>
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

NSMutableDictionary *readRecord(const fs::path &path) {
    auto data=[NSData dataWithContentsOfFile:ns(path.string())];
    check(data!=nil, "Missing JSON fixture");
    id obj=[NSJSONSerialization JSONObjectWithData:data options:NSJSONReadingMutableContainers error:nil];
    check([obj isKindOfClass:NSMutableDictionary.class], "Malformed JSON fixture");
    return obj;
}

void saveRecord(const fs::path &path, NSDictionary *record) {
    auto json=[NSJSONSerialization dataWithJSONObject:record options:0 error:nil];
    check([json writeToFile:ns(path.string()) atomically:YES], "Cannot write JSON fixture");
}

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
    saveRecord(t.directory/"results.json", @{@"files":files});
}

void pauseRecovery(const ABTrial &preview) {
    auto job=preview;
    job.directory.clear();
    ABTrial *watch=&job;
    // Pause from a second viewer before launching the dummy renderer.
    [[ABRunner new] run:job progress:^(NSString *,BOOL) {
        if (watch->directory.empty()) return;
        auto attached=ABTrial::open(watch->directory/"trial.json");
        attached.requestPause();
    }];
    auto dir=job.directory;
    auto marker=dir/"paused.json";
    auto paused=ABTrial::open(dir/"trial.json");
    check(paused.paused() && !paused.interrupted() && !paused.progress().active && !paused.stopRequested(),
          "Explicit pause was lost or marked for automatic recovery");
    paused.verifyPause();
    reject([&]{ paused.verifyResults(); },"Paused run was published");
    auto raw=readFile(marker);
    auto asset=readFile("material.png");
    writeFile("material.png","edited");
    reject([&]{ paused.verifyPause(); },"Resume accepted a changed asset");
    writeFile("material.png",asset);
    writeFile(dir/"A.vxcheck","unexpected");
    reject([&]{ paused.verifyPause(); },"Resume accepted an unexpected checkpoint");
    fs::remove(dir/"A.vxcheck");
    check(raw==readFile(marker),"Checking inputs modified the pause record");

    // Supply one verified stage, as if pausing during Repeat. The runner must
    // skip A, preserve its exact time and never write to its log or output.
    results(paused);
    NSDictionary *files=readRecord(dir/"results.json")[@"files"];
    fs::remove(dir/"results.json");
    auto record=readRecord(marker);
    record[@"stage"]=@"Repeat";
    record[@"processSeconds"]=@{@"A":@4.25};
    record[@"elapsed"]=@2;
    record[@"files"]=@{@"A.npy":files[@"A.npy"],@"A.exr":files[@"A.exr"],@"A.png":files[@"A.png"]};
    saveRecord(marker,record);
    paused.verifyPause();
    auto a=readFile(dir/"A.png");
    writeFile(dir/"A.png","replaced");
    reject([&]{ paused.verifyPause(); },"Resume accepted a replaced completed stage");
    writeFile(dir/"A.png",a);
    auto worker=[ABRunner new];
    __block int called=0;
    [worker resume:paused progress:^(NSString *status,BOOL ready) {
        if (![status containsString:@"Resuming"]) return;
        if (ready && [status containsString:@"2 / 4"]) ++called;
        [worker pause];
    }];
    auto again=readRecord(marker);
    check(called==1 && paused.paused() && [again[@"stage"] isEqual:@"Repeat"] &&
          [again[@"processSeconds"][@"A"] doubleValue]==4.25 && [again[@"elapsed"] doubleValue]>=2,
          "Reopening lost the stage or process time");
    paused.verifyPause();
    // An attached viewer can send a second Pause while the owner checks
    // completed stages. It must still be honored before starting the child.
    writeFile(dir/"pause.request","");
    [[ABRunner new] resume:paused progress:^(NSString *,BOOL) {}];
    check(!fs::exists(dir/"pause.request"),"Second pause request not consumed");
    paused.verifyPause();
    auto stopped=[ABRunner new];
    reject([&] {
        [stopped resume:paused progress:^(NSString *,BOOL) {
            [stopped cancel];
            check(fs::exists(dir/"stop.request"),"Stop during verification existed only in memory");
        }];
    },"Stop during resume did not interrupt the run");
    check(!paused.paused() && !fs::exists(marker) && readFile(dir/"A.png")==a,
          "Stop during verification lost A or left a resumable run");
}

void crashRecovery(const ABTrial &preview) {
    // Unwind the owner after publishing the stage but before launching vxR.
    // This releases the run lock without writing a pause or a stop request.
    struct Crash {};
    auto trial=preview;
    trial.directory.clear();
    auto watch=&trial;
    auto owner=[ABRunner new];
    owner.automaticRecovery=YES;
    try {
        [owner run:trial progress:^(NSString *,BOOL) {
            if (watch->directory.empty()) return;
            check(watch->progress().active,"Published an unlocked running trial");
            throw Crash{};
        }];
        check(false,"Did not reach stage publication");
    } catch (const Crash &) {}
    const auto dir=trial.directory, marker=dir/"paused.json", checkpoint=dir/"A.vxcheck";
    auto recovered=ABTrial::open(dir/"trial.json");
    check(recovered.interrupted() && !recovered.progress().active && !fs::exists(checkpoint),
          "Lost a trial interrupted before its first pixel");
    recovered.verifyPause();
    for (auto file:{"pause.request","stop.request","results.json"}) {
        writeFile(dir/file,"");
        check(!recovered.interrupted(),"Automatic recovery ignored a user action or completed result");
        fs::remove(dir/file);
    }
    auto state=readRecord(marker);
    check([state[@"automatic"] isEqual:@YES],"Lost Studio automatic recovery preference");
    for (NSDictionary *bad in @[@{@"format":@"unknown"},@{@"started":@0},@{@"elapsed":@(-1)},
                               @{@"stage":@"B"},@{@"recipe":@"stale"}]) {
        NSMutableDictionary *changed=[state mutableCopy];
        [changed addEntriesFromDictionary:bad];
        saveRecord(marker,changed);
        if (bad[@"format"]) check(!recovered.interrupted(),"Unknown marker auto-recovered");
        reject([&]{ recovered.verifyPause(); },"Accepted malformed recovery metadata");
    }
    saveRecord(marker,state);
    fs::create_symlink(dir/"A.vx",checkpoint);
    reject([&]{ recovered.verifyPause(); },"Accepted a symlinked journal");
    fs::remove(checkpoint);

    // Model a crash during B after all three controls were committed. vxR
    // validates the growing journal itself. Studio verifies the earlier files.
    auto controls=[&](const std::string &badControl) {
        results(recovered,badControl);
        NSMutableDictionary *files=readRecord(dir/"results.json")[@"files"];
        fs::remove(dir/"results.json");
        for (auto ext:{".npy",".exr",".png"}) {
            auto name=std::string("B")+ext;
            [files removeObjectForKey:ns(name)];
            fs::remove(dir/name);
        }
        state[@"stage"]=@"B";
        state[@"processSeconds"]=@{@"A":@1,@"Repeat":@2,@"Binding":@3};
        state[@"files"]=files;
        state[@"elapsed"]=@4;
        saveRecord(marker,state);
    };
    controls("Repeat");
    reject([&]{ recovered.verifyPause(); },"Accepted a changed repeat with consistent hashes");
    controls("");
    const auto partial=dir/"B.vxcheck";
    writeFile(partial,"growing");
    recovered.verifyPause();
    writeFile(partial,"growing checkpoint");
    // Model 12 seconds of work followed by an hour offline.
    auto stopped=NSDate.date.timeIntervalSince1970-3600;
    state[@"started"]=@(stopped-12);
    saveRecord(marker,state);
    check([NSFileManager.defaultManager setAttributes:@{NSFileModificationDate:
              [NSDate dateWithTimeIntervalSince1970:stopped]} ofItemAtPath:ns(partial.string()) error:nil],
          "Cannot set checkpoint modification time");
    writeFile(dir/"Binding.vxcheck","retire after commit");
    writeFile(dir/"pause.request",""); // Interrupted between the click and sealing the checkpoint.
    auto worker=[ABRunner new];
    __block bool resumed=false;
    [worker resume:recovered progress:^(NSString *status,BOOL ready) {
        check(!fs::exists(dir/"pause.request"),"Manual resume kept a stale pause request");
        if (!ready) return;
        resumed=[status containsString:@"4 / 4"] && [status containsString:@"Resuming B"];
        [worker pause];
    }];
    auto saved=readRecord(marker);
    check(resumed && recovered.paused() && !recovered.interrupted() &&
          [saved[@"processSeconds"] isEqual:state[@"processSeconds"]] &&
          [saved[@"elapsed"] doubleValue]>15 && [saved[@"elapsed"] doubleValue]<20 &&
          !fs::exists(dir/"Binding.vxcheck") && !fs::exists(dir/"A.log") && readFile(partial)=="growing checkpoint",
          "Recovery did not skip the completed controls or preserve the active stage");
    recovered.verifyPause();
    writeFile(partial,"replaced");
    reject([&]{ recovered.verifyPause(); },"Explicit pause failed to seal the recovered journal");
}

void queuedLaunch(const ABTrial &preview) {
    auto job=preview;
    job.setUHD(true);
    job.roughness=.18;
    const auto fingerprint=job.prepareQueued();
    const auto dir=job.directory, recipe=dir/"trial.json";
    check(dir!=preview.directory && !job.paused() && !fs::exists(dir/"runner.lock") &&
          !fs::exists(dir/"paused.json"),"Enqueue started a trial or reused an existing folder");
    auto queued=ABTrial::openQueued(recipe,fingerprint);
    check(queued.uhd() && queued.roughness==.18 && [queued.marks isEqual:job.marks] &&
          [queued.prediction isEqual:job.prediction] && queued.material.targets==job.material.targets,
          "Queued comparison lost settings or markers");
    reject([&]{ ABTrial::openQueued(recipe,"other"); },"Accepted the wrong queued recipe");
    auto original=readFile(recipe);
    writeFile(recipe,original+"\n");
    auto start=[&] {
        auto runner=[ABRunner new];
        [runner startPrepared:queued progress:^(NSString *,BOOL) { [runner pause]; }];
    };
    reject(start,"Queued recipe changed between opening and launch");
    writeFile(recipe,original);
    for (auto path:{fs::path("material.png"),fs::path("build/vxR"),dir/"B.vx"}) {
        auto saved=readFile(path);
        writeFile(path,"changed");
        // Do not request Pause until the runner has verified the inputs.
        auto runner=[ABRunner new];
        reject([&]{
            [runner startPrepared:queued progress:^(NSString *status,BOOL) {
                if ([status containsString:@"Rendering"]) [runner pause];
            }];
        },"Queued comparison accepted changed inputs");
        writeFile(path,saved);
    }
    for (auto file:{"A.vxcheck","Repeat.log","B.npy","results.json","stop.request"}) {
        writeFile(dir/file,"previous");
        reject(start,"Prepared launch overwrote an existing run");
        check(readFile(dir/file)=="previous" && !fs::exists(dir/"paused.json"),"Modified previous work");
        fs::remove(dir/file);
    }
    // Simulate a crash between locking the queued trial and publishing A.
    struct Crash {};
    try {
        [[ABRunner new] startPrepared:queued progress:^(NSString *,BOOL) {
            check(queued.progress().active,"Prepared runner did not acquire the trial lock");
            reject(start,"Concurrent prepared runner acquired the same trial");
            throw Crash{};
        }];
        check(false,"Missing queued trial verification");
    } catch (const Crash &) {}
    check(fs::exists(dir/"runner.lock") && !queued.progress().active && !queued.paused(),
          "Crash before publication left a busy trial");
    start();
    check(queued.directory==dir && queued.paused() && !queued.interrupted() &&
          !fs::exists(dir/"pause.request") && fs::exists(dir/"A.log"),
          "Failed to recover the stale lock, pin or pre-launch pause");
    queued.verifyPause();
    reject(start,"Replaced paused work with a new run");
    auto cancelled=preview;
    cancelled.prepareQueued();
    auto runner=[ABRunner new];
    [runner cancel];
    reject([&]{ [runner startPrepared:cancelled progress:^(NSString *,BOOL) {}]; },
           "Pre-launch cancellation was ignored");
    check(cancelled.stopRequested() && !cancelled.paused() && !fs::exists(cancelled.directory/"A.vxcheck"),
          "Queued cancellation did not persist");
}

void reuse(const ABTrial &source) {
    auto draft=source;
    draft.roughness=.7;
    draft.prepareQueued();
    auto worker=[ABRunner new];
    auto other=source;
    other.setUHD(true);
    check(![worker useControlsFrom:other forTrial:draft],"Mixed control resolutions");
    other=source;
    other.material.targets.pop_back();
    check(![worker useControlsFrom:other forTrial:draft],"Mixed control selections");
    check([worker useControlsFrom:source forTrial:draft],"Matching controls were rejected");
    [worker startPrepared:draft progress:^(NSString *message,BOOL) {
        if ([message containsString:@"Rendering B"]) [worker pause];
    }];
    draft.verifyPause();
    auto saved=readRecord(draft.directory/"paused.json");
    check([saved[@"stage"] isEqual:@"B"] && [saved[@"processSeconds"][@"A"] isEqual:@0] &&
          [saved[@"controlsFrom"] isEqual:ns(source.directory.filename().string())] &&
          !fs::exists(draft.directory/"A.log"),"Reused controls lost provenance or ran again");
    for (auto name:{"A.npy","Repeat.exr","Binding.png"}) {
        check(!fs::equivalent(draft.directory/name,source.directory/name) &&
              readFile(draft.directory/name)==readFile(source.directory/name),"Control copy not independent");
    }
    writeFile(draft.directory/"A.npy","replaced");
    reject([&]{ draft.verifyPause(); },"Accepted a changed control copy");
    source.verifyResults();
    draft.prepareQueued();
    auto rejected=[ABRunner new];
    check([rejected useControlsFrom:source forTrial:draft],"Control selection failed");
    auto bytes=readFile(source.directory/"A.png");
    writeFile(source.directory/"A.png","changed");
    reject([&]{ [rejected startPrepared:draft progress:^(NSString *,BOOL) {}]; },"Accepted changed donor");
    writeFile(source.directory/"A.png",bytes);
    check(!fs::exists(draft.directory/"B.log"),"Launched B after failed verification");
}

void interruptedReuse(const ABTrial &source) {
    auto draft=source;
    auto recipe=draft.prepareQueued();
    const auto dir=draft.directory;
    auto worker=[ABRunner new];
    check([worker useControlsFrom:source forTrial:draft],"Could not select controls before interruption");
    struct Crash {};
    try {
        [worker startPrepared:draft progress:^(NSString *message,BOOL ready) {
            if (![message containsString:@"Verifying saved A/A repeat"]) return;
            check(ready,"A was not available during Repeat reuse");
            // Model a crash partway through copying the next stage.
            writeFile(dir/"Repeat.png","partial");
            throw Crash{};
        }];
        check(false,"Never attempted Repeat reuse");
    } catch (const Crash &) {}
    auto recovered=ABTrial::openQueued(dir/"trial.json",recipe);
    check(recovered.interrupted() && !recovered.progress().active,"Lost interruption during reuse");
    recovered.verifyPause();
    auto retry=[ABRunner new];
    __block bool resumed=false;
    [retry resume:recovered progress:^(NSString *message,BOOL ready) {
        if (![message containsString:@"Resuming"]) return;
        resumed=ready && [message containsString:@"Resuming A/A repeat"];
        [retry pause]; // Stop before launching the dummy renderer.
    }];
    auto saved=readRecord(dir/"paused.json");
    check(resumed && recovered.paused() && !recovered.interrupted() &&
          [saved[@"stage"] isEqual:@"Repeat"] && [saved[@"processSeconds"] isEqual:@{@"A":@0}] &&
          [saved[@"controlsFrom"] isEqual:ns(source.directory.filename().string())] &&
          [saved[@"files"] count]==3 && !saved[@"files"][@"Repeat.png"] &&
          !fs::exists(dir/"A.log") && !fs::exists(dir/"B.log") && !fs::exists(dir/"results.json"),
          "Recovery lost the committed A or trusted a partial control copy");
    recovered.verifyPause();
}

void traversalOverrides(const ABTrial &source) {
    // This test runs last in its own process. Exercise the same environment
    // inherited by the child, including explicitly setting the default BVH.
    unsetenv("VXR_MESH");
    unsetenv("VXR_GRID");
    auto baseline=ABTrial::pin(source.scene,source.source,source.material.targets);
    baseline.prepare();
    setenv("VXR_MESH","bvh",1);
    baseline.verifyInputs();
    check(!baseline.inputs[@"VXR_MESH"] && !baseline.inputs[@"VXR_GRID"],"Changed default pin format");
    setenv("VXR_GRID","ref",1);
    reject([&]{ baseline.verifyInputs(); },"Grid traversal change ignored");
    unsetenv("VXR_GRID");
    setenv("VXR_MESH","csr",1);
    reject([&]{ baseline.verifyInputs(); },"Mesh traversal change ignored");
    auto variant=ABTrial::pin(source.scene,source.source,source.material.targets);
    variant.prepareQueued();
    check([variant.inputs[@"VXR_MESH"] isEqual:@"csr"] &&
          ![[ABRunner new] useControlsFrom:baseline forTrial:variant],"Mixed controls from different mesh backends");
    setenv("VXR_MESH","ref",1);
    reject([&]{ variant.verifyInputs(); },"Mesh backend switch ignored");
}

void resolution(const ABTrial &preview) {
    const auto recipe=preview.directory/"trial.json";
    const auto marks=preview.directory/"marks.json";
    const auto originalRecipe=readFile(recipe), originalMarks=readFile(marks);
    const auto settings=@[@"--threads",@"2",@"--accel",@"bvh",@"--res",@"640x360",
                          @"--samples",@"16",@"--seed",@"271828",@"--quiet"];
    auto record=readRecord(recipe);
    check([record[@"format"] isEqual:@"vxRStudio.AB.1"] &&
          [record[@"inputsSHA256"][@"settings"] isEqual:settings],"Changed the original preview budget");

    // Before resolution selection, the recipe had only --res and marks had no dimensions.
    saveRecord(marks,@{@"points":preview.marks,@"radius":@4});
    auto legacy=ABTrial::open(recipe);
    check(!legacy.uhd() && legacy.width()==640 && legacy.height()==360 &&
          [legacy.marks isEqual:preview.marks],"Could not recover preview trial");
    legacy.verifyResults();
    writeFile(marks,originalMarks);

    // Conversion must preserve input fingerprints even if a file changed since opening.
    for (auto path:{"material.png","build/vxR"}) {
        auto saved=readFile(path);
        writeFile(path,"changed");
        auto stale=legacy;
        reject([&]{ stale.setUHD(true); stale.prepare(); },"4K promotion accepted changed inputs");
        writeFile(path,saved);
    }
    auto draft=legacy;
    draft.setUHD(true);
    NSArray *centers=@[@[@3,@3],@[@3837,@2157],@[@195,@771]];
    check(draft.uhd() && draft.width()==3840 && draft.height()==2160 && draft.directory.empty() &&
          [draft.marks isEqual:centers],"Promotion did not map preview pixels to 4K patch centers");
    draft.prepare();
    const auto highRecipe=draft.directory/"trial.json";
    auto high=ABTrial::open(highRecipe);
    NSMutableArray *expected=[settings mutableCopy];
    expected[5]=@"3840x2160";
    auto highMarks=readRecord(high.directory/"marks.json");
    check(high.directory!=preview.directory && high.uhd() && [high.inputs[@"settings"] isEqual:expected] &&
          [high.inputs[@"assets"] isEqual:legacy.inputs[@"assets"]] &&
          [high.inputs[@"vxR"] isEqual:legacy.inputs[@"vxR"]] &&
          high.material.targets==legacy.material.targets && high.local==legacy.local &&
          high.roughness==legacy.roughness && high.scene.serialize()==legacy.scene.serialize() &&
          [high.prediction isEqual:legacy.prediction] && [high.marks isEqual:centers],
          "Saved 4K draft changed more than resolution and patch positions");
    check([highMarks[@"width"] intValue]==3840 && [highMarks[@"height"] intValue]==2160 &&
          [highMarks[@"patchSize"] intValue]==54,"4K patch should cover six pixels per preview pixel");
    writeFile(high.directory/"marks.json",originalMarks);
    reject([&]{ ABTrial::open(highRecipe); },"Accepted preview patch metadata in a 4K trial");
    saveRecord(high.directory/"marks.json",highMarks);
    auto back=high;
    back.setUHD(false);
    check(!back.uhd() && [back.marks isEqual:legacy.marks] && [back.inputs isEqual:legacy.inputs],
          "Preview to 4K round trip drifted");
    high.saveMarks(@[@[@3839,@2159],@[@0,@0],@[@11,@6]]);
    reject([&]{ high.saveMarks(@[@[@3840,@2159]]); },"Accepted a 4K marker beyond the right edge");
    reject([&]{ high.saveMarks(@[@[@3839,@2160]]); },"Accepted a 4K marker beyond the bottom edge");
    back=ABTrial::open(highRecipe);
    back.setUHD(false);
    check([back.marks isEqual:@[@[@639,@359],@[@0,@0],@[@1,@1]]],"Wrong containing preview pixel");

    high.saveMarks(@[]); // A marker valid only in UHD must not mask a settings error.
    writeFile(high.directory/"A.log",std::string(5000,'x')+"\nRender progress 27.3%\nRender progress 123%\n");
    auto progress=high.progress();
    check(progress.leg==1 && progress.count==4 && progress.percent==27.3,"4K worker progress");
    writeFile(high.directory/"Repeat.log","Render progress 0.25%\n");
    check(high.progress().leg==2 && high.progress().percent==.25,"Repeat progress failed");
    writeFile(high.directory/"Binding.log","Render progress 8%\n");
    check(high.progress().leg==3,"Missing local binding stage");
    writeFile(high.directory/"B.log","Render progress 99%\n");
    check(high.progress().leg==4 && high.progress().percent==99,"Failed to identify B");
    auto agedLog=[](const fs::path &log,int seconds) {
        writeFile(log,"Render progress 99.9%\nFinished render : elapsed time is 13.21 minutes\n");
        fs::last_write_time(log,fs::file_time_type::clock::now()-std::chrono::seconds(seconds));
    };
    agedLog(high.directory/"B.log",60);
    check(high.progress().exporting && high.progress().active,"Lost a legacy run during quiet 4K export");
    agedLog(high.directory/"B.log",3600);
    check(!high.progress().active,"Stale legacy export still active");
    // Observe a real runner from its first render callback, then stop before launching vxR.
    ABRunner *worker=[ABRunner new];
    auto live=high;
    live.directory.clear();
    ABTrial *watch=&live;
    __block bool followed=false;
    auto observe=^(NSString *,BOOL) {
        if (watch->directory.empty()) return;
        agedLog(watch->directory/"A.log",3600);
        followed=watch->progress().active;
        [worker cancel];
    };
    reject([&]{ [worker run:live progress:observe]; },"Cancelled runner completed");
    check(followed && !live.progress().active && live.stopRequested() && !live.interrupted(),
          "Local Stop failed to persist cancellation");
    reject([&]{ live.requestStop(); },"Sent stop to a finished run");
    auto attached=high;
    attached.directory.clear();
    ABTrial *target=&attached;
    auto request=^(NSString *,BOOL) {
        if (target->directory.empty()) return;
        auto viewer=ABTrial::open(target->directory/"trial.json");
        viewer.requestStop();
    };
    reject([&]{ [[ABRunner new] run:attached progress:request]; },"Remote stop did not cancel a trial");
    check(attached.stopRequested() && !attached.progress().active && !attached.interrupted() &&
          !fs::exists(attached.directory/"results.json") && !high.stopRequested() && !preview.stopRequested(),
          "Attached Stop was lost or escaped its trial");
    reject([&]{ high.verifyResults(); },"Progress alone allowed an incomplete result");
    // Valid hashes alone must not let a folder of preview files pass as a 4K result.
    results(high);
    reject([&]{ high.verifyResults(); },"Accepted a preview-sized result for a 4K trial");
    for (NSString *bad in @[@"4096x2160",@"640x2160"]) {
        auto changed=readRecord(highRecipe);
        changed[@"inputsSHA256"][@"settings"][5]=bad;
        saveRecord(highRecipe,changed);
        reject([&]{ ABTrial::open(highRecipe); },"Accepted an unsupported resolution");
    }
    auto changed=readRecord(highRecipe);
    changed[@"inputsSHA256"][@"settings"][5]=@"3840x2160";
    changed[@"inputsSHA256"][@"settings"][7]=@"32";
    saveRecord(highRecipe,changed);
    reject([&]{ ABTrial::open(highRecipe); },"An allowed resolution masked a change in sample budget");
    check(readFile(recipe)==originalRecipe && readFile(marks)==originalMarks,
          "Promotion changed the source trial");
    preview.verifyResults();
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
    // A binary scene with the same unsaved edit must give the renderer
    // identical text and asset paths, including the local binding control.
    const auto binarySource=root()/"scene.vxb";
    const auto binaryBytes=encodeSceneFile(binarySource,text);
    writeFile(binarySource,binaryBytes);
    auto loaded=decodeSceneFile(binarySource,readFile(binarySource));
    loaded.createGroup("Pair",{2,3});
    auto binary=ABTrial::pin(loaded,binarySource,loaded.groupIndices(0));
    binary.roughness=trial.roughness;
    const auto digest=binary.prepareQueued();
    auto reopened=ABTrial::openQueued(binary.directory/"trial.json",digest);
    check(reopened.source==binarySource && reopened.scene.serialize()==doc.serialize() &&
          readFile(binarySource)==binaryBytes,"Queued comparison changed its binary source or lost the pin");
    for (const auto *file:{"pinned.vx","A.vx","Binding.vx","B.vx"})
        check(readFile(binary.directory/file)==readFile(trial.directory/file),
              "Binary and text A/B pins yielded different renderer snapshots");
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
    auto btext=readFile(trial.directory/"B.vx");
    writeFile(trial.directory/"B.vx",btext+"\n");
    reject([&]{ replay.verifyResults(); },"An edited B was accepted by an already open workspace");
    writeFile(trial.directory/"B.vx",btext);
    replay.saveMarks(replay.marks);
    auto stats=readRecord(trial.directory/"marks.json");
    // The first channel of B at (0,0) has a single nonzero high byte (0x3f).
    // The corner marker's 9x9 footprint clips to 5x5.
    double expected=.2126*(0x1p-15/25.);
    check([stats[@"width"] intValue]==640 && [stats[@"height"] intValue]==360 &&
          [stats[@"patchSize"] intValue]==9 && [stats[@"patches"] count]==3 &&
          [stats[@"linearRGB64RMSE"] doubleValue]>0 &&
          [stats[@"patches"][0][@"deltaY"] doubleValue]==expected &&
          [stats[@"patches"][1][@"deltaY"] doubleValue]==0,"Incorrect raw patch report");
    resolution(replay);
    pauseRecovery(replay);
    crashRecovery(replay);
    queuedLaunch(replay);
    reuse(replay);
    interruptedReuse(replay);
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
    traversalOverrides(trial);
}
} // namespace

int main() {
    @autoreleasepool {
        try { run(); }
        catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
    }
    return 0;
}
