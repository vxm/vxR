#pragma once

#include "Color.h"
#include <algorithm>
#include <cmath>

namespace vxCore
{
// The pilot always has weight trials/cap, independent of what it observes.
// A bright pilot path therefore survives even when it changes the budget.
class AdaptivePilot
{
	scalar mean[3]{};
	scalar m2[3]{};
	scalar peak[3]{};
	unsigned n = 0;
	bool specularRisk = false;

public:
	static constexpr unsigned trials = 32;
	static constexpr unsigned minimum = 48;

	void markSpecularRisk() { specularRisk = true; }

	void add(const Color &value)
	{
		const scalar rgb[] = {value.r(), value.g(), value.b()};
		++n;
		for (unsigned c = 0; c < 3; ++c)
		{
			peak[c] = std::max(peak[c], rgb[c]);
			const scalar delta = rgb[c] - mean[c];
			mean[c] += delta / n;
			m2[c] += delta * (rgb[c] - mean[c]);
		}
	}

	bool highlightRisk() const
	{
		if (specularRisk)
			return true;
		for (unsigned c = 0; c < 3; ++c)
			if (peak[c] > 1 && peak[c] > 6 * (std::abs(mean[c]) + 0.02))
				return true;
		return false;
	}

	unsigned budget(unsigned cap, scalar tolerance) const
	{
		if (n != trials || cap <= trials + minimum || highlightRisk())
			return cap;
		unsigned kept = minimum;
		for (unsigned c = 0; c < 3; ++c)
		{
			const scalar target = tolerance * (std::abs(mean[c]) + 0.02);
			const scalar required = m2[c] / ((n - 1) * target * target);
			if (!std::isfinite(required) || required >= cap)
				return cap;
			// For k fresh paths the estimated variance is proportional to
			// (n + (cap-n)^2/k) / cap^2. Solve for k at the requested error.
			const scalar remaining = cap - n;
			const scalar fresh = required * remaining * remaining /
				(scalar(cap) * cap - required * n);
			if (fresh >= remaining)
				return cap;
			if (fresh > kept)
				kept = static_cast<unsigned>(std::ceil(fresh));
		}
		return trials + kept;
	}

	static scalar freshWeight(unsigned cap, unsigned budget)
	{
		return budget == cap ? 1 : scalar(cap - trials) / (budget - trials);
	}
};
}
