#pragma once
#include "Mis.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>

namespace vxCore
{
// Two Snell constraints reduced by spherical symmetry. In the plane of
// receiver, center and sampled sun, incidence i determines both vertices.
// theta is the angle at the receiver, g the signed outgoing deflection
// relative to the axis (positive means crossing to the opposite azimuth).
class SphereManifold
{
	static constexpr scalar eta = 1.5;
	v3s axis = v3s::zero, sun = v3s::zero;
	scalar k = 0, omega = 0, fold = 0, minimum = 0, maximum = 0;

	scalar theta(scalar i) const { return std::asin(std::sin(i) / k); }
	scalar g(scalar i) const
	{
		return 2 * (i - std::asin(std::sin(i) / eta)) - theta(i);
	}
	scalar derivative(scalar i) const
	{
		const scalar c = std::cos(i);
		return 2 - 2*c/std::sqrt(eta*eta - 1 + c*c) - c/std::sqrt(k*k - 1 + c*c);
	}
	int roots(scalar a) const
	{
		return int(a < maximum) + int(-a > minimum) + int(-a > minimum && -a < maximum);
	}

public:
	bool prepare(const v3s &direction, scalar distanceOverRadius, const v3s &light, scalar solidAngle)
	{
		omega = 0;
		if (!(distanceOverRadius > 1 && solidAngle > 0))
			return false;
		k = distanceOverRadius;
		axis = direction;
		sun = light.unit();
		fold = minimum = 0;
		maximum = g(MathUtils::PI / 2);
		// g' increases monotonically. Near the sphere the negative branch
		// folds back, so one light direction can have three preimages.
		if (k < eta)
		{
			scalar lo = 0, hi = MathUtils::PI / 2;
			for (int j = 0; j < 48; ++j)
			{
				const scalar mid = (lo + hi) / 2;
				if (derivative(mid) < 0) lo = mid;
				else hi = mid;
			}
			fold = (lo + hi) / 2;
			minimum = g(fold);
		}
		const scalar extent = std::max(-minimum, maximum);
		const scalar radius = std::acos(std::clamp(1 - solidAngle/(2*MathUtils::PI), -1., 1.));
		if (extent + radius < MathUtils::PI && axis.dot(sun) < std::cos(extent + radius))
			return false;
		omega = solidAngle;
		return true;
	}

	bool solve(const v3s &light, scalar choice, v3s &dir) const
	{
		if (!omega) return false;
		const scalar z = axis.dot(light);
		const auto radial = light - axis*z;
		const scalar a = std::atan2(radial.length(), z);
		const int count = roots(a);
		if (!count || !(a > 0)) return false;
		int branch = std::min(count-1, int(choice*count));
		const bool positive = a < maximum && branch-- == 0;
		const bool descending = !positive && branch == 0;
		const scalar goal = positive ? a : -a;
		scalar lo = descending ? 0 : fold;
		scalar hi = descending ? fold : MathUtils::PI / 2;
		scalar i = (lo + hi) / 2;
		for (int j = 0; j < 60; ++j)
		{
			const scalar residual = g(i) - goal;
			if (std::abs(residual) < 2e-15) break;
			if ((residual < 0) != descending) lo = i;
			else hi = i;
			const scalar step = i - residual / derivative(i);
			i = step > lo && step < hi ? step : (lo + hi) / 2;
		}
		const scalar t = theta(i);
		dir = (axis*std::cos(t) + radial.unit()*(positive ? -std::sin(t) : std::sin(t))).unit();
		return true;
	}

	scalar pdf(const v3s &dir) const
	{
		if (!omega || axis.dot(dir) <= 0) return 0;
		const auto radial = dir - axis*axis.dot(dir);
		const scalar s = radial.length();
		if (!(s > 0 && k*s < 1)) return 0;
		const scalar i = std::asin(k*s);
		const scalar angle = g(i);
		const auto light = axis*std::cos(angle) - radial.unit()*std::sin(angle);
		const int count = roots(std::abs(angle));
		if (!count || !Mis::sunDiskPdf(light, sun, omega)) return 0;
		// d omega_light / d omega_receiver, including the polar factors.
		const scalar jac = std::abs(std::sin(angle)*derivative(i)*k*axis.dot(dir)/(s*std::cos(i)));
		return jac / (omega*count);
	}
};
}
