#pragma once

#include "EndingWeights.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace studio::ending {

struct Cues { double pitchDrop=0, slowing=0, mouthClosing=0; };

namespace detail {
// Stateless draws let playback query a prefix in any order. No seed or
// production parameter enters the classifier.
inline double draw(unsigned seed,unsigned index) {
    std::uint64_t z=seed+0x9e3779b97f4a7c15ULL*(index+1);
    z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;
    z=(z^(z>>27))*0x94d049bb133111ebULL;
    return double((z^(z>>31))>>11)*0x1p-53;
}

// Synthetic speaker. A phrase may end abruptly, or begin trailing off
// and then resume. Emit noisy normalized pitch, rate and aperture traces.
struct Voice {
    unsigned seed;
    double onset, ramp, pause, emphasis;
    Voice(int durationMs,unsigned s) : seed(s),
        onset(durationMs*.001-(.275+.125*draw(s,0))),
        ramp(.205+.110*draw(s,1)), pause(.40+1.95*draw(s,2)),
        emphasis(draw(s,3)<.10?0.:.83+.34*draw(s,4)) {}
    double sample(int frame,unsigned channel) const {
        const double t=.020*frame;
        const double offset=.06*(draw(seed,5+channel)-.5);
        const double fall=std::clamp((t-onset-offset)/ramp,0.,1.)*emphasis;
        const double breath=draw(seed,8)<.22?
            std::max(0.,1.-std::abs(t-pause-offset)/.23)*(.48+.44*draw(seed,9)):0.;
        const double noise=.25*(draw(seed,10+3*frame+channel)-.5);
        return 1.-std::max(fall,breath)+noise;
    }
    // Compare a recent window with the opening of the same utterance.
    // No interpolation with the next frame and no final-length statistics.
    double change(double seconds,unsigned channel) const {
        if (!(seconds>=.10 && seconds<=10.)) return 0.;
        int last=int(std::floor(seconds/.020));
        if (.020*last>seconds) --last; // protect a rounded-up quotient
        double delta=0;
        for (int j=0;j<3;++j) delta+=sample(j,channel)-sample(last-j,channel);
        return delta/3.;
    }
};

using Input=std::array<double,7>;
using Hidden=std::array<double,6>;
using Weights=std::array<double,55>;
inline Input features(bool a,bool v,double elapsed,double expected,const Cues &c) {
    const double t=std::min(elapsed/expected,2.)-1;
    return {double(a),double(v),t,expected-1.6,a?c.pitchDrop:0.,a?c.slowing:0.,v?c.mouthClosing:0.};
}
inline double forward(const Weights &w,const Input &x,Hidden &h) {
    double z=w.back();
    for (unsigned j=0;j<h.size();++j) {
        double u=w[8*j+7];
        for (unsigned k=0;k<x.size();++k) u+=w[8*j+k]*x[k];
        h[j]=std::tanh(u);
        z+=w[48+j]*h[j];
    }
    const double e=std::exp(-std::abs(z));
    return z<0?e/(1.+e):1./(1.+e);
}
inline double score(const Weights &w,bool a,bool v,double elapsed,double expected,const Cues &c) {
    if ((!a && !v) || !std::isfinite(elapsed) || elapsed<0 ||
        !std::isfinite(expected) || expected<=0) return 0.;
    const Input x=features(a,v,elapsed,expected,c);
    for (double value:x) if (!std::isfinite(value)) return 0.;
    Hidden h;
    return forward(w,x,h);
}
} // namespace detail

// The speaker generates a trace. Negative elapsed times mask unavailable
// channels. Audio and sight can have different arrival delays.
inline Cues observe(int durationMs,double audibleElapsedSeconds,double visibleElapsedSeconds,unsigned seed) {
    const detail::Voice voice(durationMs,seed);
    return {voice.change(audibleElapsedSeconds,0),voice.change(audibleElapsedSeconds,1),
            voice.change(visibleElapsedSeconds,2)};
}

// Estimate whether the first active local cue will cease within 200 ms.
inline double predict(bool audible,bool visible,double elapsedSeconds,double expectedSeconds,const Cues &cues) {
    return detail::score(weights::cues,audible,visible,elapsedSeconds,expectedSeconds,cues);
}
inline double predictElapsed(bool audible,bool visible,double elapsedSeconds,double expectedSeconds) {
    return detail::score(weights::elapsed,audible,visible,elapsedSeconds,expectedSeconds,{});
}
} // namespace studio::ending
