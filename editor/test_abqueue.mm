#import "ABQueue.h"
#include <iostream>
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
void interrupt(bool duringResume) {
    check(fs::equivalent(root().parent_path(),fs::temp_directory_path()) &&
          [[NSUUID alloc] initWithUUIDString:ns(root().filename().string())] && fs::exists("master.npy"),
          "Expected disposable fixture");
    auto second=[ABQueue directory:[ABQueue snapshot][@"jobs"][1]];
    [[ABQueue new] runAutomatic:NO progress:^(NSUInteger index,NSString *) {
        if (duringResume && index==1 && !ABTrial::open(second/"trial.json").interrupted())
            _exit(crashStatus);
        if (duringResume) return;
        if (index==1 && fs::exists(second/"A.npy") && fs::exists(second/"paused.json"))
            _exit(crashStatus);
    }];
    throw std::runtime_error("Missed the interruption point");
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
    [ABQueue removeJob:job[@"id"]];

    draft.setUHD(false);
    for (int i=0;i<3;++i) {
        draft.local=i!=1;
        draft.roughness=.4+.1*i;
        [ABQueue enqueue:draft];
    }
    NSArray *jobs=[ABQueue snapshot][@"jobs"];
    reject([&]{ [ABQueue removeJob:job[@"id"]]; },"A stale selection removed the wrong job");
    expect(@"ready",0,3);
    auto first=[ABQueue directory:jobs[0]],second=[ABQueue directory:jobs[1]];
    auto third=[ABQueue directory:jobs[2]];
    check(first!=second && first!=third && second!=third,"Reused a pinned trial folder");
    const auto recipe=readFile(first/"trial.json");
    writeFile(first/"trial.json",recipe+"\n");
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

    auto crash=[&](NSString *mode) {
        NSTask *child=[NSTask new];
        child.executableURL=[NSURL fileURLWithPath:ns(exe.string())];
        child.currentDirectoryURL=[NSURL fileURLWithPath:ns(root().string())];
        child.arguments=@[mode];
        check([child launchAndReturnError:nil],"Cannot launch test owner");
        [child waitUntilExit];
        check(child.terminationStatus==crashStatus,"Did not interrupt at the second job");
    };
    crash(@"--interrupt");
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
    crash(@"--resume-crash");
    expect(@"running",1,3);
    [[ABQueue new] runAutomatic:YES progress:progress];
    expect(@"finished",3,3);
    std::string expected;
    for (NSDictionary *entry in jobs) {
        auto dir=[ABQueue directory:entry];
        ABTrial::open(dir/"trial.json").verifyResults();
        for (auto leg:{"A.png","Repeat.png","Binding.png","B.png"})
            if (dir!=second || std::string(leg)!="Binding.png")
                expected+=(dir/leg).string()+"\n";
    }
    check(readFile("calls")==expected,"Skipped, repeated or reordered a stage after restart");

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
            if (argc==2) interrupt(std::string(argv[1])=="--resume-crash");
            test(fs::absolute(argv[0]));
        } catch (const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
    }
    return 0;
}
