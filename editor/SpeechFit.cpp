#include "SpeechFit.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace studio {
namespace {
constexpr int maxFrames=60*24000;

// The overlap already in the output is the continuation of the preceding
// grain. Find a similar waveform near the desired source time. Normalizing
// by the sum of energies favours matches in amplitude as well as phase.
int align(const double *in,const double *tail,int overlap,int target,int radius,int previous,int last) {
    double energy=0;
    for (int i=0;i<overlap;++i) energy+=tail[i]*tail[i];
    int best=std::max(previous,target);
    if (energy<1e-20) return best;
    double score=-2;
    const int stop=std::min(last,target+radius);
    for (int p=std::max(previous,target-radius);p<=stop;++p) {
        double dot=0,norm=0;
        for (int i=0;i<overlap;++i) {
            double x=in[p+i];
            dot+=tail[i]*x;
            norm+=x*x;
        }
        // Break ties between successive pitch periods in favour of timing.
        double shift=double(p-target)/radius;
        double match=2*dot/(energy+norm)-.025*shift*shift;
        if (match>score) { best=p; score=match; }
    }
    return best;
}
}

std::vector<double> fitSpeech(const std::vector<double> &mono,int frames) {
    if (mono.empty() || mono.size()>maxFrames || frames<=0 || frames>maxFrames ||
        frames>4*int(mono.size()) || int(mono.size())>4*frames)
        throw std::invalid_argument("Speech clips need 1–1440000 frames and at most a fourfold duration change.");
    // Bound the energy and dot products even for malformed input.
    const double limit=std::sqrt(std::numeric_limits<double>::max()/(4.*maxFrames));
    double peak=0;
    for (double sample:mono) {
        if (!std::isfinite(sample) || std::abs(sample)>limit)
            throw std::invalid_argument("Invalid speech sample.");
        peak=std::max(peak,std::abs(sample));
    }
    const int length=int(mono.size());
    if (frames==length) return mono;
    std::vector<double> out(frames);
    if (peak==0) return out;
    // A fragment shorter than 2 ms cannot hold a speech period. Retain
    // both endpoints where possible, including one-sample input.
    if (std::min(frames,length)<48) {
        for (int i=0;i<frames;++i) {
            double t=double(i)*(length-1)/std::max(1,frames-1);
            int a=int(t);
            out[i]=mono[a]+(t-a)*(mono[std::min(a+1,length-1)]-mono[a]);
        }
        return out;
    }

    // Waveform similarity overlap-add. At 24 kHz use an 18 ms synthesis
    // hop, 12 ms overlap and +/-8 ms of alignment freedom. The nominal
    // source positions are absolute so local corrections cannot accumulate.
    const int hop=std::min(432,std::min(frames,length)/4);
    const int overlap=hop*2/3, radius=std::min(192,hop/2);
    const int grains=(frames-overlap)/hop;
    auto start=[&](int k) { return int(std::int64_t(k)*(frames-overlap)/grains); };
    const int last=length-(frames-start(grains-1));
    std::vector<double> fade(overlap);
    for (int i=0;i<overlap;++i)
        fade[i]=.5-.5*std::cos(3.14159265358979323846*i/(overlap-1));
    int src=0;
    for (int k=0;k<grains;++k) {
        const int begin=start(k), size=start(k+1)+overlap-begin;
        // Anchor both ends. The final grain reaches the last consonant
        // even when the word is compressed to a much shorter slot.
        if (k+1==grains) src=last;
        else if (k) {
            int target=int(std::int64_t(k)*last/(grains-1));
            src=align(mono.data(),out.data()+begin,overlap,target,radius,src,last);
        }
        if (k) for (int i=0;i<overlap;++i)
            out[begin+i]+=fade[i]*(mono[src+i]-out[begin+i]);
        std::copy(mono.begin()+src+(k?overlap:0),mono.begin()+src+size,out.begin()+begin+(k?overlap:0));
    }
    return out;
}
}
