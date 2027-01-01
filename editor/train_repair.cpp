// Offline post-onset training. Each synthetic voice produces at most
// one attempted handoff with a succession of checks while both speak.
#include "RepairPolicy.h"
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace studio;
using namespace studio::repair::detail;
constexpr int trainCount=32768, testCount=65536, epochs=24;
constexpr unsigned trainSeed=2400000000u, testSeed=2600000000u;
constexpr int horizon=150;
constexpr double threshold=.5;

struct Example {
    Input x;
    unsigned seed;
    int overlap, remaining;
    bool continues() const { return remaining>horizon; }
};

std::vector<Example> generate(unsigned seed,int count,FILE *log) {
    std::mt19937 rng(seed);
    auto draw=[&](int n){return int((std::uint64_t(rng())*n)>>32);};
    std::vector<Example> rows;
    for (int i=0;i<count;++i) {
        const unsigned id=seed+i;
        const bool request=draw(2);
        const int duration=request?700+draw(1401):1100+draw(1901);
        const int channel=draw(4);
        const bool voice=channel!=0, visible=channel!=1;
        const bool audible=voice && (!visible || draw(2));
        const int lag=visible?1+draw(14):0;
        auto see=[&](int t,bool a) {
            return ending::observe(duration,a?(t-lag)*.001:-1.,visible?t*.001:-1.,id);
        };
        double previous=0;
        for (int t=850+draw(50);t<duration;t+=50) {
            const auto entry=see(t,voice);
            const double score=ending::predict(voice,visible,t*.001,request?1.2:2.,entry);
            if (previous>=.8 && score>=.98 && score>=previous) {
                for (int wait=100;t+wait<duration;wait+=50) {
                    const auto now=see(t+wait,audible);
                    const auto x=features(audible,visible,wait*.001,entry,now);
                    rows.push_back({x,id,wait,duration-t-wait});
                    if (log) std::fprintf(log,R"({"event":"observation","seed":%u,"entry_ms":%d,"duration_ms":%d,"lag_ms":%d,"overlap_ms":%d,"features":[%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g],"continues":%d})" "\n",
                        id,t,duration,lag,wait,x[0],x[1],x[2],x[3],x[4],x[5],x[6],x[7],x[8],int(rows.back().continues()));
                }
                break;
            }
            previous=score;
        }
    }
    return rows;
}

// Logistic regression with binary cross-entropy and Adam.
Weights fit(std::vector<Example> rows) {
    Weights w{},m{},v{};
    std::mt19937 rng(361);
    double beta1=1,beta2=1;
    for (int epoch=0;epoch<epochs;++epoch) {
        for (size_t i=rows.size();i>1;--i) std::swap(rows[i-1],rows[(std::uint64_t(rng())*i)>>32]);
        for (size_t start=0;start<rows.size();start+=64) {
            const size_t end=std::min(start+64,rows.size());
            Weights g{};
            for (size_t i=start;i<end;++i) {
                const auto &r=rows[i];
                const double err=(forward(w,r.x)-double(r.continues()))/double(end-start);
                for (size_t k=0;k<w.size();++k) g[k]+=err*r.x[k];
            }
            beta1*=.9; beta2*=.999;
            for (size_t k=0;k<w.size();++k) {
                m[k]=.9*m[k]+.1*g[k];
                v[k]=.999*v[k]+.001*g[k]*g[k];
                w[k]-=.03*(m[k]/(1.-beta1))/(std::sqrt(v[k]/(1.-beta2))+1.e-8);
            }
        }
    }
    return w;
}

void checkMasking() {
    const ending::Cues entry{.8,.8,.8}, now{.2,.25,.3};
    const ending::Cues voice{.2,.25,0.}, mouth{0.,0.,.3};
    if (repair::predict(false,false,.1,entry,now)!=0 ||
        repair::predict(true,true,0.,entry,now)!=0 ||
        repair::predict(true,false,.1,entry,now)!=repair::predict(true,false,.1,{.8,.8,0.},voice) ||
        repair::predict(false,true,.1,entry,now)!=repair::predict(false,true,.1,{0.,0.,.8},mouth))
        throw std::runtime_error("Unavailable signal reached a prediction.");
}

bool verify(const Weights &w,FILE *log,FILE *out) {
    checkMasking();
    const auto rows=generate(testSeed,testCount,log);
    int contacts=0,longOverlap=0,caught=0,falseAlarm=0,late=0,prompt=0;
    unsigned last=0;
    bool recognized=false;
    double loss=0.;
    for (const auto &r:rows) {
        const double p=forward(w,r.x);
        if (!(p>=0 && p<=1)) throw std::runtime_error("Invalid prediction.");
        loss+=(p-r.continues())*(p-r.continues());
        if (last!=r.seed) {
            last=r.seed;
            recognized=false;
            ++contacts;
            longOverlap+=r.continues();
        }
        const bool first=!recognized && p>=threshold;
        if (first) {
            recognized=true;
            caught+=r.continues();
            prompt+=r.continues() && r.overlap<=150;
            falseAlarm+=r.remaining+r.overlap<=250;
            late+=!r.continues() && r.remaining+r.overlap>250;
        }
        if (log) std::fprintf(log,R"({"event":"prediction","seed":%u,"overlap_ms":%d,"score":%.17g,"first_detection":%d})" "\n",
                              r.seed,r.overlap,p,int(first));
    }
    for (FILE *s:{out,log}) if (s) std::fprintf(s,R"({"event":"summary","test_seed":%u,"voices":%d,"observations":%zu,"active_at_100ms":%d,"longer_than_250ms":%d,"threshold":%.3g,"early_detections":%d,"early_by_150ms":%d,"late_detections":%d,"false_detections":%d,"brier":%.10g})" "\n",
        testSeed,testCount,rows.size(),contacts,longOverlap,threshold,caught,prompt,late,falseAlarm,loss/rows.size());
    return longOverlap>0 && prompt>longOverlap/2 && falseAlarm*100<contacts-longOverlap;
}
} // namespace

int main(int argc,char **argv) {
    try {
        const bool train=argc>1 && std::string(argv[1])=="--train";
        if ((argc!=2 && !(argc==4 && std::string(argv[2])=="--log")) ||
            (!train && std::string(argv[1])!="--verify")) {
            std::cerr<<"usage: train_repair --train|--verify [--log new.jsonl]\n";
            return 2;
        }
        std::unique_ptr<FILE,decltype(&std::fclose)> log(argc==4?std::fopen(argv[3],"wbx"):nullptr,&std::fclose);
        if (argc==4 && !log) throw std::runtime_error("Cannot create fresh log.");
        if (log) std::fprintf(log.get(),R"({"event":"session","training":%d,"train_seed":%u,"train_count":%d,"epochs":%d,"test_seed":%u,"horizon_ms":%d})" "\n",
                             int(train),trainSeed,trainCount,epochs,testSeed,horizon);
        const Weights w=train?fit(generate(trainSeed,trainCount,log.get())):repair::weights::continuation;
        const bool ok=verify(w,log.get(),train?stderr:stdout);
        if (log && (std::fflush(log.get())!=0 || std::ferror(log.get()))) throw std::runtime_error("Failed writing log.");
        if (!ok) return 1;
        if (train) {
            std::cout<<"#pragma once\n// Generated by train_repair --train\n#include <array>\n\nnamespace studio::repair::weights {\n"
                     <<"inline constexpr std::array<double,9> continuation{\n"<<std::setprecision(17);
            for (double x:w) std::cout<<"    "<<x<<",\n";
            std::cout<<"};\n} // namespace studio::repair::weights\n";
        }
        return std::cout.good()?0:1;
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
