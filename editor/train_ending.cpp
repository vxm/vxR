// Two binary classifiers trained on the same independently generated
// speech prefixes. The control only sees time and channel availability.
#include "EndingPolicy.h"
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace studio::ending;
using namespace studio::ending::detail;
constexpr int trainCount=24576, testCount=8192, epochs=24, batch=64;
constexpr unsigned trainSeed=2100000000u, testSeed=2200000000u;
static_assert(trainCount%batch==0);
struct Example { Input x; bool soon; };

std::vector<Example> examples(unsigned seed,int count,FILE *log) {
    std::mt19937 rng(seed);
    auto pick=[&](int n){ return int((std::uint64_t(rng())*n)>>32); };
    std::vector<Example> rows;
    rows.reserve(count);
    for (int i=0;i<count;++i) {
        const bool request=pick(2);
        const int expected=request?1200:2000;
        const int duration=request?700+pick(1401):1100+pick(1901);
        const int elapsed=pick(duration);
        const int channel=pick(4);
        const bool visible=channel!=0;
        const int lag=visible?1+pick(14):0;
        const bool audible=channel!=1 && elapsed>=lag;
        const unsigned voiceSeed=seed+i;
        const Cues c=observe(duration,audible?(elapsed-lag)*.001:-1.,visible?elapsed*.001:-1.,voiceSeed);
        rows.push_back({features(audible,visible,elapsed*.001,expected*.001,c),duration-elapsed<=200});
        if (log) std::fprintf(log,R"({"event":"prefix","seed":%u,"expected_ms":%d,"elapsed_ms":%d,"audible":%d,"visible":%d,"lag_ms":%d,"pitch_drop":%.17g,"slowing":%.17g,"mouth_closing":%.17g,"duration_ms":%d,"soon":%d})" "\n",
            voiceSeed,expected,elapsed,int(audible),int(visible),lag,c.pitchDrop,c.slowing,c.mouthClosing,
            duration,int(rows.back().soon));
    }
    return rows;
}

Weights fit(std::vector<Example> rows,bool cues) {
    std::mt19937 rng(749);
    Weights w{},m{},v{};
    for (double &value:w) value=double(rng())*0x1p-32-.5;
    if (!cues) for (auto &r:rows) std::fill(r.x.begin()+4,r.x.end(),0.);
    double beta1=1,beta2=1;
    for (int epoch=0;epoch<epochs;++epoch) {
        for (int i=trainCount;i>1;--i) std::swap(rows[i-1],rows[(std::uint64_t(rng())*i)>>32]);
        for (int first=0;first<trainCount;first+=batch) {
            Weights g{};
            for (int i=first;i<first+batch;++i) {
                const auto &r=rows[i];
                Hidden h;
                const double error=(forward(w,r.x,h)-double(r.soon))/batch;
                g.back()+=error;
                for (unsigned j=0;j<h.size();++j) {
                    g[48+j]+=h[j]*error;
                    const double d=error*w[48+j]*(1.-h[j]*h[j]);
                    g[8*j+7]+=d;
                    for (unsigned k=0;k<r.x.size();++k) g[8*j+k]+=d*r.x[k];
                }
            }
            beta1*=.9; beta2*=.999;
            for (unsigned k=0;k<w.size();++k) {
                m[k]=.9*m[k]+.1*g[k];
                v[k]=.999*v[k]+.001*g[k]*g[k];
                w[k]-=.01*(m[k]/(1.-beta1))/(std::sqrt(v[k]/(1.-beta2))+1.e-8);
            }
        }
    }
    return w;
}

struct Metrics {
    int positives=0,correct=0,hits=0,falseAlarms=0;
    double squared=0;
    void add(double score,bool soon) {
        if (!(score>=0 && score<=1)) throw std::runtime_error("Invalid score.");
        positives+=soon;
        correct+=((score>=.5)==soon);
        hits+=score>=.8 && soon;
        falseAlarms+=score>=.8 && !soon;
        squared+=(score-double(soon))*(score-double(soon));
    }
    void write(FILE *stream,const char *name) const {
        std::fprintf(stream,R"({"event":"summary","model":"%s","test_seed":%u,"cases":%d,"positives":%d,"correct_at_05":%d,"hits_at_08":%d,"false_alarms_at_08":%d,"brier":%.10g})" "\n",
            name,testSeed,testCount,positives,correct,hits,falseAlarms,squared/testCount);
    }
};

