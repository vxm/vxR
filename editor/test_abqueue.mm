#import "ABQueue.h"
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
#include <thread>
#include <unistd.h>

using namespace studio;
namespace fs=std::filesystem;

namespace {
void check(bool ok,const char *why) {
    if (!ok) throw std::runtime_error(why);
}
template<class F> void reject(F action,const char *why) {
    try { action(); } catch (const std::runtime_error &) { return; }
    throw std::runtime_error(why);
}

// STUDIO_ROOT is the working directory for this test only. Run the real
// queue, stage runner and verification against a disposable renderer.
struct Fixture {
    fs::path previous=fs::current_path();
    fs::path dir=fs::temp_directory_path()/str(NSUUID.UUID.UUIDString);
    Fixture() {
        check(fs::create_directory(dir),"Cannot create fixture");
        fs::current_path(dir);
    }
    ~Fixture() {
        std::error_code ec;
        fs::current_path(previous,ec);
        fs::remove_all(dir,ec);
    }
};

ABTrial setup() {
    check(root()==fs::current_path(),"Expected disposable STUDIO_ROOT");
    fs::create_directory("build");
    std::string pixels("\x93NUMPY\x01\x00\x76\x00",10);
    pixels+="{'descr': '<f8', 'fortran_order': False, 'shape': (360, 640, 3), }";
    pixels.resize(127,' ');
    pixels+='\n';
    pixels.resize(128+640*360*24,'\0');
    writeFile("master.npy",pixels);
    writeFile("calls","");
    writeFile("build/vxR",R"(#!/bin/sh
set -eu
while [ "$1" != "--out" ]; do shift; done
echo "$2" >> calls
if [ -e hold ]; then
    touch rendering
    attempts=0
    while [ -e hold ]; do
        attempts=$((attempts+1))
        [ "$attempts" -lt 200 ] || exit 1
        sleep 0.05
    done
fi
echo png > "$2"
echo exr > "${2%.png}.exr"
cp master.npy "${2%.png}.npy"
)");
    fs::permissions("build/vxR",fs::perms::owner_exec,fs::perm_options::add);
    const auto path=root()/"scene.vx";
    const std::string source="#vxR scene\n#format ascii 1.0\n"
        "node\n{\nname = \"settings\"\ntype = \"vxRenderSettings\"\n}\n"
        "node\n{\nname = \"metal\"\ntype = \"vxShader\"\nroughness = 0.33\n}\n"
        "node\n{\nname = \"sphere\"\ntype = \"vxSphere\"\nshader = \"metal\"\n}\n";
    writeFile(path,source);
    auto trial=ABTrial::pin(Document::parse(source),path,{2});
    trial.marks=@[@[@10,@20]];
    return trial;
}

auto progress=^(NSUInteger,NSString *) {};
void expect(NSString *state,NSUInteger completed,NSUInteger count) {
    NSDictionary *s=[ABQueue snapshot];
    if (![s[@"state"] isEqual:state] || [s[@"completed"] unsignedIntegerValue]!=completed ||
        [s[@"jobs"] count]!=count) throw std::runtime_error("Unexpected queue: "+str(s.description));
}

// Lose the owner without executing any clean-up code. The second trial
// must resume from Repeat and the third trial must still be pending.
constexpr int crashStatus=73;
void interrupt(const std::string &mode) {
    check(fs::equivalent(root().parent_path(),fs::temp_directory_path()) &&
          [[NSUUID alloc] initWithUUIDString:ns(root().filename().string())] && fs::exists("master.npy"),
          "Expected disposable fixture");
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    auto second=[ABQueue directory:jobs[1]];
    const bool duringResume=mode=="--resume-crash", editing=mode=="--edit-crash";
    [[ABQueue new] runAutomatic:NO progress:^(NSUInteger index,NSString *) {
        if (duringResume && index==1 && !ABTrial::open(second/"trial.json").interrupted())
            _exit(crashStatus);
        if (duringResume) return;
        if (index==1 && fs::exists(second/"A.npy") && fs::exists(second/"paused.json")) {
            if (editing) {
                auto draft=ABTrial::open(second/"trial.json");
                draft.roughness=.77;
                [ABQueue enqueue:draft];
                NSString *added=[ABQueue snapshot][@"jobs"][3][@"id"];
                [ABQueue moveJob:added beforeJob:jobs[2][@"id"]];
            }
            _exit(crashStatus);
        }
    }];
    throw std::runtime_error("Missed the interruption point");
}

void crash(const fs::path &exe,NSString *mode) {
    NSTask *child=[NSTask new];
    child.executableURL=[NSURL fileURLWithPath:ns(exe.string())];
    child.currentDirectoryURL=[NSURL fileURLWithPath:ns(root().string())];
    child.arguments=@[mode];
    check([child launchAndReturnError:nil],"Cannot launch test owner");
    [child waitUntilExit];
    check(child.terminationStatus==crashStatus,"Did not interrupt at the second job");
}

std::string checkLaunches(NSArray *jobs) {
    std::string expected;
    for (NSDictionary *entry in jobs) {
        auto dir=[ABQueue directory:entry];
        auto trial=ABTrial::openQueued(dir/"trial.json",str(entry[@"digest"]));
        trial.verifyResults();
        for (auto leg:{"A.png","Repeat.png","Binding.png","B.png"})
            if (trial.local || std::string(leg)!="Binding.png")
                expected+=(dir/leg).string()+"\n";
    }
    check(readFile("calls")==expected,"Skipped, repeated or reordered a stage");
    return expected;
}

void liveEdits() {
    Fixture f;
    auto draft=setup();
    [ABQueue enqueue:draft];
    NSDictionary *first=[ABQueue snapshot][@"jobs"][0];
    auto dir=[ABQueue directory:first];
    // Hold the actual child open while editing from the other thread.
    // An owner that cached the original count would exit after this job.
    writeFile("hold","");
    auto run=std::async(std::launch::async,[] {
        @autoreleasepool { [[ABQueue new] runAutomatic:NO progress:progress]; }
    });
    for (int i=0;!fs::exists("rendering") && i<200;++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    check(fs::exists("rendering"),"First queued renderer did not launch");
    const auto active=readFile(dir/"paused.json");
    auto copy=[ABQueue draftForJob:first];
    check(copy.directory.empty() && copy.queuedDigest().empty() && copy.inputs &&
          [copy.marks isEqual:draft.marks] && copy.local==draft.local &&
          copy.roughness==draft.roughness,"Active pin did not produce a detached draft");
    copy.roughness=.42;
    [ABQueue enqueue:copy];
    draft.roughness=.58;
    draft.local=false;
    [ABQueue enqueue:draft];
    expect(@"running",0,3);
    check([ABQueue firstWaiting:[ABQueue snapshot]]==1,"Active job was marked movable");
    NSArray *original=[ABQueue snapshot][@"jobs"];
    NSString *a=first[@"id"], *b=original[1][@"id"], *c=original[2][@"id"];
    NSString *stale=NSUUID.UUID.UUIDString;
    reject([&]{ [ABQueue moveJob:a beforeJob:nil]; },"Moved the active comparison");
    reject([&]{ [ABQueue moveJob:b beforeJob:a]; },"Moved ahead of the active comparison");
    reject([&]{ [ABQueue moveJob:stale beforeJob:b]; },"Accepted a stale source");
    reject([&]{ [ABQueue moveJob:b beforeJob:stale]; },"Accepted a stale destination");
    check([[ABQueue snapshot][@"jobs"] isEqual:original],"Rejected move changed the queue");
    [ABQueue moveJob:c beforeJob:b];
    NSArray *reordered=@[first,original[2],original[1]];
    check([[ABQueue snapshot][@"jobs"] isEqual:reordered],"Move before lost a pin");
    [ABQueue moveJob:c beforeJob:nil];
    check([[ABQueue snapshot][@"jobs"] isEqual:original],"Move to end failed");
    [ABQueue moveJob:c beforeJob:b];
    check(readFile(dir/"paused.json")==active && readFile("calls")==(dir/"A.png").string()+"\n" &&
          !fs::exists(dir/"pause.request") && !fs::exists(dir/"stop.request"),"Queue edits disturbed active work");
    fs::remove("hold");
    run.get();
    expect(@"finished",3,3);
    checkLaunches(reordered);
}

void lastAddition(bool pause) {
    Fixture f;
    auto draft=setup();
    draft.local=false;
    [ABQueue enqueue:draft];
    auto dir=[ABQueue directory:[ABQueue snapshot][@"jobs"][0]];
    draft.roughness=.69;
    ABQueue *owner=[ABQueue new];
    // Hold the new pin until the last result has already reached disk.
    auto release=dispatch_semaphore_create(0);
    auto done=dispatch_semaphore_create(0);
    __block NSString *identifier=nil;
    __block bool scheduled=false;
    auto add=^(NSUInteger,NSString *) {
        if (scheduled) return;
        scheduled=true;
        [owner scheduleAddition:^{
            if (!dispatch_semaphore_wait(release,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))) {
                try { identifier=[ABQueue enqueue:draft]; }
                catch (const std::exception &) { /* Checked below. */ }
            }
            dispatch_semaphore_signal(done);
        }];
    };
    auto run=std::async(std::launch::async,[owner,add] {
        @autoreleasepool { [owner runAutomatic:NO progress:add]; }
    });
    for (int i=0;!fs::exists(dir/"results.json") && i<200;++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    bool waiting=fs::exists(dir/"results.json") &&
        run.wait_for(std::chrono::milliseconds(100))==std::future_status::timeout;
    if (pause) [owner pause];
    dispatch_semaphore_signal(release);
    check(!dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC)),"Addition hung");
    run.get();
    check(waiting,"Runner exited while the last addition was still saving");
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    check(jobs.count==2 && [jobs[1][@"id"] isEqual:identifier],"Unexpected ID for the last addition");
    if (pause) {
        expect(@"paused",1,2);
        check(!fs::exists([ABQueue directory:jobs[1]]/"A.log"),"Paused queue started the late addition");
        [[ABQueue new] runAutomatic:NO progress:progress];
    }
    expect(@"finished",2,2);
    checkLaunches(jobs);
}

