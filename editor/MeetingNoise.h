#pragma once
#include <vector>

namespace studio::voice {
// Add 24 kHz interleaved stereo ambience. RMS is sqrt(mean(L²+R²)).
// The passing trolley raises the noise floor over [first,end). Use
// first=end=0 and matching RMS values for the room alone.
void addNoise(std::vector<double>& stereo,int first,int end,double roomRms,double elevatedRms);
}
