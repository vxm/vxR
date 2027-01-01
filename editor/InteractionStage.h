#pragma once

#include <string>
#include <vector>

namespace studio {

struct StageSeat {
    std::string name;
    double x, z;
    unsigned color; // 0xRRGGBB
};

struct InteractionStage {
    std::vector<StageSeat> seats;
    int speaker = -1, observer = -1;
    int dividerCm = 0; // Top above the floor, in whole grid cells. Zero removes it.
    int concurrent = -1; // Other voice at the selected instant, if any.
    bool silent = false; // The selected seat lost its slot to that voice.
    double dividerTop() const { return dividerCm/100.0; }
};

inline constexpr double stageEyeY = 1.42;
inline constexpr double stageHeadRadius = 0.16;
inline constexpr double stageScreenHalfWidth = 0.46, stageScreenHalfDepth = 0.035;
inline constexpr double stageScreenBottom = 0.79, stageScreenTop = 1.78;

// Self-contained vxR scene. A negative observer index selects the overview.
std::string interactionScene(const InteractionStage &stage);

} // namespace studio
