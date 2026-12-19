#include "Volume.h"
#include "Node.h"
#include "MathUtils.h"
#include "CompensatedSum.h"
#include "FileUtils.h"
#include "PerfStats.h"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
Volume::Volume(v3s low, v3s high, v3s absorption, scalar density)
	: m_low(low), m_high(high), m_extinction(absorption), m_density(density)
{
	for (unsigned i = 0; i < 3; ++i)
	{
		if (!(high[i] > low[i] && std::isfinite(high[i]-low[i])))
			throw std::invalid_argument("vxVolume needs finite, ordered bounds");
		if (!(absorption[i] >= 0 && std::isfinite(absorption[i])))
			throw std::invalid_argument("Invalid vxVolume absorption");
	}
	if (!(density >= 0 && std::isfinite(density)))
		throw std::invalid_argument("Invalid vxVolume density");
}

static size_t cellCount(const std::array<int,3> &size)
{
	size_t count = 1;
	for (int n : size)
	{
		if (n <= 0 || count > std::vector<scalar>().max_size()/n)
			throw std::invalid_argument("Invalid vxVolume grid dimensions");
		count *= n;
	}
	return count;
}

void Volume::setGrid(std::array<int,3> size, std::vector<scalar> densities)
{
	if (densities.size() != cellCount(size))
		throw std::invalid_argument("vxVolume density count does not match resolution");
	for (auto d : densities)
		if (!(d >= 0 && std::isfinite(d)))
			throw std::invalid_argument("Invalid vxVolume cell density");
	m_size = size;
	m_cells = std::move(densities);
}

Volume Volume::read(const Node &node)
{
	const auto attributes = node.attributes();
	auto find = [&](const std::string &key) -> const Value * {
		for (const auto &[name, value] : attributes)
			if (name == key)
				return &value;
		return nullptr;
	};
	auto vector = [&](const std::string &key) {
		const auto *v = find(key);
		if (!v || v->valueType != ValueType::kVector3d)
			throw std::invalid_argument(node.name() + " needs a triplet for " + key);
		return v->asVector3d();
	};
	auto number = [&](const std::string &key, scalar fallback) {
		const auto *v = find(key);
		if (!v) return fallback;
		if (v->valueType == ValueType::kScalar) return v->asScalar();
		if (v->valueType == ValueType::kInt) return scalar(v->asInt());
		throw std::invalid_argument(node.name() + " needs a number for " + key);
	};
	Volume volume(vector("boundsMin"), vector("boundsMax"), vector("absorption"), number("density", 1));
	if (find("scattering") || find("anisotropy"))
		volume.setScattering(vector("scattering"), number("anisotropy", 0));
	const scalar orders = number("scatterOrders", 1);
	if (!(orders >= 1 && orders <= 16 && orders == std::floor(orders)))
		throw std::invalid_argument("vxVolume scatterOrders must be an integer from 1 to 16");
	volume.m_orders = static_cast<int>(orders);
	const auto *file = find("densityFile");
	if (!file && !find("resolution")) return volume;
	if (!file || file->valueType != ValueType::kString)
		throw std::invalid_argument(node.name() + " needs a densityFile");
	const auto resolution = vector("resolution");
	std::array<int,3> size;
	for (unsigned i = 0; i < 3; ++i)
	{
		const scalar n = resolution[i];
		if (!(n > 0 && n <= std::numeric_limits<int>::max() && std::floor(n) == n))
			throw std::invalid_argument(node.name() + " needs a positive integer resolution");
		size[i] = int(n);
	}
	const size_t count = cellCount(size);
	const auto path = FileUtils::resolve(file->asString());
	std::ifstream input(path);
	if (!input) throw std::invalid_argument("Cannot read volume densities from " + path);
	// Grow only as data arrives, even for a malformed oversized header.
	std::vector<scalar> cells;
	scalar d;
	while (cells.size() < count && input >> d)
		cells.push_back(d);
	if (cells.size() != count || (input >> std::ws).peek() != EOF)
		throw std::invalid_argument("Expected " + std::to_string(count) + " densities in " + path);
	volume.setGrid(size, std::move(cells));
	return volume;
}

