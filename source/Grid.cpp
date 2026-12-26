#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "CellMarcher.h"
#include "Bevel.h"
#include "CirclesMap.h"
#include "Curvature.h"
#include "Cylinder.h"
#include "Grid.h"
#include "MathUtils.h"
#include "PerfStats.h"

#include "Color.h"

#include <algorithm>
#include <cmath>

std::mutex gridMutex;

using namespace vxCore;

void Grid::setBlockVariation(scalar amount)
{
	if (!(amount >= 0 && amount <= 1))
		throw std::invalid_argument("grid blockVariation must be in [0, 1]");
	m_blockVariation = amount;
}

void Grid::setCircleStrength(scalar amount)
{
	if (!(amount >= 0 && amount <= 1))
		throw std::invalid_argument("grid circleStrength must be in [0, 1]");
	m_circleStrength = amount;
}

Color Grid::blockColor(const VoxelData &data, long x, long y, long z) const
{
	// Bit 7 is the active flag written by setByte. The color lives below it.
	const Color base = Color::indexColor(data.byte() & 0x7f) * m_color;
	if (m_blockVariation == 0)
		return base;

	// The cube fits a signed 64-bit index, hence 21 bits per coordinate.
	// SplitMix64 on the local coordinates never touches a path's RNG stream.
	std::uint64_t h = (std::uint64_t(x) << 42) | (std::uint64_t(y) << 21) | std::uint64_t(z);
	h += 0x9e3779b97f4a7c15ULL;
	h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
	h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
	h ^= h >> 31;
	// Four disjoint fractions in [-1, 1]. A shared value supplies seven
	// eighths of each channel's variation, leaving a small shift in hue.
	const auto sample = [h](unsigned shift) {
		return ((h >> shift) & 0xffffU) * (2.0 / 65535.0) - 1.0;
	};
	const scalar value = 0.875 * sample(0);
	const auto channel = [&](scalar c, unsigned shift) {
		const scalar gain = 1 + m_blockVariation * (value + 0.125 * sample(shift));
		return std::clamp(c * gain, 0.0, 1.0);
	};
	return {channel(base.r(), 16), channel(base.g(), 32), channel(base.b(), 48), base.alpha()};
}

Color Grid::faceColor(const Collision &hit, const Color &brick) const
{
	// Retain the existing stud seam exactly once, including its alpha.
	if (m_studs && hit.normal().y() > scalar(0.5))
	{
		const auto &uv = hit.uv();
		const scalar edge = std::min(std::min(uv.x(), scalar(1.0) - uv.x()),
									  std::min(uv.y(), scalar(1.0) - uv.y()));
		if (edge < scalar(0.08))
		{
			return brick * scalar(0.72);
		}
	}
	if (m_circleStrength == 0)
		return brick;
	const scalar gain = m_circlePattern == CirclesMap::Pattern::Rings ? 1.18 :
						m_circlePattern == CirclesMap::Pattern::Disk ? 1.14 : 1.10;
	const Color inner = brick * gain;
	const Color pattern = CirclesMap(m_circlePattern).compute(hit, inner, brick);
	const auto mix = [this](scalar base, scalar paint) {
		return std::clamp(base + m_circleStrength * (paint - base), 0.0, 1.0);
	};
	return {mix(brick.r(), pattern.r()), mix(brick.g(), pattern.g()),
			mix(brick.b(), pattern.b()), brick.alpha()};
}

namespace
{

bool studHit(const Ray &ray, const v3s &voxelCenter, scalar voxelSize, Collision &hit, scalar bevel)
{
	const v3s base(voxelCenter.x(),
				   voxelCenter.y() + voxelSize * scalar(0.5), voxelCenter.z());
	return Cylinder::intersectStanding(ray, base,
									   voxelSize * Grid::kStudRadiusScale,
									   voxelSize * Grid::kStudHeightScale,
									   hit, bevel) == 1;
}

bool wallWindow(const v3s &pos, const v3s &roomMin, const v3s &roomMax)
{
	const scalar low0 = roomMin.y() + scalar(0.40);
	const scalar low1 = low0 + scalar(0.64);
	const scalar high0 = low1 + scalar(0.22);
	const scalar high1 = high0 + scalar(0.58);
	const bool low = pos.y() >= low0 && pos.y() <= low1;
	const bool high = pos.y() >= high0 && pos.y() <= high1;
	if (!low && !high)
	{
		return false;
	}

	auto opening = [](scalar p, scalar lo, scalar hi) {
		const scalar span = hi - lo;
		if (span < scalar(1e-4))
		{
			return false;
		}
		const scalar u = (p - lo) / span;
		const scalar centers[3] = {scalar(0.22), scalar(0.50), scalar(0.78)};
		for (const scalar center : centers)
		{
			if (std::abs(u - center) < scalar(0.095))
			{
				return true;
			}
		}
		return false;
	};

	const bool xWall = pos.x() < roomMin.x() || pos.x() > roomMax.x();
	const bool zWall = pos.z() < roomMin.z() || pos.z() > roomMax.z();
	if (xWall && pos.z() >= roomMin.z() && pos.z() <= roomMax.z() &&
		opening(pos.z(), roomMin.z(), roomMax.z()))
	{
		return true;
	}
	if (zWall && pos.x() >= roomMin.x() && pos.x() <= roomMax.x() &&
		opening(pos.x(), roomMin.x(), roomMax.x()))
	{
		return true;
	}
	return false;
}

} // namespace

#define DBL_EPSILON 1e-12
#define DRAWBBOX 0

namespace
{
// -1 means "not decided yet, ask the environment".
std::atomic<int> g_traversal{-1};

Grid::Traversal currentTraversal()
{
	int mode = g_traversal.load(std::memory_order_relaxed);
	if (mode < 0)
	{
		const char *env = std::getenv("VXR_GRID");
		mode = (env && std::strcmp(env, "ref") == 0)
				   ? static_cast<int>(Grid::Traversal::kReference)
				   : static_cast<int>(Grid::Traversal::kAuto);
		g_traversal.store(mode, std::memory_order_relaxed);
	}
	return static_cast<Grid::Traversal>(mode);
}
} // namespace

void Grid::setTraversal(Traversal mode)
{
	g_traversal.store(static_cast<int>(mode), std::memory_order_relaxed);
}

Grid::Traversal Grid::traversal() { return currentTraversal(); }

Geometry *Grid::getVisibleVoxelGeo() const { return m_visibleVoxelGeo; }

void Grid::setVisibleVoxelGeo(Geometry *visibleVoxelGeo)
{
	m_visibleVoxelGeo = visibleVoxelGeo;
}

Grid::Grid() : Grid(v3s::zero, 1.0) {}

Grid::Grid(const v3s &position, scalar size) : m_position(position)
{
	setSize(size);
	createGridData(5);
	initialize();
}

Grid::Grid(scalar x, scalar y, scalar z, scalar size)
	: Grid(v3s(x, y, z), size)
{
}

void Grid::updateBB() { m_bb->set(m_position, m_size); }

void Grid::createGridData(const long resolution)
{
	m_occValid = false;
	const auto limit = std::min<std::size_t>(m_data.max_size(), std::numeric_limits<long>::max());
	if (resolution <= 0 || limit / resolution / resolution < static_cast<std::size_t>(resolution))
		throw std::invalid_argument("grid resolution must be positive and its cube must fit the index range");
	m_data.resize(static_cast<std::size_t>(resolution) * resolution * resolution);
	m_resolution = resolution;
	m_c_resXres = resolution * resolution;
	m_c_resXresXres = m_c_resXres * resolution;
	setBoxSize();
}

