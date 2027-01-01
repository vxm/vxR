// Independent synthetic pairs only. Neither training nor validation reads
// meeting recordings, starts another process, or uses a graphics context.
#include "ConversationPolicy.h"
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace studio::conversation;
using namespace studio::conversation::detail;

constexpr int trainCount=12288, testCount=4096, epochs=24;
constexpr std::uint64_t trainSeed=314159, testSeed=618033;
struct Draw {
    std::mt19937_64 rng;
    explicit Draw(std::uint64_t seed):rng(seed) {}
    double uniform() { return double(rng()>>11)*0x1p-53; }
    double range(double a,double b) { return a+(b-a)*uniform(); }
    bool chance(double p) { return uniform()<p; }
};

struct Pair { Input x; bool eligible; double gain; };

Pair floorPair(Draw &d) {
    const double estimate=d.range(.75,2.5), duration=estimate*d.range(.94,1.06);
    const double elapsed=estimate*d.range(0,1.15);
    const bool audible=d.chance(.8) && elapsed<duration, visible=d.chance(.65) && elapsed<duration;
    // Counterfactual at a different listener. Their SNR, competing
    // level, timing offset and the true duration stay hidden from the actor.
    const double voice=d.range(0,23), competing=d.range(3,23), offset=d.range(-.008,.008);
    const double otherDuration=d.range(.7,2.5);
    auto clear=[&](double wait) {
        const double start=elapsed+offset+wait;
        const double overlap=std::max(0.,std::min(duration,start+otherDuration)-std::max(0.,start));
        const double snr=voice-10*std::log10(1+std::pow(10.,competing/10));
        return voice>=6 && (snr>=6 || overlap<=.2*duration);
    };
    // Fixed resumption cost plus a per-second delay charge.
    const double wait=std::max(0.,duration-elapsed)+1./120;
    const bool eligible=audible || visible;
    const double gain=eligible?int(clear(wait))-int(clear(0))-.06-.08*wait:-.06;
    return {floorInput(audible,visible,elapsed,estimate),eligible,gain};
}

Pair repeatPair(Draw &d) {
    // Synthetic channel quality induces correlation between past receptions
    // and the chance that a new question and reply will both arrive.
    const double q=d.uniform();
    const int history=2+int(6*d.uniform());
    int hits=0;
    for (int i=0;i<history;++i) hits+=d.chance(q);
    const double recent=double(1+hits)/(history+2);
    const bool detected=d.chance(.70), visible=d.chance(.55), understood=detected && d.chance(q);
    const bool eligible=(detected || visible) && !understood;
    const bool answered=d.chance(q) && d.chance(.85) && d.chance(q);
    // A useful recovery is worth one. The time/effort cost applies even
    // if the question goes unanswered or is unnecessary.
    return {repeatInput(detected,visible,understood,recent),eligible,double(eligible && answered)-.12};
}

using Generator=Pair(*)(Draw &);
Weights fit(const char *name,Generator generate,std::uint64_t seed,FILE *log) {
    Draw d(seed);
    Weights w{},m{},v{};
    for (double &value:w) value=d.range(-.55,.55);
    std::vector<Pair> rows;
    for (int i=0;i<trainCount;++i) {
        auto r=generate(d);
        rows.push_back(r);
        if (log) std::fprintf(log,R"({"event":"training_pair","head":"%s","case":%d,"x":[%.17g,%.17g,%.17g,%.17g],"eligible":%d,"net_gain":%.17g})" "\n",
            name,i,r.x[0],r.x[1],r.x[2],r.x[3],int(r.eligible),r.gain);
    }
    double beta1=1,beta2=1;
    constexpr int batch=64;
    static_assert(trainCount%batch==0);
    for (int epoch=0;epoch<epochs;++epoch) {
        for (int i=trainCount;i>1;--i) std::swap(rows[i-1],rows[int(i*d.uniform())]);
        for (int first=0;first<trainCount;first+=batch) {
            Weights g{};
            for (int i=first;i<first+batch;++i) {
                const auto &r=rows[i];
                Hidden h;
                const double p=forward(w,r.x,h);
                // Signed paired advantage supplies the class and its magnitude
                // weights binary cross-entropy. Adam updates the two layers.
                const double err=(p-double(r.gain>0))*std::abs(r.gain)/batch;
                g.back()+=err;
                for (unsigned j=0;j<h.size();++j) {
                    g[25+j]+=h[j]*err;
                    const double delta=err*w[25+j]*(1-h[j]*h[j]);
                    g[5*j+4]+=delta;
                    for (unsigned k=0;k<r.x.size();++k) g[5*j+k]+=delta*r.x[k];
                }
            }
            beta1*=.9; beta2*=.999;
            for (unsigned k=0;k<w.size();++k) {
                m[k]=.9*m[k]+.1*g[k];
                v[k]=.999*v[k]+.001*g[k]*g[k];
                w[k]-=.012*(m[k]/(1-beta1))/(std::sqrt(v[k]/(1-beta2))+1.e-8);
            }
        }
    }
    return w;
}

