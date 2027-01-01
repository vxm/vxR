#import "LengthStudy.h"
#import "StudioIO.h"
#include <algorithm>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>

namespace studio {
namespace {
using Time=SimulationClock::Time;
double ms(Time units) { return double(units)/SimulationClock::perMs; }

struct Totals {
    int trials=0, asks=0, heard=0, relays=0, notices=0, lost=0, atrium=0;
    int decisions=0, checks=0, early=0, falseEarly=0, interrupted=0;
    Time waited=0, ended=0, saved=0;
};
}

void lengthStudy(InteractionTrace *trace,InteractionSettings settings,const std::filesystem::path &out) {
    constexpr ConversationMode modes[]={ConversationMode::alwaysYield,ConversationMode::elapsed,ConversationMode::anticipate};
    Totals totals[std::size(modes)]{};
    const int base=settings.speech.seed;
    if (base<0 || base>1'000'000'000) throw std::invalid_argument("Expected a speech seed in 0–1000000000.");
    const auto folder=out/("length-"+str(NSUUID.UUID.UUIDString));
    std::ostringstream rows;
    rows<<"policy,branch,request_ms,relay_ms,seed,asked,request_heard,relayed,notice_received,notice_lost,"
          "Mara,Ivo,Bea,Nico,floor_decisions,ending_checks,early_starts,false_early_starts,interrupted_receptions,"
          "request_overlap_ms,relay_overlap_ms,wait_ms,meeting_ms,saved_ms,log\n"
        <<std::fixed<<std::setprecision(4);
    // Keep a given pair of utterances and all other inputs fixed across
    // policies. Only the first policy's outcomes are retained for matching.
    int trial=0;
    for (int request:{700,1000,1200,1550,2100}) for (int relay:{1100,1600,2000,2350,3000})
    for (int repeat=0;repeat<3;++repeat) {
        const int seed=(base+trial++)%1'000'000'001;
        settings.speech={request,relay,seed};
        Time referenceEnd=0;
        bool referenceNotice=false;
        for (size_t i=0;i<std::size(modes);++i) @autoreleasepool {
            settings.policy=modes[i];
            auto run=[[InteractionComparison alloc] initWithTrace:trace settings:settings];
            auto log=[run saveLogIn:ns(folder.string())];
            NSDictionary *leg=run.report[@"branches"][@"both"];
            NSArray *turns=leg[@"turns"];
            NSDictionary *final=turns.lastObject[@"states"];
            const bool ask=[leg[@"requested"] boolValue], heard=[leg[@"requestReceived"] boolValue];
            const bool sent=[leg[@"relayed"] boolValue], notice=[final[@"Mara"][@"sources"] containsObject:@"notice"];
            const Time wait=[leg[@"waited"] longLongValue];
            Time end=0;
            int decisions=0, checks=0, early=0, falseEarly=0, interrupted=0;
            for (NSDictionary *d in leg[@"decisions"]) if ([d[@"kind"] isEqual:@"floor"]) {
                ++decisions;
                checks+=[d[@"endingChecks"] count];
                if ([d[@"choice"] isEqual:@"anticipate"]) {
                    ++early;
                    NSDictionary *last=[d[@"endingChecks"] lastObject];
                    falseEarly+=![last[@"endedWithinHorizon"] boolValue];
                }
            }
            for (NSDictionary *turn in turns) {
                // An interrupted speaker can finish after the incoming one.
                end=std::max<Time>(end,[turn[@"end"] longLongValue]);
                for (NSDictionary *ear in [turn[@"listeners"] allValues])
                    interrupted+=[ear[@"reception"] isEqual:@"interrupted"];
            }
            if (i==0) { referenceEnd=end; referenceNotice=notice; }
            const bool lost=referenceNotice && !notice;
            const Time saved=referenceEnd-end;
            auto &t=totals[i];
            ++t.trials;
            t.asks+=ask; t.heard+=heard; t.relays+=sent; t.notices+=notice; t.lost+=lost;
            t.atrium+=[final[@"Mara"][@"recommendation"] isEqual:@"Atrium"];
            t.decisions+=decisions; t.checks+=checks; t.early+=early; t.falseEarly+=falseEarly;
            t.interrupted+=interrupted;
            t.waited+=wait; t.ended+=end; t.saved+=saved;
            rows<<str(conversationName(modes[i]))<<",both,"<<request<<','<<relay<<','<<seed
                <<','<<ask<<','<<heard<<','<<sent<<','<<notice<<','<<lost;
            for (NSString *name in trace.names) rows<<','<<str(final[name][@"recommendation"]);
            rows<<','<<decisions<<','<<checks<<','<<early<<','<<falseEarly<<','<<interrupted
                <<','<<ms([turns[4][@"listeners"][@"Bea"][@"overlap"] longLongValue])
                <<','<<ms([turns[6][@"listeners"][@"Mara"][@"overlap"] longLongValue])
                <<','<<ms(wait)<<','<<ms(end)<<','<<ms(saved)<<','<<str(log.lastPathComponent)<<'\n';
        }
    }
    std::ostringstream table;
    table<<"policy,branch,trials,asks,asks_heard,relays,Mara_has_notice,notices_lost,Mara_Atrium,"
           "floor_decisions,ending_checks,early_starts,false_early_starts,interrupted_receptions,"
           "total_wait_ms,total_meeting_ms,total_saved_ms,mean_saved_ms\n"<<std::fixed<<std::setprecision(4);
    for (size_t i=0;i<std::size(modes);++i) {
        const auto &t=totals[i];
        table<<str(conversationName(modes[i]))<<",both,"<<t.trials<<','<<t.asks<<','<<t.heard<<','<<t.relays
             <<','<<t.notices<<','<<t.lost<<','<<t.atrium<<','<<t.decisions<<','<<t.checks<<','<<t.early
             <<','<<t.falseEarly<<','<<t.interrupted<<','<<ms(t.waited)<<','<<ms(t.ended)
             <<','<<ms(t.saved)<<','<<ms(t.saved)/t.trials<<'\n';
    }
    writeFile(folder/"length.csv",rows.str());
    writeFile(folder/"length-summary.csv",table.str());
    std::cout<<table.str()<<"Saved matched length study in "<<(folder/"length.csv").string()<<'\n';
}
} // namespace studio