void Grid::setResolution(long resolution)
{
	if (resolution != m_resolution)
	{
		createGridData(resolution);
		updateCaches();
	}
}

void Grid::setSize(const scalar size)
{
	m_size = size;
	setBoxSize();
	updateBB();
}

long Grid::size() const { return m_size; }

void Grid::setPosition(const v3s &position)
{
	m_position = position;
	updateBB();
}

v3s Grid::position() const { return m_position; }

long Grid::resolution() const { return m_resolution; }

void Grid::setBoxSize()
{
	m_c_voxelSize = m_size / scalar(m_resolution);
	m_c_halfVoxelSize = m_c_voxelSize / scalar(2.0);
}

void Grid::createDiagonals(unsigned char colorIndex)
{
	long rMO = m_resolution - 1;
	for (long i = 0; i < m_resolution; i++)
	{
		vxAt(i, i, i).setByte(colorIndex);
		vxAt(rMO - i, rMO - i, i).setByte(colorIndex);
		vxAt(i, rMO - i, rMO - i).setByte(colorIndex);
		vxAt(rMO - i, i, rMO - i).setByte(colorIndex);
	}
}

void Grid::dumpFileInMemory(const std::string &fileName)
{
	m_occValid = false;
	std::ifstream file(fileName, std::ios::binary);
	file.seekg(0, std::ios::end);
	std::streamsize size = file.tellg();
	file.seekg(0, std::ios::beg);

	if (size > (std::streamsize)m_data.size())
	{
		std::cout << "Error, trying to dump long file to memory " << fileName
				  << std::endl;
		return;
	}

	std::vector<char> buffer(size);
	if (file.read((char *)&(m_data[0]), size))
	{
		/* worked! */
	}

	file.close();
}

void Grid::dumpNumericTypeInMemory()
{
	m_occValid = false;
	using numType = int;
	auto p = (void *)&m_data[0];
	new (p) numType(std::numeric_limits<numType>::max());
}

///////////////////////////////////
///////////////////////////////////

unsigned int Grid::neighboursAlive(long long idx)
{
	long retx;
	long rety;
	long retz;

	getComponentsOfIndex(idx, retx, rety, retz);

	unsigned int ret{0u};

	for (auto x = retx - 1l; x < retx + 2; ++x)
		for (auto y = rety - 1l; y < rety + 2; ++y)
			for (auto z = retz - 1l; z < retz + 2; ++z)
			{
				if (retx == x && rety == y && retz == z)
				{
					continue;
				}

				if (x >= (long)m_resolution || y >= (long)m_resolution ||
					z >= (long)m_resolution || x < 0 || y < 0 || z < 0)
				{
					continue;
				}

				auto ind = index(x, y, z);
				ret += vxAt(ind).active() ? 1u : 0u;
			}

	return ret;
}

long long Grid::legolizeColors()
{
	m_occValid = false;
	std::vector<Color> colors;

	int k = 0;
	int i = 0;

	int r = 124;

	for (auto &d : m_data)
	{
		if (d.active())
		{
			d.setByte(k % 19);
			if (i % r == 0)
			{
				k++;
			}
			i++;
		}
	}

	return 0;
}

long long Grid::playGameOfLife()
{
	m_occValid = false;
	long long idx{0ull};
	long long newLife{0ul};

	for (auto &d : m_data)
	{
		auto pop = neighboursAlive(idx);

		if (d.activeBit(7))
		{
			if (pop == 1)
			{
				markCellAsDead(d);
			}

			if (pop == 3)
			{
				markCellAsDead(d);
			}

			if (pop == 5)
			{
				markCellAsDead(d);
			}

			if (pop == 7)
			{
				markCellAsDead(d);
			}
		}
		else
		{
			if (pop == 6)
			{
				markCellForGenesis(d);
				newLife++;
			}
		}
		idx++;
	}
	return newLife;
}

void Grid::markCellAsDead(VoxelData &cell)
{
	cell.c = 0b0000'0000;
	cell.activateBit(4);
}

void Grid::markCellForGenesis(VoxelData &cell)
{
	cell.c = 0b0000'0000;
	cell.activateBit(6);
}

long long Grid::killTheDead()
{
	m_occValid = false;
	long long deadCells{0ull};
	for (auto &d : m_data)
	{
		unsigned char tm = d.c;
		if (d.activeBit(4))
		{
			d.deactivate();
			deadCells++;
			continue;
		}

		if (d.activeBit(6))
		{
			d.activate();
			continue;
		}

		if (!d.activeBit(7))
		{
			tm >>= 1;
		}

		d.c = tm;
	}

	return deadCells;
}

void Grid::createCorners(unsigned char colorIndex)
{
	auto rMO = m_resolution - 1;
	vxAt(rMO, rMO, rMO).setByte(colorIndex);
	vxAt(rMO, rMO, 0).setByte(colorIndex);
	vxAt(rMO, 0, rMO).setByte(colorIndex);
	vxAt(rMO, 0, 0).setByte(colorIndex);
	vxAt(0, rMO, rMO).setByte(colorIndex);
	vxAt(0, rMO, 0).setByte(colorIndex);
	vxAt(0, 0, rMO).setByte(colorIndex);
	vxAt(0, 0, 0).setByte(colorIndex);
}

void Grid::createGround(scalar y_threshold, unsigned char colorIndex)
{
	m_occValid = false;
	int i = 0;
	for (auto &it : m_data)
	{
		if (getVoxelPosition(i).y() < y_threshold)
		{
			it.setByte(colorIndex);
		}

		i++;
	}
}

void Grid::createRoof(long offset, unsigned char colorIndex)
{
	if (offset >= m_resolution)
	{
		return;
	}

	for (long i = 0; i < m_resolution; i++)
	{
		for (long j = 0; j < m_resolution; j++)
		{
			vxAt(i, (m_resolution - offset - 1), j).setByte(colorIndex);
		}
	}
}

void Grid::createEdges(unsigned char colorIndex)
{
	long resminusone = m_resolution - 1;
	for (long i = 0; i < m_resolution; i++)
	{
		vxAt(i, 0, 0).setByte(colorIndex);
		vxAt(i, resminusone, resminusone).setByte(colorIndex);
		vxAt(i, 0, resminusone).setByte(colorIndex);
		vxAt(i, resminusone, 0).setByte(colorIndex);

		vxAt(0, i, 0).setByte(colorIndex);
		vxAt(resminusone, i, resminusone).setByte(colorIndex);
		vxAt(0, i, resminusone).setByte(colorIndex);
		vxAt(resminusone, i, 0).setByte(colorIndex);

		vxAt(0, 0, i).setByte(colorIndex);
		vxAt(resminusone, resminusone, i).setByte(colorIndex);
		vxAt(resminusone, 0, i).setByte(colorIndex);
		vxAt(0, resminusone, i).setByte(colorIndex);
	}
}

void Grid::fill(unsigned char colorIndex)
{
	m_occValid = false;
	for (long i = 0; i < m_data.size(); i++)
	{
		vxAt(i).setByte(colorIndex);
	}
}

void Grid::createSphere(scalar x, scalar y, scalar z, const scalar radio,
						unsigned char colorIndex)
{
	createSphere(v3s{(scalar)x, (scalar)y, (scalar)z}, radio, colorIndex);
}