void recoverEdits(const fs::path &exe) {
    Fixture f;
    auto draft=setup();
    for (int i=0;i<3;++i) {
        draft.roughness=.4+.1*i;
        [ABQueue enqueue:draft];
    }
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    crash(exe,@"--edit-crash");
    expect(@"running",1,4);
    NSArray *edited=[ABQueue snapshot][@"jobs"];
    check([edited isEqual:@[jobs[0],jobs[1],edited[2],jobs[2]]] &&
          [edited[2][@"roughness"] isEqual:@0.77],"Crash lost the pending order");
    ABQueue *owner=[ABQueue new];
    [owner runAutomatic:YES progress:^(NSUInteger,NSString *status) {
        if ([status containsString:@"Resuming"]) [owner pause];
    }];
    expect(@"paused",1,4);
    check([ABQueue firstWaiting:[ABQueue snapshot]]==2,"Paused recovery point was marked movable");
    reject([&]{ [ABQueue moveJob:jobs[0][@"id"] beforeJob:nil]; },"Moved a completed comparison");
    reject([&]{ [ABQueue moveJob:jobs[1][@"id"] beforeJob:nil]; },"Moved the paused comparison");
    reject([&]{ [ABQueue moveJob:jobs[2][@"id"] beforeJob:jobs[1][@"id"]]; },"Bypassed the paused comparison");
    check([[ABQueue snapshot][@"jobs"] isEqual:edited],"Pause lost the pending order");
    [[ABQueue new] runAutomatic:NO progress:progress];
    expect(@"finished",4,4);
    checkLaunches(edited);
}

