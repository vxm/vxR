#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include "ConversationWeights.h"

namespace studio::conversation {

// The score is a utility-weighted action preference, not an estimate of
// the probability that a report is true or that someone will answer.
struct Decision { double score=0; bool act=false; };

namespace detail {
using Input=std::array<double,4>;
using Hidden=std::array<double,5>;
using Weights=std::array<double,31>; // five 4+1 rows followed by a 5+1 row

inline Input floorInput(bool audible,bool visible,double elapsed,double expected) {
    return {double(audible),double(visible),std::min(elapsed/expected,1.5),std::min(expected/3.,1.)};
}
inline Input repeatInput(bool detected,bool visible,bool understood,double recent) {
    return {double(detected),double(visible),double(understood),recent};
}

inline double forward(const Weights &w,const Input &x,Hidden &h) {
    double logit=w.back();
    for (unsigned j=0;j<h.size();++j) {
        double sum=w[5*j+4];
        for (unsigned k=0;k<x.size();++k) sum+=w[5*j+k]*x[k];
        h[j]=std::tanh(sum);
        logit+=w[25+j]*h[j];
    }
    const double e=std::exp(-std::abs(logit));
    return (logit>=0?1.:e)/(1.+e);
}

inline Decision predict(const Weights &w,const Input &x) {
    Hidden h;
    const double score=forward(w,x,h);
    return {score,score>.5};
}
} // namespace detail

// The actor has only the current voice/visual cues, their elapsed time,
// and a prior duration estimate. No actual remaining time is available.
inline Decision yieldFloor(bool audible,bool visible,double elapsedSeconds,double expectedSeconds) {
    if ((!audible && !visible) || !std::isfinite(elapsedSeconds) || elapsedSeconds<0 ||
        !std::isfinite(expectedSeconds) || expectedSeconds<=0) return {};
    return detail::predict(weights::floor,detail::floorInput(audible,visible,elapsedSeconds,expectedSeconds));
}

// recentSuccess is the local smoothed fraction understood *before* this
// message. A listener cannot seek clarification of a wholly unknown turn.
inline Decision askRepeat(bool detected,bool visible,bool understood,double recentSuccess) {
    if ((!detected && !visible) || understood || !(recentSuccess>=0 && recentSuccess<=1)) return {};
    return detail::predict(weights::repeat,detail::repeatInput(detected,visible,understood,recentSuccess));
}

} // namespace studio::conversation