bool Grid::getRandomBoolean(scalar ratio)
{
	scalar num = std::pow(MU::getRand(), 1.0 / ratio);
	return num > .5;
}

void Grid::createRandom(scalar ratio, scalar y_threshold)
{
	m_occValid = false;
	int i = 0;
	for (auto &it : m_data)
	{
		if (MU::getBoolRand(ratio) && getVoxelPosition(i).y() < y_threshold)
		{
			it.setByte((unsigned int)MU::getRand(25.0));
		}

		i++;
	}
}

void Grid::addFractal(const Fractal &shape)
{
	if (!(shape.width > 0 && shape.depth > 0) ||
		!std::isfinite(shape.roll) || !std::isfinite(shape.width) || !std::isfinite(shape.depth) ||
		!std::isfinite(shape.center.x()) || !std::isfinite(shape.center.y()) ||
		!std::isfinite(shape.center.z()) || shape.iterations < 1 ||
		!(shape.noiseRelief >= 0 && shape.noiseRelief <= 1) ||
		!(shape.orbitRelief >= 0 && shape.orbitRelief <= 1) ||
		!(shape.trapRadius >= 0 && shape.trapRadius <= 2) ||
		shape.terraces < 0 || shape.axis < 0 || shape.axis > 2 ||
		shape.bands < 0 || shape.bands >= shape.iterations)
		throw std::invalid_argument("invalid Mandelbrot dimensions, axis, iteration count or relief");
	const auto badColor = [](int p) { return p < 0 || p >= 25; };
	if (badColor(shape.palette) || badColor(shape.rimPalette) ||
		std::any_of(shape.layerPalette.begin(), shape.layerPalette.end(), badColor))
		throw std::invalid_argument("Mandelbrot palette entries must be in [0, 24]");

	// Rotate the XY sampling plane cyclically for relief along X or Y.
	const int w = shape.axis, u = (w + 1) % 3, v = (w + 2) % 3;
	const v3s origin = getVoxelPosition(0, 0, 0);
	const auto coord = [&](int axis, long i) {
		return origin[axis] + i * m_c_voxelSize - shape.center[axis];
	};
	// Layer heights are measured from the original back plane. Clipping
	// the shape to the grid must not rescale its terraces or colors.
	// Mirror just the extrusion coordinate so clipping, palette order and
	// escape relief are identical for positive and negative growth.
	const auto layer = [&](long k) { return shape.positive ? m_resolution - 1 - k : k; };
	const auto axial = [&](long k) {
		return shape.positive ? -coord(w, layer(k)) : coord(w, k);
	};
	const scalar half = shape.depth * 0.5;
	long first = 0, end = m_resolution;
	while (first < end && axial(first) < -half)
		++first;
	while (end > first && axial(end - 1) >= half)
		--end;
	if (first == end)
		return;

	// One small depth lookup per shape, shared by every orbit.
	std::vector<unsigned char> colors;
	if (!shape.layerPalette.empty())
	{
		for (long k = first; k < end; ++k)
		{
			const scalar t = std::clamp((half - axial(k)) / shape.depth, 0.0, 1.0);
			const auto layer = static_cast<std::size_t>(t * shape.layerPalette.size());
			colors.push_back(shape.layerPalette[std::min(layer, shape.layerPalette.size() - 1)]);
		}
	}

	m_occValid = false;
	const scalar angle = std::remainder(shape.roll, 360.0) * (MU::PI / 180.0);
	const scalar cs = std::cos(angle), sn = std::sin(angle);
	long cell[3];
	for (long j = 0; j < m_resolution; ++j)
	{
		cell[v] = j;
		const scalar y = coord(v, j) / shape.width * 3.2;
		if (std::abs(y) > 2.27)
			continue;
		for (long i = 0; i < m_resolution; ++i)
		{
			cell[u] = i;
			// Inverse rotate the sample in the plane of the section.
			// Viewed along +Z, negative X is to the right.
			const scalar x = coord(u, i) / shape.width * 3.2;
			const scalar ci = cs * y - sn * x;
			const scalar cr = -(cs * x + sn * y) - 0.5;
			if (std::abs(ci) > 1.6 || cr < -2.1 || cr > 1.1)
				continue;
			scalar re = 0, im = 0, nearest = 1;
			int steps = 0;
			while (steps < shape.iterations)
			{
				const scalar next = re * re - im * im + cr;
				im = 2 * re * im + ci;
				re = next;
				const scalar radius2 = re * re + im * im;
				if (radius2 > 4)
					break;
				const scalar distance = std::abs(std::sqrt(radius2) - shape.trapRadius);
				nearest = std::min(nearest, distance);
				++steps;
			}
			const bool inside = steps == shape.iterations;
			if (!inside && (shape.bands == 0 || steps < shape.bands))
				continue;

			// Longer escape times build higher exterior shelves. Inside the
			// set, the closest approach to a circle carves the upper region.
			scalar height = inside ? 1 - shape.orbitRelief * nearest
				: (1 - shape.orbitRelief) * (1 - scalar(shape.bands) / (steps + 1));
			if (shape.noiseRelief > 0)
			{
				// Erode the profile at three scales in the sampling plane.
				// The complex coordinates are bounded and independent of grid pitch.
				const auto broad = MU::noise3(2.1*x, 2.1*y, .3, 361);
				const auto fine = MU::noise3(6*x, 6*y, .5, 47);
				const auto detail = MU::noise3(18*x, 18*y, .8, 97);
				const auto wear = std::clamp(1.35*broad + .56*fine + .22*detail - .62, 0., 1.);
				height *= 1 - shape.noiseRelief*wear;
			}
			if (shape.terraces > 0)
				height = std::ceil(height * shape.terraces) / shape.terraces;
			const scalar front = half - std::max(height * shape.depth, m_c_voxelSize);
			for (long k = end - 1; k >= first && axial(k) >= front; --k)
			{
				cell[w] = layer(k);
				auto &voxel = m_data[index(cell[0], cell[1], cell[2])];
				if (shape.subtract)
					voxel.deactivate();
				else if (!voxel.active())
					voxel.setByte(colors.empty() ? (inside ? shape.palette : shape.rimPalette)
												 : colors[k - first]);
			}
		}
	}
}

