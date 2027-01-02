#import "InteractionComparison.h"
#import "InteractionSeries.h"
#import "MeetingAudio.h"
#import "LengthStudy.h"
#import "StudioIO.h"
#include <algorithm>
#include <charconv>
#include <iostream>
#include <iomanip>
#include <sstream>

// Offline driver for the same four branches as Interaction Lab. No AppKit,
// renderer or model service. Each invocation creates a new log.
using namespace studio;

static int integer(const std::string &s) {
    int value=0;
    auto end=s.data()+s.size();
    auto r=std::from_chars(s.data(),end,value);
    if (r.ec!=std::errc() || r.ptr!=end) throw std::invalid_argument("Expected an integer.");
    return value;
}

constexpr ConversationMode modes[]={ConversationMode::rules,ConversationMode::yieldOnly,
    ConversationMode::repeatOnly,ConversationMode::learned,ConversationMode::reactive};

static ConversationMode parsePolicy(const std::string &name) {
    for (auto mode:modes) if (name==str(conversationName(mode))) return mode;
    for (auto mode:{ConversationMode::alwaysYield,ConversationMode::elapsed,ConversationMode::anticipate,ConversationMode::repair})
        if (name==str(conversationName(mode))) return mode;
    throw std::invalid_argument("Expected rules, yield, repeat, learned, reactive, always-yield, elapsed, anticipate or repair.");
}

static FloorIntent parseIntent(const std::string &name) {
    for (auto goal:{FloorIntent::neutral,FloorIntent::protect,FloorIntent::press})
        if (name==str(intentName(goal))) return goal;
    throw std::invalid_argument("Expected neutral, protect or press.");
}

static void study(InteractionTrace *trace,InteractionSettings settings,std::filesystem::path out,bool policies) {
    out/=(policies?"policies-":"timing-")+str(NSUUID.UUID.UUIDString);
    std::ostringstream summary;
    if (policies) summary<<"policy,";
    summary<<"mara_ms,bea_ms,ivo_early_ms,nico_early_ms,branch,asked,request_heard,relayed,"
             "request_overlap_ms,relay_overlap_ms,request_reception,relay_reception,Mara,Ivo,Bea,Nico,";
    if (policies) summary<<"notice_received,repeat_choice,ivo_wait_ms,nico_wait_ms,wait_ms,";
    summary<<"log\n";
    constexpr MeetingTiming tests[]={{},{750},{1000},{1250},{2250},{250,1250},{250,250,500},
        {250,250,900},{250,250,0,1000},{600},{600,250,500},{250,600},{250,600,0,700}};
    struct Counts {
        int asks=0, heard=0, notices=0, atrium=0;
        SimulationClock::Time waited=0;
    };
    Counts totals[std::size(modes)]{};
    for (const auto &t:tests) for (size_t m=0;m<(policies?std::size(modes):1);++m) @autoreleasepool {
        auto mode=policies?modes[m]:settings.policy;
        settings.policy=mode;
        settings.timing=t;
        auto run=[[InteractionComparison alloc] initWithTrace:trace settings:settings];
        auto file=[run saveLogIn:ns(out.string())];
        for (NSString *branch in @[@"open",@"soundOnly",@"sightOnly",@"both"]) {
            NSDictionary *leg=run.report[@"branches"][branch];
            NSDictionary *ask=leg[@"turns"][4][@"listeners"][@"Bea"];
            NSDictionary *reply=leg[@"turns"][6][@"listeners"][@"Mara"];
            if (policies) summary<<str(conversationName(mode))<<',';
            summary<<t.maraMs<<','<<t.beaMs<<','<<t.ivoEarlyMs<<','<<t.nicoEarlyMs<<','<<str(branch)
                   <<','<<int([leg[@"requested"] boolValue])<<','<<int([leg[@"requestReceived"] boolValue])
                   <<','<<int([leg[@"relayed"] boolValue])<<std::fixed<<std::setprecision(4)
                   <<','<<[ask[@"overlap"] doubleValue]/SimulationClock::perMs
                   <<','<<[reply[@"overlap"] doubleValue]/SimulationClock::perMs
                   <<','<<([leg[@"requested"] boolValue]?str(ask[@"reception"]):"notSent")
                   <<','<<([leg[@"relayed"] boolValue]?str(reply[@"reception"]):"notSent");
            for (NSString *name in trace.names) summary<<','<<str(leg[@"turns"][7][@"states"][name][@"recommendation"]);
            if (policies) {
                NSDictionary *byTurn[8]={};
                for (NSDictionary *d in leg[@"decisions"]) byTurn[[d[@"turn"] intValue]-1]=d;
                NSDictionary *mara=leg[@"turns"][7][@"states"][@"Mara"];
                bool notice=[mara[@"sources"] containsObject:@"notice"];
                summary<<','<<notice<<','<<str(byTurn[4][@"choice"]);
                for (int i:{5,7}) summary<<','<<[byTurn[i][@"waited"] doubleValue]/SimulationClock::perMs;
                summary<<','<<[leg[@"waited"] doubleValue]/SimulationClock::perMs;
                if ([branch isEqual:@"both"]) {
                    auto &c=totals[static_cast<int>(mode)];
                    c.asks+=[leg[@"requested"] boolValue];
                    c.heard+=[leg[@"requestReceived"] boolValue];
                    c.notices+=notice;
                    c.atrium+=[mara[@"recommendation"] isEqual:@"Atrium"];
                    c.waited+=[leg[@"waited"] longLongValue];
                }
            }
            summary<<','<<str(file.lastPathComponent)<<'\n';
        }
    }
    auto csv=out/(policies?"policies.csv":"timing.csv");
    writeFile(csv,summary.str());
    if (policies) {
        std::ostringstream table;
        table<<"policy,branch,trials,asks,asks_heard,Mara_has_notice,Mara_Atrium,total_wait_ms\n";
        for (auto mode:modes) {
            const auto &c=totals[static_cast<int>(mode)];
            table<<str(conversationName(mode))<<",both,"<<std::size(tests)<<','<<c.asks<<','<<c.heard
                 <<','<<c.notices<<','<<c.atrium<<','<<std::fixed<<std::setprecision(4)
                 <<double(c.waited)/SimulationClock::perMs<<'\n';
        }
        writeFile(out/"policy-summary.csv",table.str());
        std::cout<<table.str();
    }
    std::cout<<"Saved matched "<<(policies?"policy":"timing")<<" study in "<<csv.string()<<'\n';
}

