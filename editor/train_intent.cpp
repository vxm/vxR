// Each independent performance is scored three ways, changing only the
// incoming speaker's intention. The observer gets one local overlap record.
#include "IntentObservation.h"
#include "IntentPolicy.h"
#include "IntentCounts.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using namespace studio;
using intent::Counts;
constexpr int trainSeed=311000000, trainSize=524288, testSeed=511000000, testSize=131072;
constexpr FloorIntent labels[]={FloorIntent::neutral,FloorIntent::protect,FloorIntent::press};

Counts simulate(int seed,int size,FILE *log) {
    Counts table{};
    std::mt19937 rng(seed);
    auto draw=[&](int n){ return int((std::uint64_t(rng())*n)>>32); };
    for (int i=0;i<size;++i) {
        const int incoming=draw(2)?5:7;
        const int actor=incoming%4, observer=(actor+1+draw(3))%4;
        const MeetingTiming timing{200+draw(1301),200+draw(1301),draw(1001),draw(1001)};
        const SpeechLengths lengths{700+draw(1401),1100+draw(1901),seed+i};
        MeetingSignals signals{};
        for (int a=0;a<4;++a) for (int b=0;b<a;++b) {
            const bool seen=draw(5)!=0;
            const double lag=(2000+draw(8001))*1e-6;
            const double snr=seen?8+draw(17):-3+draw(20);
            const SpeechSignal s{snr,lag,seen};
            signals[a][b]=signals[a+4][b]=signals[b][a]=signals[b+4][a]=s;
        }
        auto run=[&](FloorIntent goal) {
            FloorIntentions settings{};
            (incoming==5?settings.ivo:settings.nico)=goal;
            return scheduleMeeting(timing,signals,6.,nullptr,lengths,EndPrediction::repair,settings);
        };
        const auto control=run(FloorIntent::neutral);
        // No goal can change anything before recognition. Reuse a common
        // observation only when even the first strong signal never arrived.
        const bool detected=control.floor[incoming==5?0:1].detectedAt!=0;
        const auto common=observeFloor(control,signals,incoming,observer);
        std::array<int,3> bins{};
        for (int j=0;j<3;++j) {
            const auto o=j==0 || !detected?common:observeFloor(run(labels[j]),signals,incoming,observer);
            if (!o.bin) continue;
            bins[j]=o.bin+(o.stopped?17:0);
            ++table.at(bins[j])[j];
        }
        if (log && *std::max_element(bins.begin(),bins.end())>=5)
            std::fprintf(log,R"({"event":"triplet","seed":%d,"turn":%d,"observer":%d,"rows":[%d,%d,%d]})" "\n",
                         lengths.seed,incoming+1,observer,bins[0],bins[1],bins[2]);
    }
    return table;
}

struct Scores {
    int n=0, answers=0, hits=0, topHits=0;
    double confidence=0., error=0.;
    void add(int label,int samples,const intent::Estimate &est,int best) {
        n+=samples;
        answers+=samples*(est.choice>=0);
        hits+=samples*(est.choice==label);
        topHits+=samples*(best==label);
        confidence+=samples*est.probabilities[best];
        for (int k=0;k<3;++k) {
            const double d=est.probabilities[k]-double(k==label);
            error+=samples*d*d;
        }
    }
    void report(FILE *f,const char *group) const {
        if (!n) return;
        std::fprintf(f,R"({"event":"holdout","group":"%s","n":%d,"top_correct":%d,"mean_confidence":%.8g,"top_accuracy":%.8g,"answers":%d,"correct":%d,"coverage":%.8g,"brier":%.8g})" "\n",
                     group,n,topHits,confidence/n,double(topHits)/n,answers,hits,double(answers)/n,error/n);
    }
};

void verify(const Counts &train,const Counts &test,FILE *log,FILE *out) {
    Scores all,shortOnly,longOnly,stopped,answered;
    Scores confidence[10];
    for (int row=0;row<34;++row) {
        if (row%17==0) continue;
        const auto estimate=intent::infer(train,row%17,row>=17);
        const auto &p=estimate.probabilities;
        const int best=int(std::max_element(p.begin(),p.end())-p.begin());
        if (!(p[0]>=0 && p[1]>=0 && p[2]>=0 && std::abs(p[0]+p[1]+p[2]-1.)<1e-12) ||
            (estimate.choice!=-1 && estimate.choice!=best))
            throw std::runtime_error("Invalid posterior.");
        if (log) std::fprintf(log,R"({"event":"counts","row":%d,"train":[%d,%d,%d],"test":[%d,%d,%d],"probabilities":[%.17g,%.17g,%.17g],"decision":%d})" "\n",
                             row,train[row][0],train[row][1],train[row][2],test[row][0],test[row][1],test[row][2],
                             p[0],p[1],p[2],estimate.choice);
        for (int k=0;k<3;++k) {
            all.add(k,test[row][k],estimate,best);
            (row>=17?stopped:row>=5?longOnly:shortOnly).add(k,test[row][k],estimate,best);
            if (estimate.choice>=0) answered.add(k,test[row][k],estimate,best);
            confidence[std::min(9,int(10*p[best]))].add(k,test[row][k],estimate,best);
        }
    }
    for (FILE *f:{out,log}) if (f) {
        all.report(f,"observed");
        answered.report(f,"answered");
        shortOnly.report(f,"short_no_stop");
        longOnly.report(f,"long_no_stop");
        stopped.report(f,"stopped");
        for (int k=0;k<10;++k)
            confidence[k].report(f,("confidence_"+std::to_string(10*k)).c_str());
    }
    if (!all.n || !stopped.answers || 2*all.hits<=all.answers || all.error>=all.n*(2./3.))
        throw std::runtime_error("No predictive advantage on independent performances.");
}

void emit(const Counts &c) {
    std::cout<<"#pragma once\n// Generated by train_intent --train. Columns: neutral, protect, press.\n"
               "#include <array>\nnamespace studio::intent {\n"
               "inline constexpr std::array<std::array<int,3>,34> counts{{\n";
    for (const auto &row:c) std::cout<<"    {"<<row[0]<<","<<row[1]<<","<<row[2]<<"},\n";
    std::cout<<"}};\n} // namespace studio::intent\n";
}
} // namespace

int main(int argc,char **argv) {
    try {
        const bool train=argc>1 && std::string(argv[1])=="--train";
        if ((argc!=2 && !(argc==4 && std::string(argv[2])=="--log")) ||
            (!train && std::string(argv[1])!="--verify")) {
            std::cerr<<"usage: train_intent --train|--verify [--log new.jsonl]\n";
            return 2;
        }
        std::unique_ptr<FILE,decltype(&std::fclose)> log(argc==4?std::fopen(argv[3],"wbx"):nullptr,&std::fclose);
        if (argc==4 && !log) throw std::runtime_error("Cannot create fresh log.");
        if (log) std::fprintf(log.get(),R"({"event":"session","training":%d,"train_seed":%d,"train_count":%d,"test_seed":%d,"test_count":%d,"labels":["neutral","protect","press"]})" "\n",
                             int(train),trainSeed,trainSize,testSeed,testSize);
        const Counts table=train?simulate(trainSeed,trainSize,log.get()):intent::counts;
        const auto holdout=simulate(testSeed,testSize,log.get());
        verify(table,holdout,log.get(),train?stderr:stdout);
        if (log && (std::fflush(log.get())!=0 || std::ferror(log.get()))) throw std::runtime_error("Failed writing log.");
        if (train) emit(table);
        return std::cout.good()?0:1;
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
