#pragma once
#include <algorithm>
#include <array>

namespace studio::intent {

// Columns are neutral, protect, press. The training schedule presents
// each performance once per goal, equivalent to a uniform prior.
using Counts=std::array<std::array<int,3>,34>;
struct Estimate {
    std::array<double,3> probabilities{};
    int choice=-1;
};
inline constexpr double confidenceThreshold=.70;
inline constexpr int minimumSupport=15;
inline Estimate infer(const Counts &counts,int bin,bool stopped) {
    if (bin<1 || bin>16) return {{{1./3,1./3,1./3}},-1};
    const auto &row=counts[(stopped?17:0)+bin];
    const int total=row[0]+row[1]+row[2];
    Estimate result;
    for (int i=0;i<3;++i) result.probabilities[i]=(row[i]+1.)/(total+3.);
    const auto &p=result.probabilities;
    const int best=int(std::max_element(p.begin(),p.end())-p.begin());
    if (total>=minimumSupport && p[best]>=confidenceThreshold) result.choice=best;
    return result;
}
} // namespace studio::intent
