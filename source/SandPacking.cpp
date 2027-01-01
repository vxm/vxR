#include "SandPacking.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vxCore::SandPacking
{
namespace
{
// Only visit sites whose possible jitter interval overlaps the swept box.
template<class Visit>
void sites(const v3s &a, const v3s &b, scalar radius, std::uint32_t seed, Visit visit)
{
	const auto lo = [radius](scalar x, scalar y) { return int(std::ceil(std::min(x,y)-radius-.7)); };
	const auto hi = [radius](scalar x, scalar y) { return int(std::floor(std::max(x,y)+radius-.3)); };
	for (int z = lo(a.z(),b.z()); z <= hi(a.z(),b.z()); ++z)
		for (int y = lo(a.y(),b.y()); y <= hi(a.y(),b.y()); ++y)
			for (int x = lo(a.x(),b.x()); x <= hi(a.x(),b.x()); ++x)
			{
				const auto id = site(x,y,z,seed);
				visit(v3s(x+jitter(id,0), y+jitter(id,10), z+jitter(id,20)));
			}
}
}

bool Packing::inRange(const v3s &p)
{
	constexpr scalar limit = std::numeric_limits<int>::max() - 8;
	return std::abs(p.x()) < limit && std::abs(p.y()) < limit && std::abs(p.z()) < limit;
}

Grain Packing::at(const v3s &p) const
{
	Grain grain;
	if (!inRange(p)) return grain;
	scalar best = radius * radius;
	sites(p, p, radius, seed, [&](const v3s &c) {
		const auto v = p-c;
		const scalar r2 = v.dot(v);
		if (r2 < best)
		{
			best = r2;
			grain = c;
		}
	});
	return grain;
}

Crossing Packing::next(const v3s &p, const v3s &d, const Grain &current) const
{
	Crossing result{2, {}, v3s::zero};
	if (!inRange(p)) return result;
	const scalar r2 = radius*radius;
	if (!current)
	{
		sites(p, p + d*result.distance, radius, seed, [&](const v3s &c) {
			const auto v = c-p;
			const scalar along = v.dot(d);
			if (!(along > 0)) return;
			const auto radial = v - d*along;
			const scalar h2 = r2 - radial.dot(radial);
			if (!(h2 > 0)) return;
			const scalar t = along - std::sqrt(h2);
			if (t > 0 && t <= result.distance)
				result = {t, c, (v-d*t).unit()};
		});
		return result;
	}

	const auto start = p - *current;
	const scalar along = start.dot(d);
	const auto radial = start - d*along;
	const scalar exit = std::sqrt(std::max(0., r2 - radial.dot(radial))) - along;
	result = {exit, {}, (start+d*exit).unit()};
	// The first bisector before the spherical exit is a flattened contact.
	sites(p, p+d*exit, radius, seed, [&](const v3s &c) {
		const auto delta = c - *current;
		const scalar speed = d.dot(delta);
		if (!(speed > 0)) return;
		const scalar t = (.5*delta.dot(delta) - start.dot(delta)) / speed;
		if (t > 0 && t < result.distance)
			result = {t, c, delta.unit()};
	});
	return result;
}
}