void sweepPins() {
    Fixture f;
    auto draft=setup();
    draft.setUHD(true);
    draft.prediction=@"Broader copper highlight";
    check(![ABQueue latestSweep].count,"Unexpected previous sweep");
    auto bad=[&](double from,double to,NSUInteger count) {
        reject([&]{ [ABQueue enqueueSweep:draft from:from to:to count:count]; },"Invalid sweep accepted");
        expect(@"ready",0,0);
    };
    bad(-.1,.7,7); bad(.1,1.01,7); bad(.7,.1,7); bad(.1,.1,2);
    bad(NAN,.7,7); bad(.1,INFINITY,7); bad(.1,.7,1); bad(.1,.7,16);
    bad(.1,std::nextafter(.1,1.),3);

    NSArray *jobs=[ABQueue enqueueSweep:draft from:.1 to:.7 count:7];
    expect(@"ready",0,7);
    check([jobs isEqual:[ABQueue snapshot][@"jobs"]] && [[ABQueue latestSweep] isEqual:jobs],
          "Sweep publication lost a job");
    NSString *identifier=jobs[0][@"sweep"];
    NSArray *values=@[@0.1,@0.2,@0.3,@0.4,@0.5,@0.6,@0.7];
    NSDictionary *inputs=nil;
    for (NSUInteger i=0;i<jobs.count;++i) {
        NSDictionary *job=jobs[i];
        auto trial=ABTrial::openQueued([ABQueue directory:job]/"trial.json",str(job[@"digest"]));
        if (!inputs) inputs=trial.inputs;
        check([identifier isEqual:job[@"sweep"]] && [job[@"step"] isEqual:@(i)] &&
              [job[@"steps"] isEqual:@7] && [job[@"roughness"] isEqual:values[i]] &&
              trial.roughness==[values[i] doubleValue],"Sweep step changed during pinning");
        check(trial.uhd() && trial.local==draft.local && trial.material.targets==draft.material.targets &&
              [trial.marks isEqual:draft.marks] && [trial.prediction isEqual:draft.prediction] &&
              [inputs isEqual:trial.inputs] && trial.scene.serialize()==draft.scene.serialize(),
              "Sweep mixed settings or scene snapshots");
    }
    [ABQueue moveJob:jobs[6][@"id"] beforeJob:jobs[1][@"id"]];
    [ABQueue removeJob:jobs[3][@"id"]];
    [ABQueue enqueue:draft];
    check([[ABQueue latestSweep] isEqual:jobs],"Queue edits changed the contact sheet");
    auto more=[ABQueue enqueueSweep:draft from:0 to:1 count:2];
    check([[ABQueue latestSweep] isEqual:more] && [[ABQueue sweepJobs:identifier] isEqual:jobs],
          "Lost an earlier sheet or selected the wrong latest sweep");
    reject([]{ [ABQueue sweepJobs:@"../wrangler"]; },"Accepted a non-UUID sweep ID");
    // Simulate an uncommitted sheet left by a crash before queue publication.
    auto dir=root()/"images/editor/sweeps";
    auto unknown=NSUUID.UUID.UUIDString;
    fs::copy_file(dir/(str(identifier)+".json"),dir/(str(unknown)+".json"));
    reject([&]{ [ABQueue sweepJobs:unknown]; },"Accepted an unpublished sheet");
    check([[ABQueue latestSweep] isEqual:more],"Unpublished sheet became latest");
    const auto before=readFile(root()/"images/editor/wrangler.json");
    fs::rename(dir,dir.parent_path()/"backup");
    writeFile(dir,"unavailable");
    reject([&]{ [ABQueue enqueueSweep:draft from:.1 to:.2 count:2]; },"Registered a sweep without a sheet");
    check(before==readFile(root()/"images/editor/wrangler.json"),"Failed sweep partially changed the queue");
}