int main(int argc,const char **argv) {
    @autoreleasepool {
        try {
            InteractionSettings s;
            bool sweep=false, custom=false, policies=false, selected=false;
            bool lengths=false, fixedLengths=false, goals=false;
            bool voices=false;
            bool dividerAB=false;
            NSString *listener=nil;
            auto out=root()/"images/editor/interactions/logs";
            std::filesystem::path path,memory;
            for (int i=1;i<argc;++i) {
                std::string flag=argv[i];
                if (flag=="--scheduled") s.onRequest=false;
                else if (flag=="--timing-study") sweep=true;
                else if (flag=="--policy-study") policies=true;
                else if (flag=="--voices") voices=true;
                else if (flag=="--listen" && i+1<argc) { listener=ns(argv[++i]); voices=true; }
                else if (flag=="--divider-ab") dividerAB=true;
                else if (flag=="--length-study") lengths=true;
                else if (flag=="--ivo-intent" && i+1<argc) { s.intentions.ivo=parseIntent(argv[++i]); goals=true; }
                else if (flag=="--nico-intent" && i+1<argc) { s.intentions.nico=parseIntent(argv[++i]); goals=true; }
                else if (flag=="--request-ms" && i+1<argc) { s.speech.requestMs=integer(argv[++i]); fixedLengths=true; }
                else if (flag=="--relay-ms" && i+1<argc) { s.speech.relayMs=integer(argv[++i]); fixedLengths=true; }
                else if (flag=="--speech-seed" && i+1<argc) s.speech.seed=integer(argv[++i]);
                else if (flag=="--policy" && i+1<argc) { s.policy=parsePolicy(argv[++i]); selected=true; }
                else if (flag=="--memory" && i+1<argc) memory=argv[++i];
                else if (flag=="--mara-ms" && i+1<argc) { s.timing.maraMs=integer(argv[++i]); custom=true; }
                else if (flag=="--bea-ms" && i+1<argc) { s.timing.beaMs=integer(argv[++i]); custom=true; }
                else if (flag=="--ivo-early-ms" && i+1<argc) { s.timing.ivoEarlyMs=integer(argv[++i]); custom=true; }
                else if (flag=="--nico-early-ms" && i+1<argc) { s.timing.nicoEarlyMs=integer(argv[++i]); custom=true; }
                else if (flag=="--no-trolley") s.trolley=false;
                else if (flag=="--divider-cm" && i+1<argc) s.dividerCm=integer(argv[++i]);
                else if (flag=="--noise-db" && i+1<argc) s.noiseDb=integer(argv[++i]);
                else if (flag=="--out" && i+1<argc) out=argv[++i];
                else if (!flag.empty() && flag.front()!='-' && path.empty()) path=flag;
                else {
                    std::cerr<<"Usage: interaction_compare [beliefs.jsonl] [--divider-cm 0|90..178] "
                        "[--noise-db 0..24] [--scheduled] [--no-trolley] [--out directory]\n"
                        "  [--policy rules|yield|repeat|learned|reactive|always-yield|elapsed|anticipate|repair]\n"
                        "  [--ivo-intent neutral|protect|press] [--nico-intent neutral|protect|press] (repair only)\n"
                        "  [--memory series.json] append a distinct speech seed to a repair series\n"
                        "  [--voices] write the simulated meeting as a local WAV and timing log\n"
                        "  [--listen Mara|Ivo|Bea|Nico|all] [--divider-ab] write the same performance at each selected seat\n"
                        "  [--request-ms 700..2100] [--relay-ms 1100..3000] [--speech-seed 0..1000000000]\n"
                        "  [--timing-study | --policy-study | --length-study]\n"
                        "  Custom timing: [--mara-ms 0..3000] [--bea-ms 0..3000] "
                        "[--ivo-early-ms 0..1000] [--nico-early-ms 0..1000]\n";
                    return flag=="--help"?0:2;
                }
            }
            if (path.empty()) path=root()/"editor/examples/Meeting.v1.jsonl";
            if (voices && (sweep || policies || lengths))
                throw std::invalid_argument("--voices requires a single meeting.");
            if (dividerAB && !listener) throw std::invalid_argument("--divider-ab requires --listen.");
            if (!memory.empty() && (s.policy!=ConversationMode::repair || sweep || policies || lengths))
                throw std::invalid_argument("--memory requires one --policy repair meeting.");
            if (goals && s.policy!=ConversationMode::repair)
                throw std::invalid_argument("Private floor intentions apply only to --policy repair.");
            NSError *error=nil;
            auto trace=[InteractionTrace read:ns(std::filesystem::absolute(path).string()) error:&error];
            if (!trace) throw std::runtime_error(str(error.localizedDescription));
            if (listener && ![listener isEqual:@"all"] && ![trace.names containsObject:listener])
                throw std::invalid_argument("Choose --listen Mara, Ivo, Bea, Nico or all.");
            if (lengths && (sweep || policies || selected || fixedLengths))
                throw std::invalid_argument("--length-study sets its own policies and lengths. Custom reaction timings are allowed.");
            if (lengths) { lengthStudy(trace,s,out); return 0; }
            if (policies && (sweep || selected)) throw std::invalid_argument("--policy-study already sweeps all policies and timings.");
            if ((sweep || policies) && custom) throw std::invalid_argument("Use either a study or custom timings.");
            if (sweep || policies) { study(trace,s,out,policies); return 0; }
            auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
            auto log=[run saveLogIn:ns(out.string())];
            if (voices) {
                voice::Cache cache;
                for (int seat=listener?0:-1;seat<(listener?4:0);++seat) {
                    if (listener && ![listener isEqual:@"all"] && ![listener isEqual:trace.names[seat]]) continue;
                    for (int b=0;b<=(dividerAB?1:0);++b) @autoreleasepool {
                        auto dir=out;
                        if (listener) dir/=str(trace.names[seat]);
                        if (dividerAB) dir/=b?"bypass":"divider";
                        voice::Mix audio{};
                        auto folder=voice::prepare(run,log,ns(dir.string()),[]{return false;},audio,{},{seat,bool(b)},&cache);
                        std::cout<<"Audio "<<str(folder)<<"/meeting.wav\n";
                    }
                }
            }
            if (!memory.empty()) {
                auto series=[[InteractionSeries alloc] initWithTrace:trace path:ns(memory.string())];
                auto estimates=[series remember:run log:log];
                std::cout<<"Memory "<<str(series.path)<<"  meeting "<<series.meetings.count<<"\n";
                for (NSDictionary *row in estimates) {
                    std::cout<<str(row[@"seat"])<<" -> "<<str(row[@"actor"])<<"  "
                             <<str(row[@"choice"])<<" ("<<([row[@"updated"] boolValue]?str(row[@"behavior"]):"prior only")<<")";
                    for (NSString *key in @[@"neutral",@"protect",@"press"])
                        std::cout<<"  "<<[row[@"posterior"][key] doubleValue];
                    std::cout<<'\n';
                }
            }
            std::cout<<s.dividerCm<<" cm, extra noise "<<s.noiseDb<<" dB, "
                     <<(s.trolley?"masked":"unmasked")<<", "<<(s.onRequest?"on request":"scheduled")<<"\n";
            std::cout<<"Branch\tMara asked\tBea relayed\tFinal rule recommendations\n";
            for (NSString *branch in @[@"open",@"soundOnly",@"sightOnly",@"both"]) {
                NSDictionary *summary=run.report[@"branches"][branch];
                NSDictionary *last=[run turnAt:trace.turns.count-1 branch:branch];
                std::cout<<str(branch)<<"\t"<<int([summary[@"requested"] boolValue])<<"\t"
                         <<int([summary[@"relayed"] boolValue]);
                for (NSString *name in trace.names)
                    std::cout<<"\t"<<str(name)<<"="<<str(last[@"states"][name][@"recommendation"]);
                std::cout<<'\n';
            }
            NSDictionary *both=run.report[@"branches"][@"both"];
            if (s.policy==ConversationMode::repair) {
                NSDictionary *control=run.report[@"anticipationControl"];
                std::cout<<"Mara before and after repair  "
                         <<str(control[@"turns"][7][@"states"][@"Mara"][@"recommendation"])<<" -> "
                         <<str(both[@"turns"][7][@"states"][@"Mara"][@"recommendation"])<<'\n';
                for (NSDictionary *r in both[@"repairs"]) {
                    NSString *name=r[@"seat"];
                    std::cout<<str(name)<<" ("<<str(run.report[@"settings"][@"intentions"][name])<<") "<<str(r[@"reason"]);
                    if ([r[@"returned"] boolValue])
                        std::cout<<"  pause "<<([r[@"resumedAt"] doubleValue]-[r[@"stoppedAt"] doubleValue])/SimulationClock::perMs<<" ms";
                    std::cout<<'\n';
                }
            }
            if (s.policy==ConversationMode::repair) {
                std::cout<<"Observer -> speaker    inferred goal    P(neutral, protect, press)\n";
                for (NSDictionary *e in both[@"inferences"]) {
                    std::cout<<str(e[@"seat"])<<" -> "<<str(e[@"actor"])<<"    "<<str(e[@"choice"]);
                    for (NSString *key in @[@"neutral",@"protect",@"press"])
                        std::cout<<"    "<<[e[@"probabilities"][key] doubleValue];
                    std::cout<<'\n';
                }
            }
            if (run.report[@"yieldControl"]!=NSNull.null) {
                NSDictionary *reference=run.report[@"yieldControl"];
                auto end=[](NSDictionary *branch) {
                    long long last=0;
                    for (NSDictionary *turn in branch[@"turns"]) last=std::max(last,[turn[@"end"] longLongValue]);
                    return last;
                };
                std::cout<<"Against always yielding, "<<double(end(reference)-end(both))/SimulationClock::perMs
                         <<" ms saved, Mara "<<str(reference[@"turns"][7][@"states"][@"Mara"][@"recommendation"])
                         <<" -> "<<str(both[@"turns"][7][@"states"][@"Mara"][@"recommendation"])<<'\n';
            }
            std::cout<<"Mara with both senses, rules "
                     <<str(run.report[@"policyControl"][@"turns"][7][@"states"][@"Mara"][@"recommendation"])
                     <<", "<<str(conversationName(s.policy))<<" "
                     <<str(both[@"turns"][7][@"states"][@"Mara"][@"recommendation"])<<'\n';
            for (NSDictionary *d in both[@"decisions"]) {
                std::cout<<str(d[@"seat"])<<" ("<<str(d[@"controller"])<<") "<<str(d[@"choice"]);
                if ([d[@"waited"] longLongValue]) std::cout<<" "<<[d[@"waited"] doubleValue]/SimulationClock::perMs<<" ms";
                if (d[@"score"]!=NSNull.null) std::cout<<" score "<<[d[@"score"] doubleValue];
                NSDictionary *last=[d[@"endingChecks"] lastObject];
                if (last) std::cout<<" last ending score "<<[last[@"score"] doubleValue]
                                   <<" after "<<[d[@"endingChecks"] count]<<" checks";
                std::cout<<'\n';
            }
            std::cout<<"Log "<<str(log)<<'\n';
            for (int i:{4,6}) {
                NSDictionary *turn=[run turnAt:i branch:@"both"];
                NSDictionary *hear=turn[@"listeners"][i==4?@"Bea":@"Mara"];
                std::cout<<str(turn[@"speaker"])<<" "<<str(turn[@"action"])<<" at tick "
                         <<SimulationClock::tick([turn[@"start"] longLongValue])<<", "
                         <<str(hear[@"reception"])<<", "<<[hear[@"overlap"] doubleValue]/SimulationClock::perMs
                         <<" ms overlap at "<<(i==4?"Bea":"Mara")<<"\n";
            }
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
}
