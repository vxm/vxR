#pragma once

#include <cstdint>

namespace vxCore
{
// A fixed budget chosen before tracing. A pixel in this window gets the
// same lens, BSDF and light samples as a uniform higher-budget frame.
struct DetailSamples
{
	unsigned x = 0, y = 0, width = 0, height = 0, samples = 0;

	bool valid(unsigned w, unsigned h, unsigned base) const
	{
		return !samples || (samples > base && width && height && x < w && y < h &&
							width <= w - x && height <= h - y);
	}

	bool contains(unsigned col, unsigned row) const
	{
		return col >= x && col - x < width && row >= y && row - y < height;
	}

	std::uint64_t extra(unsigned base) const
	{
		return samples ? std::uint64_t(width) * height * (samples - base) : 0;
	}
};
}
