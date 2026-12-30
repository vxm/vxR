#pragma once

#include "CrowdSimulation.h"

namespace studio {

// One local observation from an already evaluated snapshot. No simulator
// access, forecast data, system audio, microphones or image files.
struct CrowdSenses {
    static constexpr int width=224,height=140,sampleRate=24000;
    std::vector<unsigned char> rgb; // Top-down sRGB preview of the doorway.
    double left=0,right=0; // Relative footfall energy at the two ears.
    std::string summary() const;
    // A sonification of this frozen sample. Interleaved signed stereo PCM.
    std::vector<std::int16_t> stereo(int milliseconds=350) const;
private:
    struct Footfall {
        double left,right,pan,speed,transmission,distance;
        std::uint64_t seed;
    };
    std::vector<Footfall> sounds;
    friend CrowdSenses senseCrowd(const CrowdSettings &,const InstanceSnapshot &,std::size_t);
};

CrowdSenses senseCrowd(const CrowdSettings &,const InstanceSnapshot &,std::size_t agentID);

} // namespace studio
