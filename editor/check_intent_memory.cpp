// Paired holdout. The stable and changing worlds have the same observers,
// speech, room conditions and opening goals. Never select meetings by outcome.
#include "IntentMemory.h"
#include "IntentObservation.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using namespace studio;
constexpr int firstSeed=711000000, seriesCount=3600, phase=6, meetings=3*phase;
constexpr int orders[][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
constexpr const char *conditions[]={"stable","changing"};
constexpr const char *models[]={"single","memory"};

// Draw fresh meeting conditions from the trainer's ranges. One observer
// watches the same actor for the whole sequence. The other actor is neutral.
struct Meeting {
    MeetingTiming timing;
    SpeechLengths lengths;
    MeetingSignals signals{};

    explicit Meeting(int seed) {
        std::mt19937 rng(seed);
        auto draw=[&](int n){ return int((std::uint64_t(rng())*n)>>32); };
        timing={200+draw(1301),200+draw(1301),draw(1001),draw(1001)};
        lengths={700+draw(1401),1100+draw(1901),seed};
        for (int a=0;a<4;++a) for (int b=0;b<a;++b) {
            const bool seen=draw(5)!=0;
            const double lag=(2000+draw(8001))*1e-6;
            const double snr=seen?8+draw(17):-3+draw(20);
            const SpeechSignal s{snr,lag,seen};
            signals[a][b]=signals[a+4][b]=signals[b][a]=signals[b+4][a]=s;
        }
    }
    IntentObservation view(int incoming,int observer,int goal) const {
        FloorIntentions settings{};
        (incoming==5?settings.ivo:settings.nico)=static_cast<FloorIntent>(goal);
        const auto t=scheduleMeeting(timing,signals,6.,nullptr,lengths,EndPrediction::repair,settings);
        return observeFloor(t,signals,incoming,observer);
    }
};

int best(const intent::Distribution &p) {
    if (!(p[0]>=0 && p[1]>=0 && p[2]>=0 && std::abs(p[0]+p[1]+p[2]-1.)<1e-12))
        throw std::logic_error("Invalid probability vector.");
    return int(std::max_element(p.begin(),p.end())-p.begin());
}

struct Score {
    int n=0, answers=0, correct=0, stale=0, topHits=0;
    double confidence=0., answerConfidence=0., error=0.;
    void add(const intent::Estimate &e,int goal,int previous) {
        const auto &p=e.probabilities;
        const int top=best(p);
        ++n;
        topHits+=top==goal;
        confidence+=p[top];
        if (e.choice!=-1) {
            if (e.choice!=top || p[top]<intent::confidenceThreshold)
                throw std::logic_error("Invalid named prediction.");
            ++answers;
            correct+=top==goal;
            stale+=top==previous;
            answerConfidence+=p[top];
        }
        for (int i=0;i<3;++i) {
            const double delta=p[i]-double(goal==i);
            error+=delta*delta;
        }
    }
    void print(FILE *f,int condition,int model,const char *group) const {
        if (!n) return;
        std::fprintf(f,R"({"event":"score","condition":"%s","model":"%s","group":"%s","n":%d,"brier":%.10g,"top_accuracy":%.8g,"mean_confidence":%.8g,"answers":%d,"correct":%d,"coverage":%.8g,"previous_goal_calls":%d,)",
                     conditions[condition],models[model],group,n,error/n,double(topHits)/n,
                     confidence/n,answers,correct,double(answers)/n,stale);
        if (answers) std::fprintf(f,R"("accuracy":%.8g,"answer_confidence":%.8g})" "\n",
                                  double(correct)/answers,answerConfidence/answers);
        else std::fputs("\"accuracy\":null,\"answer_confidence\":null}\n",f);
    }
};

struct Report {
    Score all,cued,missing,changed,after[phase],calibration[10];
    void add(const intent::Estimate &e,int goal,int previous,int meeting,bool cue) {
        all.add(e,goal,previous);
        (cue?cued:missing).add(e,goal,previous);
        if (previous>=0) {
            changed.add(e,goal,previous);
            after[meeting%phase].add(e,goal,previous);
        }
        const double confidence=e.probabilities[best(e.probabilities)];
        calibration[std::min(9,int(10*confidence))].add(e,goal,previous);
    }
    void print(FILE *f,int condition,int model,bool detail) const {
        all.print(f,condition,model,"all");
        cued.print(f,condition,model,"observed");
        missing.print(f,condition,model,"missing");
        changed.print(f,condition,model,"after_change");
        after[0].print(f,condition,model,"switch");
        if (!detail) return;
        for (int i=1;i<phase;++i)
            after[i].print(f,condition,model,("switch_plus_"+std::to_string(i)).c_str());
        for (int i=0;i<10;++i)
            calibration[i].print(f,condition,model,("confidence_"+std::to_string(i*10)).c_str());
    }
};

void run(FILE *log) {
    Report totals[2][2]{};
    if (log) std::fprintf(log,R"({"event":"session","first_seed":%d,"pairs":%d,"meetings":%d,"phase_length":%d,"refresh":%.8g,"goals":["neutral","protect","press"],"row":"0 missing, 1-16 continued, 17+bin stopped"})" "\n",
                          firstSeed,seriesCount,meetings,phase,intent::refreshProbability);
    for (int series=0;series<seriesCount;++series) {
        // Cycle through all six permutations for every actor/observer pair.
        const int incoming=(series/18)%2?7:5, observer=(incoming+1+(series/6)%3)%4;
        const auto &order=orders[series%6];
        intent::Memory state[2]{};
        int rows[2][meetings]{};
        for (int t=0;t<meetings;++t) {
            const int seed=firstSeed+series*meetings+t;
            const Meeting scene(seed);
            intent::Distribution control{};
            for (int c=0;c<2;++c) {
                const int block=c?t/phase:0;
                const auto o=scene.view(incoming,observer,order[block]);
                // No assigned goals, change times or other witnesses enter this call.
                const auto update=state[c].observe(o.bin,o.stopped);
                rows[c][t]=o.bin+(o.stopped?17:0);
                const int goal=order[block], previous=block?order[block-1]:-1;
                const auto &single=update.single, &memory=update.posterior;
                totals[c][0].add(single,goal,previous,t,o.bin!=0);
                totals[c][1].add(memory,goal,previous,t,o.bin!=0);
                if (!c) control=memory.probabilities;
                else if (!block && memory.probabilities!=control)
                    throw std::logic_error("A future switch changed an earlier estimate.");
                if (!t) for (double p:update.prior)
                    if (std::abs(p-1./3.)>1e-12)
                        throw std::logic_error("Unexpected prior in a new series.");
                if (!update.updated && memory.probabilities!=update.prior)
                    throw std::logic_error("A missing or unsupported cue supplied evidence.");
                // Expand every named decision and one unselected sample trajectory.
                if (log && (series==0 || memory.choice>=0 || single.choice>=0)) {
                    const auto &p=update.prior, &a=single.probabilities, &b=memory.probabilities;
                    std::fprintf(log,R"({"event":"decision","series":%d,"condition":"%s","meeting":%d,"seed":%d,"turn":%d,"observer":%d,"goal":%d,"row":%d,"updated":%d,"prior":[%.17g,%.17g,%.17g],"single":[%.17g,%.17g,%.17g],"posterior":[%.17g,%.17g,%.17g],"single_choice":%d,"memory_choice":%d})" "\n",
                                 series,conditions[c],t+1,seed,incoming+1,observer,goal,rows[c][t],
                                 int(update.updated),p[0],p[1],p[2],a[0],a[1],a[2],b[0],b[1],b[2],single.choice,memory.choice);
                }
            }
        }
        // Retain all other evidence compactly, including missing observations.
        if (log) {
            std::fprintf(log,R"({"event":"series","series":%d,"first_seed":%d,"turn":%d,"observer":%d,"order":[%d,%d,%d])",
                         series,firstSeed+series*meetings,incoming+1,observer,order[0],order[1],order[2]);
            for (int c=0;c<2;++c) {
                std::fprintf(log,",\"%s\":[",conditions[c]);
                for (int t=0;t<meetings;++t) std::fprintf(log,"%s%d",t?",":"",rows[c][t]);
                std::fputc(']',log);
            }
            std::fputs("}\n",log);
        }
    }
    for (int c=0;c<2;++c) for (int model=0;model<2;++model) {
        const auto &r=totals[c][model];
        if (r.all.n!=seriesCount*meetings || !r.cued.n || !r.missing.n ||
            r.after[0].n!=c*seriesCount*2 || !r.all.answers)
            throw std::logic_error("Incomplete holdout.");
        r.print(stdout,c,model,false);
        if (log) r.print(log,c,model,true);
    }
}
} // namespace

int main(int argc,char **argv) {
    try {
        if (argc!=1 && !(argc==3 && std::string(argv[1])=="--log")) {
            std::fprintf(stderr,"usage: check_intent_memory [--log new.jsonl]\n");
            return 2;
        }
        std::unique_ptr<FILE,decltype(&std::fclose)> log(argc==3?std::fopen(argv[2],"wbx"):nullptr,&std::fclose);
        if (argc==3 && !log) throw std::runtime_error("Cannot create fresh log.");
        run(log.get());
        if (log && (std::fflush(log.get())!=0 || std::ferror(log.get())))
            throw std::runtime_error("Failed writing holdout log.");
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}
