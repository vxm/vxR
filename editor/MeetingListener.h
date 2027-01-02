#pragma once
#import "MeetingAudio.h"

namespace studio::voice {
// Immutable combined-branch utterances, already fitted to the shared
// clock. The only changing variables in a listening pair are the paths.
struct Performance {
    InteractionComparison *run;
    NSDictionary *report;
    std::array<std::vector<double>,8> clips;
};
NSData *encodeWave(const std::vector<double> &stereo,double gain);
std::array<Mix,2> listenerMixes(const Performance &performance,int seat);
}
