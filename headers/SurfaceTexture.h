#pragma once
#include "Color.h"
#include <string>
#include <vector>

namespace vxCore
{
struct UvFootprint
{
	v2s dx{0,0}, dy{0,0};
};

// Immutable after loading. Zero taps selects bilinear, one trilinear.
class SurfaceTexture
{
	struct Level
	{
		int width, height;
		std::vector<scalar> pixels;
	};
	std::vector<Level> levels;
	int channels, maxTaps;
	void buildLevels();
	Color bilinear(const Level &level, scalar u, scalar v) const;

public:
	SurfaceTexture(const std::string &path, bool albedo, int taps = 0);
	Color sample(scalar u, scalar v, const UvFootprint &footprint = {}) const;
};
}