void Grid::addGeometry(const vxTriangleMeshHandle &geo, unsigned char palette)
{
	if (!geo || !(m_c_voxelSize > 0) || m_resolution <= 0)
		return;
	m_occValid = false;
	const auto origin = m_bb->min();
	for (const auto &tri : geo->triangles())
	{
		const auto a = (tri.p1 - origin) / m_c_voxelSize;
		const auto b = (tri.p2 - origin) / m_c_voxelSize;
		const auto c = (tri.p3 - origin) / m_c_voxelSize;
		const auto ab = b - a, ac = c - a;
		const auto normal = ab.cross(ac);
		if (!(normal.dot(normal) > 0))
			continue;

		// The triangle bounds cover the three box axes. Test the face
		// normal and nine edge cross products once per candidate cell.
		long first[3], last[3];
		bool outside = false;
		for (int i = 0; i < 3; ++i)
		{
			const scalar low = std::min({a[i], b[i], c[i]});
			const scalar high = std::max({a[i], b[i], c[i]});
			if (low > m_resolution || high < 0)
			{
				outside = true;
				break;
			}
			first[i] = static_cast<long>(std::clamp(low, 0.0, scalar(m_resolution - 1)));
			last[i] = static_cast<long>(std::clamp(high, 0.0, scalar(m_resolution - 1)));
		}
		if (outside)
			continue;

		struct Slab { v3s axis; scalar min, max; };
		const auto project = [&](const v3s &axis) {
			const scalar r = 0.5 * (std::abs(axis.x()) + std::abs(axis.y()) + std::abs(axis.z()));
			const scalar u = axis.dot(ab), v = axis.dot(ac);
			return Slab{axis, std::min({0.0, u, v}) - r, std::max({0.0, u, v}) + r};
		};
		std::array<Slab, 10> slabs;
		slabs[0] = project(normal);
		int count = 1;
		for (const auto &edge : {ab, ac, c - b})
			for (const auto &axis : {v3s::constX, v3s::constY, v3s::constZ})
				slabs[count++] = project(edge.cross(axis));

		for (long z = first[2]; z <= last[2]; ++z)
			for (long y = first[1]; y <= last[1]; ++y)
				for (long x = first[0]; x <= last[0]; ++x)
				{
					auto &cell = m_data[index(x, y, z)];
					if (cell.active())
						continue;
					const auto center = v3s(x + 0.5, y + 0.5, z + 0.5) - a;
					const auto overlaps = [&](const Slab &s) {
						const scalar d = s.axis.dot(center);
						return d >= s.min && d <= s.max;
					};
					if (std::all_of(slabs.begin(), slabs.end(), overlaps))
						cell.setByte(palette);
				}
	}
}

long long Grid::index(const long x, const long y, const long z) const
{
	return (x + (y * m_resolution) + (z * m_c_resXres));
}

void Grid::initialize(bool value)
{
	m_occValid = false;
	if (value)
	{
		for (long i = 0; i < m_data.size(); i++)
		{
			vxAt(i).activate();
		}
	}
	else
	{
		for (long i = 0; i < m_data.size(); i++)
		{
			vxAt(i).deactivate();
		}
	}
}

long Grid::numActiveVoxels()
{
	long av{0};

	// Reads m_data directly: the non const vxAt() drops the occupancy grids.
	for (const auto &d : m_data)
	{
		if (d.active())
			av++;
	}

	return av;
}

long Grid::getNumberOfVoxels() const { return m_c_resXresXres; }

bool Grid::active(const long x, const long y, const long z) const
{
	return getElement(x, y, z);
}

bool Grid::active(const v3s &pos) const
{
	return isInside(pos) && vxAtPosition(pos).active();
}

bool Grid::activeInRange(const v3s &pos) const
{
	return active(pos);
}

bool Grid::active(long long idx) const
{
	if (idx >= 0 && idx < m_c_resXresXres)
	{
		return vxAt(idx).active();
	}

	return false;
}

void Grid::activate(const long x, const long y, const long z)
{
	setElement(x, y, z, true);
}

bool Grid::activate(const v3s &pos)
{
	if (!isInside(pos))
	{
		return false;
	}

	vxAtPosition(pos).activate();
	return true;
}

void Grid::deactivate(const long x, const long y, const long z)
{
	setElement(x, y, z, false);
}

bool Grid::getElement(const long x, const long y, const long z) const
{
	return active(index(x, y, z));
}

void Grid::setElement(const long x, const long y, const long z, bool value)
{
	vxAt(x, y, z).activate(value);
}

unsigned char Grid::elementColorIndex(const long x, const long y,
									  const long z) const
{
	return (index(x, y, z)) % 8;
}

void Grid::setElementColorIndex(const long x, const long y, const long z,
								const unsigned char c)
{
	vxAt(x, y, z).setByte(c);
}

void Grid::setElement(long long idx, bool value) { vxAt(idx).activate(value); }

void Grid::getComponentsOfIndex(const long idx, long &retx, long &rety,
								long &retz) const
{
	retz = idx / m_c_resXres;
	rety = (idx % m_c_resXres) / m_resolution;
	retx = idx % m_resolution;
}

long long Grid::indexAtPosition(const v3s &pos) const
{
	// The minimum already includes the half-size offset. Clamp each axis
	// before flattening so the inclusive maximum face stays in its last cell.
	const auto p = (pos - m_bb->min()) / m_c_voxelSize;
	const auto cell = [this](scalar value) {
		return static_cast<long>(std::clamp(value, scalar(0), scalar(m_resolution - 1)));
	};
	return index(cell(p.x()), cell(p.y()), cell(p.z()));
}

v3s Grid::getVoxelPosition(const long iX, const long iY, const long iZ) const
{
	return v3s(m_bb->minX() + (iX * m_c_voxelSize),
			   m_bb->minY() + (iY * m_c_voxelSize),
			   m_bb->minZ() + (iZ * m_c_voxelSize)) +
		   (m_c_halfVoxelSize);
}

v3s Grid::getVoxelPosition(long long idx) const
{
	long retx;
	long rety;
	long retz;

	getComponentsOfIndex(idx, retx, rety, retz);

	return getVoxelPosition(retx, rety, retz);
}

VoxelData &Grid::vxAtPosition(const v3s &position)
{
	return vxAt(indexAtPosition(position));
}

VoxelData Grid::vxAtPosition(const v3s &position) const
{
	return vxAt(indexAtPosition(position));
}

VoxelData &Grid::vxAt(const long iX, const long iY, const long iZ)
{
	return vxAt(index(iX, iY, iZ));
}

VoxelData Grid::vxAt(const long iX, const long iY, const long iZ) const
{
	return vxAt(index(iX, iY, iZ));
}

VoxelData &Grid::vxAt(const long long idx)
{
	// The caller may write through the reference.
	m_occValid = false;
	return m_data[idx];
}

VoxelData Grid::vxAt(const long long idx) const { return m_data[idx]; }

bool Grid::bitInBufferData(const long long idx) const
{
	auto byte = m_data[idx / 8];
	unsigned char ch = byte.c;
	const unsigned char sh = (7 - (idx % 8));
	// Doing this so we loose any left information
	// and bit gets filtered.
	ch <<= sh;
	ch >>= sh;
	return (bool)ch;
}

void Grid::createSphere(const v3s &center, const scalar radio,
						unsigned char colorIndex)
{
	long x, y, z;

	for (x = 0; x < m_resolution; x++)
	{
		for (y = 0; y < m_resolution; y++)
		{
			for (z = 0; z < m_resolution; z++)
			{
				auto &voxel = vxAt(x, y, z);
				if (center.distance(getVoxelPosition(x, y, z)) < radio)
				{
					voxel.setByte(colorIndex);
				}
			}
		}
	}
}

// Extend the highest occupied cell down to the grid floor, preserving
// existing materials throughout the column. Run before occupancy is built.
void Grid::fillColumns()
{
	for (long z = 0; z < m_resolution; ++z)
		for (long x = 0; x < m_resolution; ++x)
		{
			unsigned char material = 0;
			bool found = false;
			for (long y = m_resolution; y-- > 0;)
			{
				auto &cell = vxAt(x, y, z);
				if (cell.active())
				{
					material = cell.byte();
					found = true;
				}
				else if (found)
					cell.setByte(material);
			}
		}
}

