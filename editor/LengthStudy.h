#pragma once
#import "InteractionComparison.h"
#include <filesystem>

namespace studio {
void lengthStudy(InteractionTrace *trace,InteractionSettings settings,const std::filesystem::path &out);
}
