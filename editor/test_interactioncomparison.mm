#import "InteractionComparison.h"
#import "StudioIO.h"
#include <cmath>
#include <iostream>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

static void checkRecording(NSString *path) {
    NSError *error=nil;
    auto trace=[InteractionTrace read:path error:&error];
    if (!trace) throw std::runtime_error(str(error.localizedDescription));
    auto saved=readFile(str(path));
    auto run=[&](int cm,int noise=0,bool onRequest=true,bool trolley=true) {
        InteractionSettings settings{cm,noise,onRequest,trolley};
        return [[InteractionComparison alloc] initWithTrace:trace settings:settings];
    };
    auto tall=run(178);
    // Open-table reproduction is checked against every listener and every
    // private probability, not just the final consensus.
    for (NSUInteger i=0;i<trace.turns.count;++i) {
        auto event=[tall turnAt:i branch:@"open"];
        NSDictionary *record=trace.turns[i];
        CHECK([event[@"cards"] isEqual:record[@"cards"]]);
        for (NSString *name in trace.names) {
            NSDictionary *a=event[@"states"][name], *b=record[@"states"][name];
            CHECK([a[@"recommendation"] isEqual:b[@"recommendation"]]);
            CHECK([a[@"sources"] isEqual:b[@"sources"]]);
            for (NSString *fact in trace.start[@"facts"]) {
                double x=[a[@"probabilities"][fact] doubleValue],y=[b[@"probabilities"][fact] doubleValue];
                CHECK(std::abs(x-y)<1e-14);
            }
            if ([name isEqual:event[@"speaker"]]) continue;
            NSDictionary *listener=event[@"listeners"][name];
            CHECK([listener[@"heard"] boolValue]==[record[@"heard"] containsObject:name]);
            CHECK([listener[@"snrDb"] doubleValue]==[record[@"levels"][name] doubleValue]);
            CHECK([listener[@"seen"] boolValue]);
        }
    }
    auto final=[](InteractionComparison *c,NSString *leg,NSString *name) -> NSString * {
        return [c turnAt:7 branch:leg][@"states"][name][@"recommendation"];
    };
    CHECK([final(tall,@"open",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(tall,@"soundOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(tall,@"sightOnly",@"Mara") isEqual:@"Garden"]);
    CHECK([final(tall,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([[tall turnAt:3 branch:@"open"][@"action"] isEqual:@"noticedMiss"]);
    CHECK([[tall turnAt:4 branch:@"open"][@"action"] isEqual:@"askToRepeat"]);
    CHECK([[tall turnAt:6 branch:@"open"][@"listeners"][@"Mara"][@"evidence"] isEqual:@"added"]);
    CHECK([[tall turnAt:6 branch:@"open"][@"listeners"][@"Ivo"][@"evidence"] isEqual:@"duplicate"]);
    CHECK([[tall turnAt:6 branch:@"both"][@"action"] isEqual:@"notRequested"]);
    CHECK([[tall turnAt:6 branch:@"both"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    CHECK(![[tall turnAt:7 branch:@"both"][@"states"][@"Mara"][@"sources"] containsObject:@"notice"]);
    CHECK([final(run(178,0,false),@"both",@"Mara") isEqual:@"Atrium"]);
    // No trolley. Either channel alone allows the report to get through:
    // direct hearing, or a request after noticing the missed intervention.
    auto quiet=run(178,0,true,false);
    CHECK([final(quiet,@"open",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"soundOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"sightOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([[quiet turnAt:3 branch:@"open"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    CHECK(![[quiet turnAt:3 branch:@"both"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    NSDictionary *sound=[quiet turnAt:3 branch:@"both"][@"listeners"][@"Mara"];
    CHECK(std::abs([sound[@"pathTimeMs"] doubleValue]-7.9433)<.0001);
    CHECK([quiet.report[@"clock"] isEqual:@"turns"]);
    CHECK(![quiet.report[@"branches"][@"open"][@"requested"] boolValue]);
    CHECK([quiet.report[@"branches"][@"soundOnly"][@"requested"] boolValue]);

    // Noise sensitivity and source custody. At +9 dB Ivo misses Bea's
    // sound check on turn 3. Later he learns the Garden is noisy too.
    for (int noise=0;noise<=13;++noise) @autoreleasepool {
        auto trial=run(178,noise);
        const bool differs=![final(trial,@"open",@"Ivo") isEqual:final(trial,@"soundOnly",@"Ivo")];
        CHECK(differs==(noise==9 || noise==10));
        if (noise==9) {
            CHECK([final(trial,@"both",@"Ivo") isEqual:@"Wait"]);
            CHECK([final(trial,@"sightOnly",@"Ivo") isEqual:@"Atrium"]);
            CHECK([[trial turnAt:2 branch:@"both"][@"listeners"][@"Ivo"][@"evidence"] isEqual:@"missed"]);
            CHECK([[trial turnAt:7 branch:@"both"][@"states"][@"Ivo"][@"belowThreshold"][@"Atrium"]
                containsObject:@"atrium_quiet"]);
        }
    }
    auto deaf=run(178,13,false);
    CHECK([[deaf turnAt:6 branch:@"both"][@"action"] isEqual:@"noSource"]);
    CHECK([[deaf turnAt:6 branch:@"both"][@"cards"] count]==0);
    CHECK(![run(178,13).report[@"branches"][@"open"][@"requestReceived"] boolValue]);
    // Reordering and revisiting settings cannot carry evidence across runs.
    CHECK([run(178).report isEqual:tall.report]);
    auto open=run(0);
    for (NSString *leg in @[@"soundOnly",@"sightOnly",@"both"])
        CHECK([open.report[@"branches"][leg][@"turns"] isEqual:open.report[@"branches"][@"open"][@"turns"]]);
    for (int cm=90;cm<=178;++cm) @autoreleasepool {
        auto trial=run(cm);
        CHECK([trial.report[@"branches"][@"both"][@"requested"] boolValue]==(cm<=142));
        CHECK([final(trial,@"both",@"Mara") isEqual:(cm<=142?@"Atrium":@"Garden")]);
    }
    bool invalid=false;
    try { run(179); } catch (const std::invalid_argument &) { invalid=true; }
    CHECK(invalid);
    CHECK(readFile(str(path))==saved);
    auto parent=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    auto log=[tall saveLogIn:parent];
    auto data=[NSData dataWithContentsOfFile:log];
    NSDictionary *doc=[NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
    CHECK([doc[@"branches"][@"open"][@"turns"] count]==8);
    CHECK([doc[@"branches"][@"both"][@"turns"][7][@"states"][@"Mara"][@"recommendation"] isEqual:@"Garden"]);
    CHECK([NSFileManager.defaultManager removeItemAtPath:parent error:&error]);
    std::cout<<"Verified "<<str(trace.title)<<" against the open table, four branches and 89 heights\n";
}
int main(int argc,const char **argv) {
    try {
        if (argc<2) return 2;
        for (int i=1;i<argc;++i) @autoreleasepool { checkRecording(ns(argv[i])); }
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