std::vector<bool> Grid::boundaryConnected(Flood mode) const
{
	// One scratch bit per cell. Only the current flood frontier needs
	// indices, so dense grids do not require a second grid of longs.
	std::vector<bool> reached(m_data.size(), false);
	std::deque<long> frontier;
	const bool solids = mode == Flood::GroundedSolids;
	auto visit = [&](long i) {
		if (m_data[i].active() == solids && !reached[i])
		{
			reached[i] = true;
			frontier.push_back(i);
		}
	};

	const long last = m_resolution - 1;
	for (long j = 0; j < m_resolution; ++j)
		for (long i = 0; i < m_resolution; ++i)
		{
			visit(index(i, 0, j));
			if (solids)
				continue;
			visit(index(i, last, j));
			visit(index(0, i, j));
			visit(index(last, i, j));
			visit(index(i, j, 0));
			visit(index(i, j, last));
		}

	while (!frontier.empty())
	{
		const long i = frontier.front();
		frontier.pop_front();
		long x, y, z;
		getComponentsOfIndex(i, x, y, z);
		if (x > 0) visit(i - 1);
		if (x + 1 < m_resolution) visit(i + 1);
		if (y > 0) visit(i - m_resolution);
		if (y + 1 < m_resolution) visit(i + m_resolution);
		if (z > 0) visit(i - m_c_resXres);
		if (z + 1 < m_resolution) visit(i + m_c_resXres);
	}
	return reached;
}

void Grid::keepGrounded()
{
	const auto reached = boundaryConnected(Flood::GroundedSolids);
	m_occValid = false;
	for (std::size_t i = 0; i < m_data.size(); ++i)
		if (!reached[i])
			m_data[i].deactivate();
}

void Grid::fillEnclosed(unsigned char palette)
{
	if (palette >= 25)
		throw std::invalid_argument("grid fill palette must be in [0, 24]");
	const auto exterior = boundaryConnected(Flood::ExteriorAir);
	m_occValid = false;
	for (std::size_t i = 0; i < m_data.size(); ++i)
		if (!exterior[i] && !m_data[i].active())
			m_data[i].setByte(palette);
}

void Grid::carveEllipsoid(const v3s &center, const v3s &radii, scalar rollDegrees)
{
	for (int axis = 0; axis < 3; ++axis)
		if (!std::isfinite(center[axis]) || !std::isfinite(radii[axis]) || radii[axis] <= 0)
			throw std::invalid_argument("grid cut needs a finite center and positive finite radii");
	if (!std::isfinite(rollDegrees))
		throw std::invalid_argument("grid cut roll must be finite");

	const scalar angle = std::remainder(rollDegrees, 360.0) * (MU::PI / 180.0);
	const scalar cs = std::cos(angle), sn = std::sin(angle);
	// Clip to a conservative box in world space, without casting unbounded
	// coordinates to indices. Rotation leaves the Z extent unchanged.
	const auto origin = m_bb->min();
	const auto offset = [&](int axis, long i) {
		return origin[axis] + i * m_c_voxelSize + m_c_halfVoxelSize - center[axis];
	};
	long first[3], end[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		const scalar extent = axis == 2 ? radii.z() : std::max(radii.x(), radii.y());
		first[axis] = 0;
		end[axis] = m_resolution;
		while (first[axis] < end[axis] && offset(axis, first[axis]) < -extent)
			++first[axis];
		while (first[axis] < end[axis] && offset(axis, end[axis] - 1) > extent)
			--end[axis];
		if (first[axis] == end[axis])
			return;
	}

	m_occValid = false;
	for (long z = first[2]; z < end[2]; ++z)
	{
		const scalar w = offset(2, z) / radii.z();
		for (long y = first[1]; y < end[1]; ++y)
		{
			const scalar dy = offset(1, y);
			for (long x = first[0]; x < end[0]; ++x)
			{
				auto &cell = m_data[index(x, y, z)];
				if (!cell.active())
					continue;
				// Inverse rotate the cell center into the ellipsoid's frame.
				const scalar dx = offset(0, x);
				const scalar u = (cs * dx + sn * dy) / radii.x();
				const scalar v = (cs * dy - sn * dx) / radii.y();
				if (u * u + v * v + w * w <= 1)
					cell.deactivate();
			}
		}
	}
}

void Grid::fillCave(const v3s &roomMin, const v3s &roomMax, const v3s &mouth,
				   scalar mouthRadius, scalar skylightRadius,
				   unsigned char colorIndex, scalar floorY)
{
	m_occValid = false;
	const v3s roomCenter = (roomMin + roomMax) * scalar(0.5);
	v3s outward = mouth - roomCenter;
	const scalar outwardLength = outward.length();
	if (outwardLength > scalar(1e-4))
	{
		outward = outward * (scalar(1.0) / outwardLength);
	}
	const v3s mouthEnd = mouth + outward * scalar(2.5);
	const v3s segment = mouthEnd - roomCenter;
	const scalar segmentLength2 = segment.dot(segment);
	const scalar radius2 = mouthRadius * mouthRadius;
	const scalar sky2 = skylightRadius * skylightRadius;
	const v3s skyBase(roomCenter.x(), roomMax.y(), roomCenter.z());

	for (long z = 0; z < m_resolution; ++z)
	{
		for (long y = 0; y < m_resolution; ++y)
		{
			for (long x = 0; x < m_resolution; ++x)
			{
				const v3s pos = getVoxelPosition(x, y, z);
				bool hollow = pos.x() >= roomMin.x() && pos.x() <= roomMax.x() &&
							  pos.y() >= roomMin.y() && pos.y() <= roomMax.y() &&
							  pos.z() >= roomMin.z() && pos.z() <= roomMax.z();
				if (!hollow && segmentLength2 > scalar(1e-8))
				{
					const scalar t = MU::clamp(
						(pos - roomCenter).dot(segment) / segmentLength2,
						scalar(0.0), scalar(1.0));
					const v3s closest = roomCenter + segment * t;
					const v3s delta = pos - closest;
					hollow = delta.dot(delta) < radius2;
				}
				if (!hollow && sky2 > scalar(0.0) && pos.y() >= roomMax.y())
				{
					const scalar dx = pos.x() - skyBase.x();
					const scalar dz = pos.z() - skyBase.z();
					hollow = dx * dx + dz * dz < sky2;
				}
				if (!hollow && wallWindow(pos, roomMin, roomMax))
				{
					hollow = true;
				}
				if (floorY > scalar(-1.0e19) && pos.y() <= floorY)
				{
					hollow = false;
				}
				auto &voxel = vxAt(x, y, z);
				if (hollow)
				{
					voxel.deactivate();
				}
				else
				{
					voxel.setByte(colorIndex);
				}
			}
		}
	}
}

