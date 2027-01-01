#include "SpeechFit.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

static void voiced(double hz,int frames) {
    const double step=2*3.14159265358979323846*hz/24000;
    std::vector<double> source(24000);
    for (int i=0;i<24000;++i)
        source[i]=.7*std::sin(step*i)+.2*std::sin(2*step*i);
    auto y=fitSpeech(source,frames);
    CHECK(int(y.size())==frames);
    CHECK(std::equal(y.begin(),y.begin()+100,source.begin()));
    CHECK(std::equal(y.end()-100,y.end(),source.end()-100));
    int crossings=0;
    double power=0;
    for (int i=1;i<frames;++i) {
        CHECK(std::isfinite(y[i]) && std::abs(y[i])<.91);
        // Bound the slope everywhere, including all splice points.
        CHECK(std::abs(y[i]-y[i-1])<=1.1*step+.011);
        crossings+=(y[i-1]<=0 && y[i]>0);
        power+=y[i]*y[i];
    }
    CHECK(std::abs(crossings-hz*frames/24000)<2);
    CHECK(std::abs(power/frames-.265)<.015);
}

int main() {
    try {
        for (double hz:{91.,161.,238.}) for (int n:{18001,23999,24001,33600}) voiced(hz,n);
        std::vector<double> phrase(30000);
        for (int i=0;i<30000;++i) {
            const double a=std::sin(.000001*i*i);
            if (i<9000 || i>=21000) phrase[i]=a;
        }
        phrase.front()=.17;
        phrase.back()=-.25;
        CHECK(fitSpeech(phrase,30000)==phrase);
        for (int n:{22500,42000}) {
            auto y=fitSpeech(phrase,n);
            CHECK(fitSpeech(phrase,n)==y);
            CHECK(y.front()==phrase.front() && y.back()==phrase.back());
            CHECK(std::all_of(y.begin()+n*2/5,y.begin()+n*3/5,[](double x){return x==0.;}));
        }
        CHECK(fitSpeech(std::vector<double>(1000),1200)==std::vector<double>(1200));
        for (int n=1;n<=150;++n) for (int frames:{(n+3)/4,n+1,n*4}) {
            auto y=fitSpeech(std::vector<double>(n,.75),frames);
            CHECK(y==std::vector<double>(frames,.75));
        }
        auto rejected=[](std::vector<double> x,int frames) {
            try { fitSpeech(x,frames); } catch (const std::invalid_argument &) { return true; }
            return false;
        };
        CHECK(rejected({},1) && rejected({1},0) && rejected({1},-1));
        CHECK(rejected({1},std::numeric_limits<int>::max()) && rejected({0,0,0,0,0},1));
        CHECK(rejected({std::numeric_limits<double>::infinity()},1));
        CHECK(rejected({std::numeric_limits<double>::quiet_NaN()},2));
        CHECK(rejected({std::numeric_limits<double>::max()},3));
        std::cout<<"Speech duration, pitch, splices, silent gaps, tail retention and limits passed\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
