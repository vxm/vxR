#import "InteractionComparison.h"
#import "StudioIO.h"
#include <charconv>
#include <iostream>
#include <iomanip>
#include <sstream>

// Offline driver for the same four branches as Interaction Lab. No AppKit,
// renderer or inference dependency. Each invocation creates a new log.
using namespace studio;

static int integer(const std::string &s) {
    int value=0;
    auto end=s.data()+s.size();
    auto r=std::from_chars(s.data(),end,value);
    if (r.ec!=std::errc() || r.ptr!=end) throw std::invalid_argument("Expected an integer.");
    return value;
}

static void study(InteractionTrace *trace,InteractionSettings settings,std::filesystem::path out) {
    out/="timing-"+str(NSUUID.UUID.UUIDString);
    std::ostringstream summary;
    summary<<"mara_ms,bea_ms,ivo_early_ms,nico_early_ms,branch,asked,request_heard,relayed,"
             "request_overlap_ms,relay_overlap_ms,request_reception,relay_reception,Mara,Ivo,Bea,Nico,log\n";
    constexpr MeetingTiming tests[]={{},{750},{1000},{1250},{2250},{250,1250},{250,250,500},
        {250,250,900},{250,250,0,1000},{600},{600,250,500},{250,600},{250,600,0,700}};
    for (const auto &t:tests) @autoreleasepool {
        settings.timing=t;
        auto run=[[InteractionComparison alloc] initWithTrace:trace settings:settings];
        auto file=[run saveLogIn:ns(out.string())];
        for (NSString *branch in @[@"open",@"soundOnly",@"sightOnly",@"both"]) {
            NSDictionary *leg=run.report[@"branches"][branch];
            NSDictionary *ask=leg[@"turns"][4][@"listeners"][@"Bea"];
            NSDictionary *reply=leg[@"turns"][6][@"listeners"][@"Mara"];
            summary<<t.maraMs<<','<<t.beaMs<<','<<t.ivoEarlyMs<<','<<t.nicoEarlyMs<<','<<str(branch)
                   <<','<<[leg[@"requested"] boolValue]<<','<<[leg[@"requestReceived"] boolValue]
                   <<','<<[leg[@"relayed"] boolValue]<<std::fixed<<std::setprecision(4)
                   <<','<<[ask[@"overlap"] doubleValue]/SimulationClock::perMs
                   <<','<<[reply[@"overlap"] doubleValue]/SimulationClock::perMs
                   <<','<<([leg[@"requested"] boolValue]?str(ask[@"reception"]):"notSent")
                   <<','<<([leg[@"relayed"] boolValue]?str(reply[@"reception"]):"notSent");
            for (NSString *name in trace.names) summary<<','<<str(leg[@"turns"][7][@"states"][name][@"recommendation"]);
            summary<<','<<str(file.lastPathComponent)<<'\n';
        }
    }
    writeFile(out/"timing.csv",summary.str());
    std::cout<<"Saved matched timing study in "<<(out/"timing.csv").string()<<'\n';
}

int main(int argc,const char **argv) {
    @autoreleasepool {
        try {
            InteractionSettings s;
            bool sweep=false, custom=false;
            auto out=root()/"images/editor/interactions/logs";
            std::filesystem::path path;
            for (int i=1;i<argc;++i) {
                std::string flag=argv[i];
                if (flag=="--scheduled") s.onRequest=false;
                else if (flag=="--timing-study") sweep=true;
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
                        "  [--timing-study] or [--mara-ms 0..3000] [--bea-ms 0..3000] "
                        "[--ivo-early-ms 0..1000] [--nico-early-ms 0..1000]\n";
                    return flag=="--help"?0:2;
                }
            }
            if (path.empty()) path=root()/"editor/examples/Meeting.v1.jsonl";
            NSError *error=nil;
            auto trace=[InteractionTrace read:ns(std::filesystem::absolute(path).string()) error:&error];
            if (!trace) throw std::runtime_error(str(error.localizedDescription));
            if (sweep && custom) throw std::invalid_argument("Use either the timing study or custom timings.");
            if (sweep) { study(trace,s,out); return 0; }
            auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
            auto log=[run saveLogIn:ns(out.string())];
            std::cout<<s.dividerCm<<" cm, extra noise "<<s.noiseDb<<" dB, "
                     <<(s.trolley?"masked":"unmasked")<<", "<<(s.onRequest?"on request":"scheduled")<<"\n";
            std::cout<<"Branch\tMara asked\tBea relayed\tFinal rule recommendations\n";
            for (NSString *branch in @[@"open",@"soundOnly",@"sightOnly",@"both"]) {
                NSDictionary *summary=run.report[@"branches"][branch];
                NSDictionary *last=[run turnAt:trace.turns.count-1 branch:branch];
                std::cout<<str(branch)<<"\t"<<[summary[@"requested"] boolValue]<<"\t"
                         <<[summary[@"relayed"] boolValue];
                for (NSString *name in trace.names)
                    std::cout<<"\t"<<str(name)<<"="<<str(last[@"states"][name][@"recommendation"]);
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