void Grid::applyNoise(scalar scale, scalar carveBelow, scalar addAbove,
					 unsigned char colorIndex, scalar floorY)
{
	m_occValid = false;
	if (scale < scalar(1e-3))
	{
		scale = scalar(1.0);
	}

	auto sample = [&](long x, long y, long z) {
		const v3s pos = getVoxelPosition(x, y, z);
		return MU::noise3(pos.x() / scale, pos.y() / scale, pos.z() / scale);
	};

	for (long x = 0; x < m_resolution; ++x)
	{
		for (long y = 0; y < m_resolution; ++y)
		{
			for (long z = 0; z < m_resolution; ++z)
			{
				if (vxAt(x, y, z).active() && sample(x, y, z) < carveBelow)
				{
					if (floorY > scalar(-1.0e19) &&
						getVoxelPosition(x, y, z).y() <= floorY)
					{
						continue;
					}
					vxAt(x, y, z).deactivate();
				}
			}
		}
	}

	std::vector<std::uint8_t> grow(static_cast<std::size_t>(m_c_resXresXres), 0);
	const int step[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
							{0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
	for (long x = 0; x < m_resolution; ++x)
	{
		for (long y = 0; y < m_resolution; ++y)
		{
			for (long z = 0; z < m_resolution; ++z)
			{
				if (vxAt(x, y, z).active() || sample(x, y, z) <= addAbove)
				{
					continue;
				}
				bool touches = false;
				for (const auto &d : step)
				{
					const long nx = x + d[0];
					const long ny = y + d[1];
					const long nz = z + d[2];
					if (nx < 0 || ny < 0 || nz < 0 || nx >= m_resolution ||
						ny >= m_resolution || nz >= m_resolution)
					{
						continue;
					}
					if (vxAt(nx, ny, nz).active())
					{
						touches = true;
						break;
					}
				}
				if (touches)
				{
					grow[static_cast<std::size_t>(index(x, y, z))] = 1;
				}
			}
		}
	}

	for (long long i = 0; i < m_c_resXresXres; ++i)
	{
		if (grow[static_cast<std::size_t>(i)])
		{
			vxAt(i).setByte(colorIndex);
		}
	}
}

bool Grid::floorUnder(scalar minX, scalar maxX, scalar minZ, scalar maxZ,
					   scalar nearY, scalar &height) const
{
	const scalar vs = m_c_voxelSize;
	if (vs <= scalar(0.0) || m_resolution <= 0)
	{
		return false;
	}

	scalar x0 = std::min(minX, maxX);
	scalar x1 = std::max(minX, maxX);
	scalar z0 = std::min(minZ, maxZ);
	scalar z1 = std::max(minZ, maxZ);
	const scalar insetX = (x1 - x0) * scalar(0.15);
	const scalar insetZ = (z1 - z0) * scalar(0.15);
	x0 += insetX;
	x1 -= insetX;
	z0 += insetZ;
	z1 -= insetZ;
	if (x1 < x0)
	{
		x0 = x1 = (minX + maxX) * scalar(0.5);
	}
	if (z1 < z0)
	{
		z0 = z1 = (minZ + maxZ) * scalar(0.5);
	}

	const auto toIndex = [&](scalar p, scalar origin) {
		long i = static_cast<long>(std::floor((p - origin) / vs));
		if (i < 0)
		{
			i = 0;
		}
		if (i >= m_resolution)
		{
			i = m_resolution - 1;
		}
		return i;
	};
	long ix0 = toIndex(x0, m_bb->minX());
	long ix1 = toIndex(x1, m_bb->minX());
	long iz0 = toIndex(z0, m_bb->minZ());
	long iz1 = toIndex(z1, m_bb->minZ());
	if (ix1 < ix0)
	{
		std::swap(ix0, ix1);
	}
	if (iz1 < iz0)
	{
		std::swap(iz0, iz1);
	}

	scalar best = std::numeric_limits<scalar>::lowest();
	bool found = false;
	for (long z = iz0; z <= iz1; ++z)
	{
		for (long x = ix0; x <= ix1; ++x)
		{
			for (long y = m_resolution - 1; y >= 0; --y)
			{
				if (!vxAt(x, y, z).active())
				{
					continue;
				}
				const bool exposed =
					(y + 1 >= m_resolution) || !vxAt(x, y + 1, z).active();
				if (!exposed)
				{
					continue;
				}
				const scalar top = getVoxelPosition(x, y, z).y() +
								   m_c_halfVoxelSize + (m_studs && y + 1 < m_resolution ? vs * kStudHeightScale : 0);
				if (!(top > scalar(-1.0e5) && top < scalar(1.0e5)))
				{
					break;
				}
				// A roof or wall cap sits above the statues. Keep looking down
				// for the floor. A pit below the band is not ground.
				if (top > nearY + scalar(0.05))
				{
					continue;
				}
				if (top < nearY - scalar(0.22))
				{
					break;
				}
				if (top > best)
				{
					best = top;
					found = true;
				}
				break;
			}
		}
	}
	if (!found)
	{
		return false;
	}
	height = best;
	return true;
}

void Grid::createBox(const BoundingBox &bb, unsigned char colorIndex)
{
	long x, y, z;

	for (x = 0; x < m_resolution; x++)
	{
		for (y = 0; y < m_resolution; y++)
		{
			for (z = 0; z < m_resolution; z++)
			{
				auto &voxel = vxAt(x, y, z);
				auto pos = getVoxelPosition(x, y, z);
				if (bb.contains(pos))
				{
					voxel.setByte(colorIndex);
				}
			}
		}
	}
}

bool Grid::isInside(const v3s &pnt, scalar tol) const
{
	return m_bb->contains(pnt, tol);
}

bool Grid::isInside(const v3s &pnt) const { return m_bb->contains(pnt); }

VoxelInfo Grid::neighbourVoxel(const VoxelInfo &orig,
							   const std::array<int, 3> &moves) const
{
	VoxelInfo inf{};
	inf.x = orig.x + moves[0];
	inf.y = orig.y + moves[1];
	inf.z = orig.z + moves[2];

	if (inf.x < 0 || inf.y < 0 || inf.z < 0 || inf.x >= m_resolution ||
		inf.y >= m_resolution || inf.z >= m_resolution)
	{
		inf.index = -1;
		return inf;
	}
	inf.index = index(inf.x, inf.y, inf.z);
	inf.position = getVoxelPosition(inf.x, inf.y, inf.z);
	inf.size = m_c_voxelSize;
	inf.data = vxAt(inf.index);

	return inf;
}

bool Grid::throwRay(const Ray &ray) const
{
#if DRAWBBOX
	return m_bb->throwRay(ray);
#else
	Collision col;
	return throwRay(ray, col) == 1;
#endif
}

bool Grid::intersectVoxel(const Ray &ray, Collision &col, long x, long y, long z) const
{
	PERF_COUNT(kGridVoxelStep);
	const auto idx = index(x, y, z);
	const auto data = m_data[idx];
	if (data.active())
	{
		const v3s center = getVoxelPosition(x, y, z);
		BoundingBox box;
		box.set(center, m_c_voxelSize);
		Collision hit;
		PERF_COUNT(kGridVoxelBoxTest);
		if (!box.throwRay(ray, hit))
		{
			return false;
		}
		if (m_bevelRadius > 0)
		{
			const scalar h = m_c_halfVoxelSize;
			// Leave a flat seat for the entire stud, even at the maximum
			// radius. Use the same limit on neighbouring cells to align arcs.
			const scalar limit = m_studs ? h - kStudRadiusScale * m_c_voxelSize : h;
			const scalar radius = std::min(m_bevelRadius, limit);
			const v3s start = hit.position() - center;
			// Keep coplanar joins sealed. Only exposed sides move inward
			// when forming the core of the rounded box.
			const long cell[] = {x, y, z};
			const long stride[] = {1, m_resolution, m_c_resXres};
			v3s lo(-h, -h, -h), hi(h, h, h);
			for (int a = 0; a < 3; ++a)
			{
				if (cell[a] == 0 || !m_data[idx - stride[a]].active())
					lo[a] += radius;
				if (cell[a] == m_resolution - 1 || !m_data[idx + stride[a]].active())
					hi[a] -= radius;
			}
			const auto separation = [&](const v3s &p) {
				return p - v3s(std::clamp(p.x(), lo.x(), hi.x()),
							   std::clamp(p.y(), lo.y(), hi.y()),
							   std::clamp(p.z(), lo.z(), hi.z()));
			};
			const v3s delta = separation(start);
			if (delta.dot(delta) > radius * radius)
			{
				scalar travel;
				v3s normal;
				if (!Bevel::intersect(start, ray.direction(), m_c_voxelSize * 2, radius,
									  m_c_voxelSize, separation, travel, normal))
					return false;
				const auto offset = ray.direction() * travel;
				const v3s p = start + offset;
				// The swept core can extend past a shared face. Confine
				// each hit to the cell visited by the grid traversal.
				if (std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())}) >
					h + 32 * std::numeric_limits<scalar>::epsilon() * m_c_voxelSize)
					return false;
				hit.setPosition(hit.position() + offset);
				hit.setNormal(normal);
				const auto uv = (p + h) / m_c_voxelSize;
				const scalar nx = std::abs(normal.x()), ny = std::abs(normal.y()), nz = std::abs(normal.z());
				hit.setUV(nx >= ny && nx >= nz ? v2s(uv.z(), uv.y()) :
						  ny >= nz ? v2s(uv.x(), uv.z()) : v2s(uv.x(), uv.y()));
			}
		}
		// A ray starting inside the box returns its origin, with no entry face.
		const Color brick = blockColor(data, x, y, z);
		if (hit.position() != ray.origin())
		{
			hit.m_primitiveId = idx;
			hit.setColor(faceColor(hit, brick));
		}
		else
			hit.setColor(brick);
		hit.setMaxDistance(col.maxDistance());
		col = hit;
		return true;
	}

	// A stud extends into the empty voxel above its brick.
	if (m_studs && y > 0 && m_data[idx - m_resolution].active())
	{
		Collision hit;
		PERF_COUNT(kGridVoxelBoxTest);
		if (studHit(ray, getVoxelPosition(x, y - 1, z), m_c_voxelSize, hit, m_bevelRadius))
		{
			hit.setColor(blockColor(m_data[idx - m_resolution], x, y - 1, z));
			hit.m_primitiveId = idx;
			hit.setMaxDistance(col.maxDistance());
			col = hit;
			return true;
		}
	}
	return false;
}

