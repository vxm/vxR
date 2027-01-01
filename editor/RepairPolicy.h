#pragma once
#include "EndingPolicy.h"
#include "RepairWeights.h"

namespace studio::repair {

namespace detail {
using Input=std::array<double,9>;
using Weights=std::array<double,9>;

// Positive recovery means that a pitch drop, a slowdown or mouth
// closing seen at entry has reversed while the other speaker continues.
inline Input features(bool a,bool v,double overlap,const ending::Cues &entry,const ending::Cues &now) {
    return {1.,double(a),double(v),std::min(overlap/.15,2.)-1.,
            a?entry.pitchDrop-now.pitchDrop:0.,a?entry.slowing-now.slowing:0.,
            v?entry.mouthClosing-now.mouthClosing:0.,
            a?.5*(now.pitchDrop+now.slowing):0.,v?now.mouthClosing:0.};
}

inline double forward(const Weights &w,const Input &x) {
    double z=0;
    for (unsigned k=0;k<x.size();++k) z+=x[k]*w[k];
    const double e=std::exp(-std::abs(z));
    return z<0?e/(1.+e):1./(1.+e);
}
} // namespace detail

// Forecast continued speech 150 ms after a local overlap observation.
// Channel availability is measured under the agent's own speech.
inline double predict(bool audible,bool visible,double overlapSeconds,
                      const ending::Cues &atEntry,const ending::Cues &now) {
    if ((!audible && !visible) || !std::isfinite(overlapSeconds) || overlapSeconds<=0.) return 0.;
    const auto x=detail::features(audible,visible,overlapSeconds,atEntry,now);
    for (double value:x) if (!std::isfinite(value)) return 0.;
    return detail::forward(weights::continuation,x);
}

} // namespace studio::repair
