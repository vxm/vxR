#include "MeetingNoise.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace studio::voice {
namespace {
struct Pair { double l,r; };
double dot(Pair a,Pair b) { return a.l*b.l+a.r*b.r; }

// Independent, repeatable sources. Neither room noise nor cart sound
// depends on the dialogue, the divider or the order of the A/B renders.
struct Noise {
    std::uint32_t state;
    double next() {
        state^=state<<13;
        state^=state>>17;
        state^=state<<5;
        return double(state)*0x1p-31-1.;
    }
};

double fade(int i,int length,int frames) {
    double x=std::min({i,length-1-i,frames})/double(std::min(frames,(length-1)/2));
    return x*x*(3.-2.*x);
}

// A gently shaped noise floor with a shared low band and independent
// air noise at each side. Pole coefficients assume a 24 kHz sample rate.
struct Air {
    double low=0,mid=0,high=0;
    double filter(double x) {
        low+=.014*(x-low);
        mid+=.125*(x-mid);
        high+=.57*(x-high);
        return mid-low+.28*(high-mid);
    }
};
struct Room {
    Noise noise{0x62c39b81};
    Air left,right;
    double rumble=0,dc=0;
    Pair next(int i,int frames) {
        rumble+=.045*(noise.next()-rumble);
        dc+=.012*(rumble-dc);
        double shared=rumble-dc;
        double level=fade(i,frames,192);
        return {level*(shared+left.filter(noise.next())),level*(shared+right.filter(noise.next()))};
    }
};

// A damped mechanical mode, driven by the floor texture and wheel impacts.
struct Mode {
    double a,b,drive,prev=0,older=0;
    Mode(double hz,double decay) {
        constexpr double tau=6.2831853071795864769;
        double r=std::exp(-1./(24000.*decay)),phase=tau*hz/24000.;
        a=2*r*std::cos(phase);
        b=-r*r;
        drive=std::sin(phase);
    }
    double next(double impulse) {
        double y=a*prev+b*older+drive*impulse;
        older=prev;
        return prev=y;
    }
};

// Two sets of casters cross irregular floor joints. Low chassis rumble
// persists between impacts. The metal tray rings briefly after each one.
struct Trolley {
    Noise noise{0xa1c3f65b};
    Mode chassis{93.,.012},floor{168.,.009},tray{571.,.013},frame{1423.,.006};
    int until=850;
    bool rear=false;
    double low=0,dc=0,tick=0,grit=0;
    Pair next(int i,int frames) {
        double hit=0;
        if (--until<=0) {
            hit=(rear?.72:1.)*(1.+.28*noise.next());
            until=(rear?5680:2540)+int(450*noise.next());
            rear=!rear;
            tick=hit;
        }
        tick*=.993;
        double x=noise.next();
        low+=.043*(x-low);
        dc+=.014*(low-dc);
        grit+=.24*(x-grit);
        double bumps=.013*x+hit*.19;
        double rattle=.003*x+.023*tick*noise.next()+hit*.07;
        double roll=.73*(low-dc)+(.14+tick*.28)*(grit-low)+chassis.next(bumps)+.6*floor.next(bumps)
                    +.60*tray.next(rattle)+.32*frame.next(rattle);
        double position=2.*i/(frames-1)-1.;
        double y=fade(i,frames,2900)*roll/(1.+.78*position*position);
        return {y*(1.-.32*position),y*(1.+.32*position)};
    }
};
}

void addNoise(std::vector<double>& stereo,int first,int end,double roomRms,double elevatedRms) {
    const bool cart=end!=first;
    if (stereo.size()<6 || stereo.size()>2*24000*60 || stereo.size()%2 ||
        first<0 || end<first || end>int(stereo.size()/2) ||
        !(roomRms>=0 && elevatedRms>=roomRms && elevatedRms<=1e100) ||
        (cart ? end-first<3 || elevatedRms==roomRms : first!=0 || elevatedRms!=roomRms))
        throw std::invalid_argument("Invalid room levels, duration or trolley interval.");
    const int n=int(stereo.size()/2);
    // Two identical passes keep scratch space constant. Retain the cross
    // term so even a finite, non-orthogonal noise pair hits the target.
    Room room;
    Trolley trolley;
    double total=0,masked=0,cross=0,rolling=0;
    for (int i=0;i<n;++i) {
        auto r=room.next(i,n);
        total+=dot(r,r);
        if (i>=first && i<end) {
            auto c=trolley.next(i-first,end-first);
            masked+=dot(r,r);
            cross+=dot(r,c);
            rolling+=dot(c,c);
        }
    }
    const double gain=roomRms*std::sqrt(n/total);
    double wheels=0;
    if (cart) {
        double required=elevatedRms*elevatedRms*(end-first)-gain*gain*masked;
        if (required<=0) throw std::invalid_argument("Trolley target below the local room floor.");
        double b=gain*cross;
        double root=std::sqrt(b*b+rolling*required);
        wheels=b>=0?required/(root+b):(root-b)/rolling;
    }
    room={};
    trolley={};
    for (int i=0;i<n;++i) {
        auto r=room.next(i,n);
        Pair c{};
        if (i>=first && i<end) c=trolley.next(i-first,end-first);
        stereo[2*i]+=gain*r.l+wheels*c.l;
        stereo[2*i+1]+=gain*r.r+wheels*c.r;
    }
}
} // namespace studio::voice