scalar Grid::curvatureMask(const Collision &hit, scalar scale) const
{
	if (!(scale > 0 && m_c_voxelSize > 0) || hit.m_primitiveId >= m_data.size())
		return 0;
	long cell[3];
	getComponentsOfIndex(hit.m_primitiveId, cell[0], cell[1], cell[2]);
	const v3s p = hit.position() - getVoxelPosition(cell[0], cell[1], cell[2]);
	const v3s n = hit.normal();
	const scalar radius = kStudRadiusScale * m_c_voxelSize;
	if (!m_data[hit.m_primitiveId].active())
	{
		// The hit cell is empty except for the stud of the brick below it.
		return Curvature::cylinder(p + v3s(0, m_c_halfVoxelSize, 0), n, radius,
								   kStudHeightScale * m_c_voxelSize, scale, true);
	}

	const scalar nx = std::abs(n.x()), ny = std::abs(n.y()), nz = std::abs(n.z());
	const int face = nx >= ny && nx >= nz ? 0 : ny >= nz ? 1 : 2;
	const long outward = n[face] > 0 ? 1 : -1;
	const scalar width = std::min(scale, m_c_halfVoxelSize);
	scalar mask = 0;
	for (int axis = 0; axis < 3; ++axis)
	{
		if (axis == face)
			continue;
		const scalar band = Curvature::edge(m_c_halfVoxelSize - std::abs(p[axis]), width);
		if (band == 0)
			continue;
		const long step = p[axis] > 0 ? 1 : -1;
		cell[axis] += step;
		// Cross the nearest edge in this direction. Two empty cells mean
		// a lip, two occupied cells a recess. Coplanar joins stay neutral.
		const auto occupied = [&]() {
			return cell[axis] >= 0 && cell[axis] < m_resolution &&
				   cell[face] >= 0 && cell[face] < m_resolution &&
				   active(cell[0], cell[1], cell[2]);
		};
		const bool adjacent = occupied();
		cell[face] += outward;
		const bool above = occupied();
		cell[face] -= outward;
		cell[axis] -= step;
		if (adjacent == above)
			mask += adjacent ? -band : band;
	}
	if (m_studs && n.y() == 1 && cell[1] + 1 < m_resolution && !active(cell[0], cell[1] + 1, cell[2]))
	{
		// Continue the concave foot of the stud onto the brick top.
		mask -= Curvature::edge(std::hypot(p.x(), p.z()) - radius,
								std::min(scale, m_c_halfVoxelSize - radius));
	}
	return std::clamp(mask, scalar(-1), scalar(1));
}

int Grid::throwRayReference(const Ray &ray, Collision &col) const
{
	PERF_COUNT(kGridCast);
	// Walk every cell independently of the occupancy hierarchy. Derive
	// the entry point from the ray even when the caller did no box test.
	CellMarcher cells;
	const auto res = static_cast<unsigned>(m_resolution);
	if (cells.init(*m_bb, res, res, res, RayInv(ray), ray))
	{
		do
		{
			if (intersectVoxel(ray, col, cells.idx[0], cells.idx[1], cells.idx[2]))
			{
				return 1;
			}
		} while (cells.advance());
	}
	col.setValid(false);
	return 0;
}

void Grid::updateCaches() { rebuildOccupancy(); }

void Grid::rebuildOccupancy()
{
	const long r = m_resolution;
	const long c1 = (r + 7) / 8;
	// The second level only pays from 128 voxels per side on.
	const long c2 = r >= 128 ? (c1 + 7) / 8 : 0;

	m_occCells1 = c1;
	m_occCells2 = c2;
	m_occ1.assign(static_cast<std::size_t>(c1) * c1 * c1, 0);
	m_occ2.assign(static_cast<std::size_t>(c2) * c2 * c2, 0);

	const VoxelData *data = m_data.data();
	for (long z = 0; z < r; z++)
	{
		for (long y = 0; y < r; y++)
		{
			const VoxelData *row = data + (z * r + y) * r;
			unsigned char *cellRow = &m_occ1[((z >> 3) * c1 + (y >> 3)) * c1];
			// The row of cells one layer up, when this is the last voxel layer
			// of its cell and there is one more layer: an empty voxel on top
			// of an active one can be hit, so those cells are not empty.
			unsigned char *upRow = nullptr;
			if (m_studs && (y & 7) == 7 && y + 1 < r)
			{
				upRow = &m_occ1[((z >> 3) * c1 + ((y + 1) >> 3)) * c1];
			}

			for (long xc = 0; xc < c1; xc++)
			{
				const long x0 = xc * 8;
				const long x1 = std::min(x0 + 8, r);
				unsigned char any = 0;
				for (long x = x0; x < x1; x++)
				{
					any |= row[x].c;
				}
				if (any)
				{
					cellRow[xc] = 1;
					if (upRow)
					{
						upRow[xc] = 1;
					}
				}
			}
		}
	}

	if (c2)
	{
		for (long cz = 0; cz < c1; cz++)
		{
			for (long cy = 0; cy < c1; cy++)
			{
				for (long cx = 0; cx < c1; cx++)
				{
					if (m_occ1[(cz * c1 + cy) * c1 + cx])
					{
						m_occ2[(((cz >> 3) * c2) + (cy >> 3)) * c2 + (cx >> 3)] = 1;
					}
				}
			}
		}
	}

	m_occValid = true;
}

