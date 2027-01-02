#include "MeetingNoise.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio::voice;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

struct Levels { double rms,crest; };
static Levels measure(const std::vector<double>& x,int first,int end) {
    double sum=0,peak=0;
    for (int i=2*first;i<2*end;++i) {
        CHECK(std::isfinite(x[i]));
        sum+=x[i]*x[i];
        peak=std::max(peak,std::abs(x[i]));
    }
    double rms=std::sqrt(sum/(end-first));
    return {rms,peak/rms};
}

int main() {
    try {
        constexpr int n=453600, first=180183, end=first+48000;
        const double ambient=.005, elevated=ambient*std::pow(10.,22./20.);
        std::vector<double> a(n*2),b(n*2),c(n*2);
        addNoise(a,0,0,ambient,ambient);
        addNoise(b,first,end,ambient,elevated);
        addNoise(c,first,end,ambient,elevated);
        CHECK(b==c);
        CHECK(a.front()==0 && a.back()==0);
        CHECK(std::equal(a.begin(),a.begin()+2*first+2,b.begin()));
        CHECK(std::equal(a.begin()+2*end-2,a.end(),b.begin()+2*end-2));
        const auto quiet=measure(a,0,n), pass=measure(b,first,end);
        CHECK(std::abs(quiet.rms/ambient-1.)<1e-12);
        CHECK(std::abs(pass.rms/elevated-1.)<1e-12);
        CHECK(quiet.crest<5 && pass.crest<5);
        CHECK(std::abs(20*std::log10(pass.rms/quiet.rms)-22.)<1e-10);
        // Combining with existing dialogue leaves its original gain alone.
        std::fill(c.begin(),c.end(),.125);
        addNoise(c,first,end,ambient,elevated);
        for (size_t i=0;i<c.size();++i) CHECK(c[i]==.125+b[i]);
        std::vector<double> shortClip(6);
        addNoise(shortClip,0,3,0.,.5);
        CHECK(std::abs(measure(shortClip,0,3).rms-.5)<1e-12);
        auto rejected=[](int size,int start,int finish,double room,double cart) {
            std::vector<double> x(size);
            try { addNoise(x,start,finish,room,cart); }
            catch (const std::invalid_argument &) { return true; }
            return false;
        };
        CHECK(rejected(0,0,0,0.,0.) && rejected(15,0,0,0.,0.));
        CHECK(rejected(16,0,9,0.,.5) && rejected(16,-1,4,0.,.5));
        CHECK(rejected(16,2,4,0.,.5) && rejected(16,6,4,0.,.5));
        CHECK(rejected(16,0,0,0.,.5) && rejected(16,0,0,-.5,-.5));
        CHECK(rejected(16,1,5,.3,.1) && rejected(16,1,5,0.,std::numeric_limits<double>::infinity()));
        CHECK(rejected(16,1,5,std::numeric_limits<double>::quiet_NaN(),.5));
        std::cout<<"Room RMS "<<quiet.rms<<" crest "<<quiet.crest
                 <<" and elevated RMS "<<pass.rms<<" crest "<<pass.crest<<" passed\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