void liveSweep() {
    Fixture f;
    auto draft=setup();
    auto initial=[ABQueue enqueue:draft];
    __block NSArray *sheet=nil;
    [[ABQueue new] runAutomatic:NO progress:^(NSUInteger,NSString *) {
        if (sheet) return;
        sheet=[ABQueue enqueueSweep:draft from:.1 to:.3 count:3];
        expect(@"running",0,4);
        [ABQueue moveJob:sheet[2][@"id"] beforeJob:sheet[0][@"id"]];
    }];
    expect(@"finished",4,4);
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    check([jobs[0][@"id"] isEqual:initial] && [jobs[1] isEqual:sheet[2]],"Live sweep order was lost");
    std::string calls;
    for (NSUInteger i=0;i<jobs.count;++i) {
        auto dir=[ABQueue directory:jobs[i]];
        ABTrial::openQueued(dir/"trial.json",str(jobs[i][@"digest"])).verifyResults();
        if (!i) for (auto name:{"A.png","Repeat.png","Binding.png"}) calls+=(dir/name).string()+"\n";
        calls+=(dir/"B.png").string()+"\n";
    }
    check(readFile("calls")==calls,"Sweep retraced shared controls or skipped a variant");
    [ABQueue clearCompleted];
    expect(@"ready",0,0);
    check([[ABQueue latestSweep] isEqual:sheet],"Clear finished lost the completed sweep");
}