bool verify(const char *name,Generator generate,const Weights &w,std::uint64_t seed,FILE *log,FILE *output) {
    Draw d(seed);
    int eligible=0,acted=0,benefited=0,opportunities=0;
    double reactive=0,learned=0;
    for (int i=0;i<testCount;++i) {
        auto r=generate(d);
        const Decision choice=r.eligible?predict(w,r.x):Decision{};
        if (!std::isfinite(choice.score)) throw std::runtime_error("Invalid policy score.");
        eligible+=r.eligible;
        acted+=choice.act;
        benefited+=choice.act && r.gain>0;
        opportunities+=r.gain>0;
        if (r.eligible) reactive+=r.gain;
        if (choice.act) learned+=r.gain;
        if (log) std::fprintf(log,R"({"event":"test_pair","head":"%s","case":%d,"x":[%.17g,%.17g,%.17g,%.17g],"eligible":%d,"net_gain":%.17g,"score":%.17g,"act":%d})" "\n",
            name,i,r.x[0],r.x[1],r.x[2],r.x[3],int(r.eligible),r.gain,choice.score,int(choice.act));
    }
    const auto summary=[&](FILE *stream) {
        std::fprintf(stream,R"({"head":"%s","test_seed":%llu,"cases":%d,"eligible":%d,"actions":%d,"beneficial_actions":%d,"opportunities":%d,"net_per_case":%.10g,"reactive_net_per_case":%.10g})" "\n",
            name,static_cast<unsigned long long>(seed),testCount,eligible,acted,benefited,opportunities,learned/testCount,reactive/testCount);
    };
    summary(output);
    if (log) summary(log);
    return learned>0 && learned>reactive && acted>0 && acted<eligible;
}

void emit(const char *name,const Weights &w) {
    std::cout<<"inline constexpr std::array<double,31> "<<name<<"{\n"<<std::setprecision(17);
    for (unsigned i=0;i<w.size();++i) {
        if (i%5==0) std::cout<<"    ";
        std::cout<<w[i]<<(i+1==w.size()?"\n};\n":i%5==4?",\n":", ");
    }
}
} // namespace

int main(int argc,char **argv) {
    try {
        bool train=argc>1 && std::string(argv[1])=="--train";
        if ((argc!=2 && !(argc==4 && std::string(argv[2])=="--log")) ||
            (!train && std::string(argv[1])!="--verify")) {
            std::cerr<<"usage: train_conversation --train|--verify [--log new.jsonl]\n";
            return 2;
        }
        std::unique_ptr<FILE,decltype(&std::fclose)> log(argc==4?std::fopen(argv[3],"wbx"):nullptr,&std::fclose);
        if (argc==4 && !log) throw std::runtime_error("Cannot create fresh log.");
        if (log) std::fprintf(log.get(),R"({"event":"session","training":%d,"train_seed":%llu,"pairs_per_head":%d,"epochs":%d})" "\n",
            int(train),static_cast<unsigned long long>(trainSeed),trainCount,epochs);
        const Weights floor=train?fit("yield",floorPair,trainSeed,log.get()):weights::floor;
        const Weights repeat=train?fit("repeat",repeatPair,trainSeed+1,log.get()):weights::repeat;
        const bool floorOK=verify("yield",floorPair,floor,testSeed,log.get(),train?stderr:stdout);
        const bool repeatOK=verify("repeat",repeatPair,repeat,testSeed+1,log.get(),train?stderr:stdout);
        if (log && (std::fflush(log.get())!=0 || std::ferror(log.get()))) throw std::runtime_error("Failed writing log.");
        if (!floorOK || !repeatOK) return 1;
        if (train) {
            std::cout<<"#pragma once\n// Generated by train_conversation --train\n#include <array>\n\nnamespace studio::conversation::weights {\n";
            emit("floor",floor);
            emit("repeat",repeat);
            std::cout<<"} // namespace studio::conversation::weights\n";
        }
        return std::cout.good()?0:1;
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
