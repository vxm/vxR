#pragma once
#include "Color.h"
#include <string>
#include <vector>

namespace vxCore
{
// Immutable after loading. Store linear RGB for color, one channel for data.
class SurfaceTexture
{
	int width = 0, height = 0, channels;
	std::vector<scalar> pixels;

public:
	SurfaceTexture(const std::string &path, bool albedo);
	Color sample(scalar u, scalar v) const;
};
}