void test(const fs::path &exe) {
    Fixture f;
    auto draft=setup();
    draft.setUHD(true);
    [ABQueue enqueue:draft];
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"ready",0,1);
    NSDictionary *job=[ABQueue snapshot][@"jobs"][0];
    auto pin=ABTrial::openQueued([ABQueue directory:job]/"trial.json",str(job[@"digest"]));
    check(pin.uhd() && [pin.marks isEqual:draft.marks],"Queued 4K trial lost its raster or marks");
    auto fresh=[ABQueue draftForJob:job];
    check(fresh.uhd() && [fresh.marks isEqual:draft.marks],"New variant lost 4K settings");
    fresh.setUHD(false);
    fresh.saveMarks(@[]);
    check([[ABQueue draftForJob:job].marks isEqual:draft.marks],"Variant changed existing pin");
    [ABQueue removeJob:job[@"id"]];
    reject([&]{ [ABQueue draftForJob:job]; },"Created a variant from a stale selection");

    draft.setUHD(false);
    for (int i=0;i<3;++i) {
        draft.local=i!=1;
        draft.roughness=.4+.1*i;
        [ABQueue enqueue:draft];
    }
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    reject([&]{ [ABQueue removeJob:job[@"id"]]; },"A stale selection removed the wrong job");
    expect(@"ready",0,3);
    check([ABQueue firstWaiting:[ABQueue snapshot]]==0,"Unstarted first job was locked");
    [ABQueue moveJob:jobs[0][@"id"] beforeJob:jobs[2][@"id"]];
    check([[ABQueue snapshot][@"jobs"] isEqual:@[jobs[1],jobs[0],jobs[2]]],"Forward move used the wrong index");
    [ABQueue moveJob:jobs[0][@"id"] beforeJob:jobs[1][@"id"]];
    auto first=[ABQueue directory:jobs[0]],second=[ABQueue directory:jobs[1]];
    auto third=[ABQueue directory:jobs[2]];
    check(first!=second && first!=third && second!=third,"Reused a pinned trial folder");
    const auto recipe=readFile(first/"trial.json");
    writeFile(first/"trial.json",recipe+"\n");
    reject([&]{ [ABQueue draftForJob:jobs[0]]; },"Cloned a changed recipe");
    reject([]{ [[ABQueue new] runAutomatic:NO progress:progress]; },"Accepted a changed recipe");
    writeFile(first/"trial.json",recipe);
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"failed",0,3);
    check(readFile("calls").empty(),"Started a renderer after a verification failure");

    ABQueue *owner=[ABQueue new];
    __block bool paused=false;
    [owner runAutomatic:NO progress:^(NSUInteger,NSString *) {
        if (paused || !fs::exists(first/"paused.json")) return;
        paused=true;
        reject([&]{ [ABQueue removeJob:jobs[2][@"id"]]; },"Removed a job while running");
        check(![owner stopJob:jobs[2][@"id"]],"Stop cancelled the wrong job");
        reject([]{ [[ABQueue new] runAutomatic:NO progress:progress]; },"Accepted two owners");
        [owner pause];
    }];
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"paused",0,3);
    check(paused && readFile("calls").empty(),"Pause before launch did not hold the queue");
    ABTrial::open(first/"trial.json").verifyPause();

    crash(exe,@"--interrupt");
    expect(@"running",1,3);
    check(ABTrial::open(second/"trial.json").interrupted() && !fs::exists(third/"A.log"),
          "Interrupted queue lost its active stage or started a later job");
    const auto state=root()/"images/editor/wrangler.json";
    const auto stale=readFile(state);
    ABQueue *secondOwner=[ABQueue new];
    [secondOwner runAutomatic:YES progress:^(NSUInteger index,NSString *status) {
        if (index==1 && [status containsString:@"Resuming"]) [secondOwner pause];
    }];
    expect(@"paused",1,3);
    // Losing Studio while checking job 1 must retain the explicit resume
    // request even though job 2 still carries its old sealed pause.
    crash(exe,@"--resume-crash");
    expect(@"running",1,3);
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"finished",3,3);
    auto expected=checkLaunches(jobs);

    // Publication can outlive the queue cursor. Verify before skipping and
    // never regenerate a completed image in place to cover up damage.
    writeFile(state,stale);
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"finished",3,3);
    writeFile(state,stale);
    writeFile(second/"B.exr","replaced");
    reject([]{ [[ABQueue new] runAutomatic:YES progress:progress]; },"Trusted a replaced output");
    check(readFile("calls")==expected,"Replayed a completed trial from stale queue state");
    [ABQueue clearCompleted];
    check(fs::exists(first/"results.json"),"Clearing the queue deleted a trial");
    [ABQueue removeJob:jobs[1][@"id"]];
    [ABQueue removeJob:jobs[2][@"id"]];
    [ABQueue enqueue:draft];
    [ABQueue enqueue:draft];
    NSArray *waiting=[ABQueue snapshot][@"jobs"];
    ABQueue *stopper=[ABQueue new];
    auto active=[ABQueue directory:waiting[0]];
    [stopper runAutomatic:NO progress:^(NSUInteger,NSString *) {
        if (fs::exists(active/"paused.json"))
            check([stopper stopJob:waiting[0][@"id"]],"Failed to stop the current job");
    }];
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"paused",0,2);
    check(fs::exists(active/"stop.request") && readFile("calls")==expected,"Stop launched another job");
    [ABQueue removeJob:waiting[0][@"id"]];
    expect(@"ready",0,1);
    check([[ABQueue snapshot][@"jobs"][0] isEqual:waiting[1]],"Stop modified the next job");
}
} // namespace

int main(int argc,char **argv) {
    @autoreleasepool {
        try {
            if (argc==2) interrupt(argv[1]);
            auto exe=fs::absolute(argv[0]);
            test(exe);
            liveEdits();
            lastAddition(false);
            lastAddition(true);
            recoverEdits(exe);
            sweepPins();
            liveSweep();
        } catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
    }
    return 0;
}
