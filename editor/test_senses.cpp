#include "CrowdSenses.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace {
void check(bool ok,const char *msg) { if (!ok) throw std::runtime_error(msg); }

template<class F> void reject(F f) {
    try { f(); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("Accepted an invalid observation");
}

CrowdSenses pair(double gap,double x,double z,double speed,bool mirror=false) {
    CrowdSettings s{"Mesh",2,.14,1.4,gap,271828,true,mirror};
    const double sign=mirror?-1.:1.;
    const InstanceSnapshot frame{33,s.prototype,{{1,{-sign,.14,0},{},true},
                                               {2,{sign*x,.14,z},{-speed*sign,0,0},true}}};
    return senseCrowd(s,frame,1);
}

double energy(const std::vector<std::int16_t> &samples,int channel) {
    double value=0;
    for (std::size_t i=channel;i<samples.size();i+=2) {
        check(std::abs(samples[i])<=10000,"Audio exceeds preview cap");
        value+=double(samples[i])*samples[i];
    }
    return value;
}
} // namespace

int main() {
    const CrowdSettings s{"Mesh",1,.14,1.4,.9,271828,true};
    const InstanceSnapshot lone{33,s.prototype,{{1,{-1,.14,0},{1,0,0},true}}};
    const auto empty=senseCrowd(s,lone,1);
    check(empty.left==0 && empty.right==0 && energy(empty.stereo(),0)==0,"Heard self");
    const auto stationary=pair(3.4,1,.7,0);
    check(stationary.left==0 && stationary.right==0,"Heard a stationary neighbor");

    const auto a=pair(3.4,1,1.4,1.4),b=pair(3.4,1,1.4,1.4,true);
    const auto silent=pair(3.4,1,1.4,0),behind=pair(3.4,-2,.5,1);
    check(a.rgb!=silent.rgb && a.right>a.left && a.left>0,"Missing motion or panning");
    check(a.left==b.right && a.right==b.left && behind.right>0,"Listener orientation error");
    check(a.summary().find("right")!=std::string::npos,"Missing local direction");
    check(a.rgb.size()==3*a.width*a.height,"Wrong dimensions");
    for (int y=0;y<a.height;++y)
        for (int x=0;x<a.width;++x)
            for (int k=0;k<3;++k)
                check(a.rgb[3*(y*a.width+x)+k]==b.rgb[3*(y*a.width+a.width-1-x)+k],"Mirror changed image");

    const auto blocked=pair(.9,1,1.4,1.4);
    check(blocked.rgb==empty.rgb,"Visual evidence leaked through the wall");
    check(blocked.right>0 && blocked.right<a.right*.25,"Missing wall occlusion");
    check(a.right>pair(3.4,2,1.4,1.4).right,"Missing distance attenuation");
    check(std::abs(.25*a.left-pair(3.4,1,1.4,.7).left)<1e-14,"Unexpected speed scaling");
    const auto pcm=a.stereo(),reflected=b.stereo();
    check(pcm.size()==2*350*24 && pcm==a.stereo(),"Unstable PCM preview");
    check(energy(pcm,1)>energy(pcm,0) && energy(pcm,0)>0,"PCM pan missing");
    check(energy(pcm,1)>energy(blocked.stereo(),1),"PCM obstruction missing");
    for (std::size_t i=0;i<pcm.size();++i)
        check(pcm[i]==reflected[i^1],"PCM did not mirror");
    reject([&]{ empty.stereo(-1); });
    reject([&]{ empty.stereo(2001); });
    reject([&]{ senseCrowd(s,lone,0); });
    reject([&]{ senseCrowd(s,lone,2); });

    const CrowdSettings full{"Mesh",64,.14,1.4,.9,271828,true};
    CrowdSimulation sim(full);
    auto snapshot=sim.evaluate(124);
    auto view=senseCrowd(full,snapshot,34);
    sim.evaluate(600);
    auto same=senseCrowd(full,sim.evaluate(124),34);
    check(view.rgb==same.rgb && view.stereo()==same.stereo(),"Rewind changed sensory evidence");
    std::cout<<"First-person view and stereo cue tests passed. "<<view.summary()<<'\n';
}