scalar Volume::integrate(const Ray &ray, scalar limit, scalar *target) const
{
	if (!(limit > 0 && m_density > 0)) return 0;
	const auto p = ray.origin();
	const auto dir = ray.direction();
	const scalar speed = dir.length();
	if (!(speed > 0)) return 0;
	scalar enter = 0, leave = limit / speed;
	for (unsigned i = 0; i < 3; ++i)
	{
		if (dir[i] == 0)
		{
			if (p[i] < m_low[i] || p[i] >= m_high[i]) return 0;
			continue;
		}
		scalar a = (m_low[i] - p[i]) / dir[i];
		scalar b = (m_high[i] - p[i]) / dir[i];
		if (a > b) std::swap(a,b);
		enter = std::max(enter, a);
		leave = std::min(leave, b);
		if (leave <= enter) return 0;
	}
	PERF_COUNT(kVolumeSegments);
	const scalar scale = speed*m_density;
	if (m_cells.empty())
	{
		if (target) *target = enter*speed + *target/m_density;
		return (leave - enter)*scale;
	}

	// 3D DDA in the clipped interval. Recompute crossings from integer
	// planes to avoid accumulated step error and advance tied axes together.
	int cell[3], step[3];
	scalar next[3], width[3];
	for (unsigned i = 0; i < 3; ++i)
	{
		width[i] = (m_high[i]-m_low[i])/m_size[i];
		const scalar u = std::fma(enter, dir[i], p[i]-m_low[i])/width[i];
		cell[i] = int(std::clamp(std::floor(u), scalar(0), scalar(m_size[i]-1)));
		step[i] = dir[i] < 0 ? -1 : 1;
	}
	auto crossing = [&](unsigned i) {
		const int face = cell[i] + (step[i] > 0);
		if (dir[i] == 0 || face == 0 || face == m_size[i]) return leave;
		return std::fma(scalar(face), width[i], m_low[i]-p[i])/dir[i];
	};
	for (unsigned i = 0; i < 3; ++i) next[i] = crossing(i);

	CompensatedSum sum;
	while (enter < leave)
	{
		PERF_COUNT(kVolumeCells);
		const scalar end = std::min({leave, next[0], next[1], next[2]});
		const auto index = (size_t(cell[2])*m_size[1]+cell[1])*m_size[0]+cell[0];
		const scalar density = m_cells[index];
		if (density > 0 && end > enter)
		{
			const auto before = sum.value();
			sum.add((end-enter)*scale*density);
			if (target && sum.value() > *target)
			{
				*target = enter*speed + std::max(scalar(0), *target-before)/(m_density*density);
				return sum.value();
			}
		}
		if (end >= leave) break;
		for (unsigned i = 0; i < 3; ++i)
			if (next[i] <= end)
			{
				cell[i] += step[i];
				next[i] = crossing(i);
			}
		enter = std::max(enter, end);
	}
	if (target) *target = leave*speed;
	return sum.value();
}

void Volume::setScattering(v3s coefficient, scalar g)
{
	if (!(std::abs(g) < 1))
		throw std::invalid_argument("vxVolume anisotropy must be between -1 and 1, exclusive");
	const auto extinction = m_extinction - m_scattering + coefficient;
	for (unsigned i = 0; i < 3; ++i)
		if (!(coefficient[i] >= 0 && std::isfinite(extinction[i])))
			throw std::invalid_argument("Invalid vxVolume scattering coefficient");
	m_extinction = extinction;
	m_scattering = coefficient;
	m_g = g;
}

scalar Volume::phase(scalar cosine) const
{
	// Henyey-Greenstein in the same travel convention as Subsurface::scatter.
	const scalar a = std::abs(m_g);
	const scalar c = std::clamp(m_g < 0 ? -cosine : cosine, -1., 1.);
	const scalar d = (1-a)*(1-a) + 2*a*(1-c);
	return (1-a)*(1+a) / (4*MathUtils::PI*d*std::sqrt(d));
}

Color Volume::sample(const Ray &ray, scalar limit, scalar total, scalar u, scalar &distance) const
{
	// Invert the truncated exponential in integrated density space. The
	// minimum extinction keeps the per-channel residual exponential <= 1.
	const scalar rate = std::min({m_extinction.x(), m_extinction.y(), m_extinction.z()});
	const scalar probability = -std::expm1(-rate*total);
	const scalar normalizer = probability > 0 ? probability/rate : total;
	const scalar depth = probability > 0 ? -std::log1p(-u*probability)/rate : u*total;
	distance = depth;
	integrate(ray, limit, &distance);
	auto weight = [&](unsigned i) {
		return normalizer * m_scattering[i] * std::exp(-(m_extinction[i]-rate)*depth);
	};
	return Color(weight(0), weight(1), weight(2), 1);
}

Color Volume::transmit(const Color &energy, scalar columnDensity) const
{
	if (!(columnDensity > 0)) return energy;
	auto tr = [&](scalar sigma) { return sigma == 0 ? 1.0 : std::exp(-sigma * columnDensity); };
	return energy * Color(tr(m_extinction.x()), tr(m_extinction.y()), tr(m_extinction.z()), 1);
}
}
