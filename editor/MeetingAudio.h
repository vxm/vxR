#pragma once
#import "InteractionComparison.h"
#include <functional>
#include <memory>
#include <vector>

namespace studio::voice {
constexpr int sampleRate=24000;
struct Speech {
    NSString *voice;
    double rate;
    std::vector<double> samples;
};
using Source=std::function<Speech(int seat,NSString *line,int frames)>;
using Cancel=std::function<bool()>;
struct Mix {
    NSData *wave;
    NSDictionary *report;
    NSArray<NSDictionary *> *active(double seconds) const;
};
struct Perspective {
    int listener=-1; // -1 is the original source monitor
    bool bypassDivider=false;
    bool operator==(const Perspective &b) const {
        return listener==b.listener && bypassDivider==b.bypassDivider;
    }
};
struct Performance;
// Bound playback memory to one performance and one listener's A/B pair.
struct Cache {
    std::shared_ptr<const Performance> take;
    int seat=-1;
    std::array<Mix,2> pair{};
};
Mix mix(InteractionComparison *run,const Source &source,Perspective view={},Cache *cache=nullptr);
Source localVoices(const Cancel &cancel);
NSString *prepare(InteractionComparison *run,NSString *comparisonLog,NSString *parent,
                  const Cancel &cancel,Mix &result,const Source &source={},Perspective view={},Cache *cache=nullptr);
void logEvent(NSString *folder,NSString *state,double seconds,NSString *message);
}
