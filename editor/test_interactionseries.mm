#import "InteractionSeries.h"
#import "StudioIO.h"
#include <iostream>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

template<class F> void rejects(F f) {
    try { f(); } catch (const std::exception &) { return; }
    throw std::runtime_error("Unexpectedly accepted invalid memory operation.");
}

static void test(InteractionTrace *trace,NSString *folder) {
    auto path=[folder stringByAppendingPathComponent:@"memory/history.json"];
    auto load=[&]{ return [[InteractionSeries alloc] initWithTrace:trace path:path]; };
    auto series=load(), stale=load();
    CHECK(!series.meetings.count && ![series beliefsForObserver:@"Mara" afterMeetings:0].count);
    InteractionSettings s{142,0,true,true,{600,250,500,1000},ConversationMode::repair,
                          {2100,3000,216000012},{FloorIntent::neutral,FloorIntent::protect}};
    auto record=[&](InteractionSeries *history) {
        auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
        auto snapshot=[run sampleAtTick:0 branch:@"both"];
        auto file=[run saveLogIn:folder];
        auto result=[history remember:run log:file];
        CHECK([[run sampleAtTick:0 branch:@"both"] isEqual:snapshot]);
        CHECK([run.report isEqual:[[InteractionComparison alloc] initWithTrace:trace settings:s].report]);
        CHECK(result.count==6);
        return result;
    };
    record(series);
    auto first=[series beliefsForObserver:@"Mara" afterMeetings:1];
    CHECK(first.count==2 && [first[@"Ivo"][@"neutral"] doubleValue]>.95);
    auto ivo=[series beliefsForObserver:@"Ivo" afterMeetings:1];
    CHECK(ivo.count==1 && ivo[@"Nico"] && !ivo[@"Ivo"]);
    rejects([&]{ [series beliefsForObserver:@"unknown" afterMeetings:0]; });
    rejects([&]{ [series beliefsForObserver:@"Bea" afterMeetings:2]; });
    auto original=readFile(str(path));
    s.intentions.ivo=FloorIntent::protect;
    rejects([&]{ record(series); }); // another setting for this seed is a counterfactual
    s.speech.seed=216000077;
    rejects([&]{ record(stale); });
    CHECK(!stale.meetings.count && series.meetings.count==1 && readFile(str(path))==original);
    s.intentions.ivo=FloorIntent::neutral;
    record(series);
    auto resumed=load();
    CHECK([resumed.meetings isEqual:series.meetings]);
    CHECK([[resumed beliefsForObserver:@"Mara" afterMeetings:1] isEqual:first]);
    CHECK([[resumed beliefsForObserver:@"Mara" afterMeetings:2][@"Ivo"][@"neutral"] doubleValue]>.99);
    s.speech.seed=216000086;
    record(resumed);
    CHECK(load().meetings.count==3);
    s.speech.seed=216000161;
    rejects([&]{ record(series); }); // an active writer extended the series
    s.policy=ConversationMode::rules;
    s.intentions={};
    rejects([&]{ record(resumed); });
    CHECK(resumed.meetings.count==3);
    // Rebuilding from local evidence catches corrupt diagnostics. It must
    // not rewrite the file, import votes or merge two observers' histories.
    auto good=[NSData dataWithContentsOfFile:path];
    for (NSString *field in @[@"seed",@"seat",@"bin",@"posterior",@"recording"]) {
        NSMutableDictionary *doc=[NSJSONSerialization JSONObjectWithData:good options:NSJSONReadingMutableContainers error:nil];
        NSMutableDictionary *m=doc[@"meetings"][1];
        NSMutableDictionary *row=m[@"estimates"][0];
        if ([field isEqual:@"seed"]) m[field]=doc[@"meetings"][0][field];
        else if ([field isEqual:@"seat"]) row[field]=row[@"actor"];
        else if ([field isEqual:@"bin"]) row[field]=@99;
        else if ([field isEqual:@"recording"]) doc[field]=@"other";
        else row[field][@"neutral"]=@0;
        auto bad=[NSJSONSerialization dataWithJSONObject:doc options:0 error:nil];
        CHECK([bad writeToFile:path atomically:YES]);
        rejects(load);
        CHECK([bad isEqualToData:[NSData dataWithContentsOfFile:path]]);
    }
}

int main(int argc,char **argv) {
    @autoreleasepool {
        auto parent=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        try {
            CHECK(argc==2);
            auto trace=[InteractionTrace read:ns(argv[1]) error:nil];
            CHECK(trace);
            test(trace,parent);
            std::cout<<"Meeting memory survived reload, rejected stale writes and kept observer histories separate\n";
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
        [NSFileManager.defaultManager removeItemAtPath:parent error:nil];
    }
}
