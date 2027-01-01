#pragma once
#include "IntentPolicy.h"
#include "IntentCounts.h"
#include <stdexcept>

namespace studio::intent {

// One history per ordered observer/speaker pair. A new meeting gives
// either alternative goal 5% probability even after absolute certainty.
inline constexpr double refreshProbability=.15;
using Distribution=std::array<double,3>;

struct Update {
    Distribution prior{};
    Estimate single{}, posterior{};
    bool updated=false;
};

class Memory {
    Distribution last_{1./3,1./3,1./3};
public:
    // Call exactly once per encounter, including a missed observation
    // (bin 0). Neither agent identity nor the assigned goal is an input.
    Update observe(int bin,bool stopped) {
        if (bin<0 || bin>16 || (bin==0 && stopped))
            throw std::invalid_argument("Invalid overlap observation.");
        Update u;
        for (int k=0;k<3;++k)
            u.prior[k]=(1.-refreshProbability)*last_[k]+refreshProbability/3.;
        u.single=infer(counts,bin,stopped);
        const auto &row=counts[(stopped?17:0)+bin];
        u.updated=bin && row[0]+row[1]+row[2]>=minimumSupport;
        auto &p=u.posterior.probabilities;
        p=u.prior;
        if (u.updated) {
            // Under the balanced training prior the single-meeting
            // probabilities are proportional to the likelihoods.
            double total=0.;
            for (int k=0;k<3;++k) total+=(p[k]*=u.single.probabilities[k]);
            for (double &value:p) value/=total;
        }
        int best=int(std::max_element(p.begin(),p.end())-p.begin());
        if (p[best]>=confidenceThreshold) u.posterior.choice=best;
        last_=p;
        return u;
    }
};
} // namespace studio::intent