int Grid::throwRay(const Ray &ray, Collision &col) const
{
	if (!m_occValid || currentTraversal() == Traversal::kReference)
	{
		return throwRayReference(ray, col);
	}

	PERF_COUNT(kGridCast);
	const RayInv ri(ray);
	scalar tEnter, tExit;
	if (!m_bb->intersect(ri, tEnter, tExit))
	{
		col.setValid(false);
		return 0;
	}

	const long res = m_resolution;
	const scalar vs = m_c_voxelSize;
	const scalar invVs = scalar(1.0) / vs;
	const scalar mn[3] = {m_bb->minX(), m_bb->minY(), m_bb->minZ()};
	const scalar o[3] = {ri.ox, ri.oy, ri.oz};
	const scalar inv[3] = {ri.ix, ri.iy, ri.iz};
	const int neg[3] = {ri.sx, ri.sy, ri.sz};
	const v3s dir = ray.direction();
	const scalar d[3] = {dir.x(), dir.y(), dir.z()};

	// Amanatides and Woo, in the units of the ray direction. idx is the voxel,
	// tMax the parameter at which the ray leaves it along each axis.
	long idx[3];
	scalar tMax[3];
	scalar tDelta[3];
	long step[3];

	const auto voxelOf = [&](scalar p, int a) {
		const long i = static_cast<long>(std::floor((p - mn[a]) * invVs));
		return i < 0 ? 0 : (i >= res ? res - 1 : i);
	};
	const auto reseed = [&](int a) {
		tMax[a] = (mn[a] + (idx[a] + (neg[a] ? 0 : 1)) * vs - o[a]) * inv[a];
	};

	for (int a = 0; a < 3; a++)
	{
		idx[a] = voxelOf(o[a] + d[a] * tEnter, a);
		step[a] = neg[a] ? -1 : 1;
		tDelta[a] = vs * (inv[a] < 0.0 ? -inv[a] : inv[a]);
		reseed(a);
	}

	// Leaves the cell of side 2^shift voxels that holds idx, at the point where
	// the ray crosses its boundary. False when that is outside of the grid.
	const auto skipCell = [&](int shift) {
		const long side = 1L << shift;
		long cs[3];
		scalar tOut = std::numeric_limits<scalar>::max();
		int ax = 0;
		for (int a = 0; a < 3; a++)
		{
			cs[a] = (idx[a] >> shift) << shift;
			const long bound = neg[a] ? cs[a] : cs[a] + side;
			const scalar t = (mn[a] + bound * vs - o[a]) * inv[a];
			if (t < tOut)
			{
				tOut = t;
				ax = a;
			}
		}

		const long next = neg[ax] ? cs[ax] - 1 : cs[ax] + side;
		if (next < 0 || next >= res)
		{
			return false;
		}
		for (int a = 0; a < 3; a++)
		{
			if (a == ax)
			{
				idx[a] = next;
				continue;
			}
			// the other two stay inside the cell they were in
			long i = voxelOf(o[a] + d[a] * tOut, a);
			i = i < cs[a] ? cs[a] : (i > cs[a] + side - 1 ? cs[a] + side - 1 : i);
			idx[a] = i < res ? i : res - 1;
		}
		for (int a = 0; a < 3; a++)
		{
			reseed(a);
		}
		return true;
	};

	for (;;)
	{
		if (m_occCells2)
		{
			const long cell =
				((idx[2] >> 6) * m_occCells2 + (idx[1] >> 6)) * m_occCells2 +
				(idx[0] >> 6);
			if (!m_occ2[cell])
			{
				PERF_COUNT(kGridSkipL2);
				if (!skipCell(6))
				{
					break;
				}
				continue;
			}
		}

		const long cell1 =
			((idx[2] >> 3) * m_occCells1 + (idx[1] >> 3)) * m_occCells1 +
			(idx[0] >> 3);
		if (!m_occ1[cell1])
		{
			PERF_COUNT(kGridSkipL1);
			if (!skipCell(3))
			{
				break;
			}
			continue;
		}

		if (intersectVoxel(ray, col, idx[0], idx[1], idx[2]))
		{
			return 1;
		}

		// next voxel along the ray
		const int ax = (tMax[0] < tMax[1])
						   ? (tMax[0] < tMax[2] ? 0 : 2)
						   : (tMax[1] < tMax[2] ? 1 : 2);
		idx[ax] += step[ax];
		if (idx[ax] < 0 || idx[ax] >= res)
		{
			break;
		}
		tMax[ax] += tDelta[ax];
	}

	col.setValid(false);
	return 0;
}

bool Grid::hasCollision(const Ray &ray) const { return throwRay(ray); }

void Grid::updateBoundingBox()
{
	const auto &c = m_position;
	const auto h = m_size / scalar(2.0);
	m_bb->clear();
	m_bb->extend(v3s(c.x() + h, c.y() + h, c.z() + h));
	m_bb->extend(v3s(c.x() - h, c.y() - h, c.z() - h));
}

void VoxelData::activate(bool active) { active ? activate() : deactivate(); }

bool VoxelData::active() const { return (bool)c; }

bool VoxelData::activeBit(unsigned int bit) const
{
	switch (bit)
	{
	case 0:
		return c & 0b0000'0001;
	case 1:
		return c & 0b0000'0010;
	case 2:
		return c & 0b0000'0100;
	case 3:
		return c & 0b0000'1000;
	case 4:
		return c & 0b0001'0000;
	case 5:
		return c & 0b0010'0000;
	case 6:
		return c & 0b0100'0000;
	case 7:
		return c & 0b1000'0000;
	}

	return c & 0b0000'0000;
}

void VoxelData::activateBit(unsigned int bit)
{
	switch (bit)
	{
	case 0:
		c |= 0b0000'0001;
		break;
	case 1:
		c |= 0b0000'0010;
		break;
	case 2:
		c |= 0b0000'0100;
		break;
	case 3:
		c |= 0b0000'1000;
		break;
	case 4:
		c |= 0b0001'0000;
		break;
	case 5:
		c |= 0b0010'0000;
		break;
	case 6:
		c |= 0b0100'0000;
		break;
	case 7:
		c |= 0b1000'0000;
		break;
	}
}

void VoxelData::deactivateBit(unsigned int bit)
{
	switch (bit)
	{
	case 0:
		c &= ~0b0000'0001;
		break;
	case 1:
		c &= ~0b0000'0010;
		break;
	case 2:
		c &= ~0b0000'0100;
		break;
	case 3:
		c &= ~0b0000'1000;
		break;
	case 4:
		c &= ~0b0001'0000;
		break;
	case 5:
		c &= ~0b0010'0000;
		break;
	case 6:
		c &= ~0b0100'0000;
		break;
	case 7:
		c &= ~0b1000'0000;
		break;
	}
}

void VoxelData::activate() { activateBit(7); }

void VoxelData::deactivate()
{
	c = 0u;
	/*
	deactivateBit(7);
	deactivateBit(6);
	deactivateBit(5);
	deactivateBit(4);

	activateBit(0);
	activateBit(1);
	activateBit(2);*/
}

unsigned char VoxelData::byte() const { return c; }

void VoxelData::setByte(const unsigned char ci)
{
	c = ci;
	activate();
}