void checkPrefixes() {
    // Before either terminal gesture begins, changing a future stop alone
    // cannot distinguish two otherwise identical performances.
    for (unsigned seed=2300000000u;seed<2300000064u;++seed) {
        const Cues early=observe(1000,.535,.546,seed);
        const Cues longLine=observe(2100,.535,.546,seed);
        const Cues a=observe(1000,.535,-1.,seed);
        const Cues v=observe(1000,-1.,.546,seed);
        if (early.pitchDrop!=longLine.pitchDrop || early.slowing!=longLine.slowing ||
            early.mouthClosing!=longLine.mouthClosing ||
            a.pitchDrop!=early.pitchDrop || a.slowing!=early.slowing || a.mouthClosing!=0 ||
            v.pitchDrop!=0 || v.slowing!=0 || v.mouthClosing!=early.mouthClosing)
            throw std::runtime_error("Prefix or channel masking mismatch.");
        if (predict(false,false,.546,1.2,early)!=0 || predictElapsed(false,false,.546,1.2)!=0 ||
            predict(false,true,.546,1.2,early)!=predict(false,true,.546,1.2,v) ||
            predict(true,false,.535,1.2,early)!=predict(true,false,.535,1.2,a))
            throw std::runtime_error("Unavailable signal reached a prediction.");
    }
}

bool verify(const Weights &cues,const Weights &elapsed,FILE *log,FILE *output) {
    checkPrefixes();
    const auto rows=examples(testSeed,testCount,log);
    Metrics a,b;
    for (int i=0;i<testCount;++i) {
        auto x=rows[i].x;
        Hidden h;
        const double p=forward(cues,x,h);
        std::fill(x.begin()+4,x.end(),0.);
        const double t=forward(elapsed,x,h);
        a.add(p,rows[i].soon);
        b.add(t,rows[i].soon);
        if (log) std::fprintf(log,R"({"event":"prediction","seed":%u,"cues":%.17g,"elapsed":%.17g,"soon":%d})" "\n",
                              testSeed+i,p,t,int(rows[i].soon));
    }
    for (FILE *stream:{output,log}) if (stream) {
        a.write(stream,"cues");
        b.write(stream,"elapsed");
    }
    return a.correct>b.correct && a.squared<b.squared && a.hits>a.falseAlarms;
}

void emit(const char *name,const Weights &w) {
    std::cout<<"inline constexpr std::array<double,55> "<<name<<"{\n"<<std::setprecision(17);
    for (unsigned i=0;i<w.size();++i) {
        if (i%5==0) std::cout<<"    ";
        std::cout<<w[i]<<(i+1==w.size()?"\n};\n":i%5==4?",\n":", ");
    }
}
} // namespace

int main(int argc,char **argv) {
    try {
        const bool train=argc>1 && std::string(argv[1])=="--train";
        if ((argc!=2 && !(argc==4 && std::string(argv[2])=="--log")) ||
            (!train && std::string(argv[1])!="--verify")) {
            std::cerr<<"usage: train_ending --train|--verify [--log new.jsonl]\n";
            return 2;
        }
        std::unique_ptr<FILE,decltype(&std::fclose)> log(argc==4?std::fopen(argv[3],"wbx"):nullptr,&std::fclose);
        if (argc==4 && !log) throw std::runtime_error("Cannot create fresh log.");
        if (log) std::fprintf(log.get(),R"({"event":"session","training":%d,"train_seed":%u,"train_count":%d,"epochs":%d,"test_seed":%u,"horizon_ms":200})" "\n",
                             int(train),trainSeed,trainCount,epochs,testSeed);
        Weights cues=weights::cues,elapsed=weights::elapsed;
        if (train) {
            auto rows=examples(trainSeed,trainCount,log.get());
            cues=fit(rows,true);
            elapsed=fit(rows,false);
        }
        const bool ok=verify(cues,elapsed,log.get(),train?stderr:stdout);
        if (log && (std::fflush(log.get())!=0 || std::ferror(log.get()))) throw std::runtime_error("Failed writing log.");
        if (!ok) return 1;
        if (train) {
            std::cout<<"#pragma once\n// Generated by train_ending --train\n#include <array>\n\nnamespace studio::ending::weights {\n";
            emit("cues",cues);
            emit("elapsed",elapsed);
            std::cout<<"} // namespace studio::ending::weights\n";
        }
        return std::cout.good()?0:1;
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
