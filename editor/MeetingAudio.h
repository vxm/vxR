#pragma once
#import "InteractionComparison.h"
#include <functional>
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
// Render the combined branch at the speakers, before room propagation.
// Tests can supply a deterministic source without using the speech service.
Mix mix(InteractionComparison *run,const Source &source);
Source localVoices(const Cancel &cancel);
NSString *prepare(InteractionComparison *run,NSString *comparisonLog,NSString *parent,
                  const Cancel &cancel,Mix &result,const Source &source={});
void logEvent(NSString *folder,NSString *state,double seconds,NSString *message);
}
