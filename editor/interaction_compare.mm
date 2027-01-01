#import "InteractionComparison.h"
#import "StudioIO.h"
#include <charconv>
#include <iostream>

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

int main(int argc,const char **argv) {
    @autoreleasepool {
        try {
            InteractionSettings s;
            auto out=root()/"images/editor/interactions/logs";
            std::filesystem::path path;
            for (int i=1;i<argc;++i) {
                std::string flag=argv[i];
                if (flag=="--scheduled") s.onRequest=false;
                else if (flag=="--no-trolley") s.trolley=false;
                else if (flag=="--divider-cm" && i+1<argc) s.dividerCm=integer(argv[++i]);
                else if (flag=="--noise-db" && i+1<argc) s.noiseDb=integer(argv[++i]);
                else if (flag=="--out" && i+1<argc) out=argv[++i];
                else if (!flag.empty() && flag.front()!='-' && path.empty()) path=flag;
                else {
                    std::cerr<<"Usage: interaction_compare [beliefs.jsonl] [--divider-cm 0|90..178] "
                        "[--noise-db 0..24] [--scheduled] [--no-trolley] [--out directory]\n";
                    return flag=="--help"?0:2;
                }
            }
            if (path.empty()) path=root()/"editor/examples/Meeting.v1.jsonl";
            NSError *error=nil;
            auto trace=[InteractionTrace read:ns(std::filesystem::absolute(path).string()) error:&error];
            if (!trace) throw std::runtime_error(str(error.localizedDescription));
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
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
}
