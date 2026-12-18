#pragma once

#include "Color.h"
#include <algorithm>
#include <cmath>

namespace vxCore
{
// Reserve a fixed pilot batch. Only subsequent independent samples enter
// the estimator, so its conditional mean is unchanged by the chosen count.
class AdaptivePilot
{
	scalar mean[3]{};
	scalar m2[3]{};
	unsigned n = 0;

public:
	static constexpr unsigned trials = 16;
	static constexpr unsigned minimum = 48;

	void add(const Color &value)
	{
		const scalar rgb[] = {value.r(), value.g(), value.b()};
		++n;
		for (unsigned c = 0; c < 3; ++c)
		{
			const scalar delta = rgb[c] - mean[c];
			mean[c] += delta / n;
			m2[c] += delta * (rgb[c] - mean[c]);
		}
	}

	unsigned budget(unsigned cap, scalar tolerance) const
	{
		if (n != trials || cap <= trials + minimum)
			return cap;
		unsigned kept = minimum;
		for (unsigned c = 0; c < 3; ++c)
		{
			// A small absolute floor avoids chasing relative noise near black.
			const scalar target = tolerance * (std::abs(mean[c]) + 0.02);
			const scalar required = m2[c] / ((n - 1) * target * target);
			if (!std::isfinite(required) || required >= cap - trials)
				return cap;
			if (required > kept)
				kept = static_cast<unsigned>(std::ceil(required));
		}
		return trials + kept;
	}
};
}
