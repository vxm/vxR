#include "GeoGrid.h"
#include "PerfStats.h"
#include "TriRef.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <iostream>

using namespace vxCore;

namespace
{
// -1 means "not decided yet, ask the environment".
std::atomic<int> g_meshBackend{-1};

MeshBackend currentBackend()
{
	int mode = g_meshBackend.load(std::memory_order_relaxed);
	if (mode < 0)
	{
		const char *env = std::getenv("VXR_MESH");
		if (env && env[0] != '\0' && std::strcmp(env, "ref") == 0)
		{
			mode = static_cast<int>(MeshBackend::kRef);
		}
		else if (env && env[0] != '\0' && std::strcmp(env, "csr") == 0)
		{
			mode = static_cast<int>(MeshBackend::kCsr);
		}
		else
		{
			mode = static_cast<int>(MeshBackend::kBvh);
		}
		g_meshBackend.store(mode, std::memory_order_relaxed);
	}
	return static_cast<MeshBackend>(mode);
}
} // namespace

void GeoGrid::setBackend(MeshBackend mode)
{
	g_meshBackend.store(static_cast<int>(mode), std::memory_order_relaxed);
}

MeshBackend GeoGrid::backend() { return currentBackend(); }

const char *GeoGrid::backendName()
{
	switch (currentBackend())
	{
	case MeshBackend::kRef:
		return "ref";
	case MeshBackend::kCsr:
		return "csr";
	case MeshBackend::kBvh:
		return "bvh";
	}
	return "bvh";
}

GeoGrid::GeoGrid() {}

void GeoGrid::translate(const v3s &delta)
{
	for (auto &x : m_xvalues)
	{
		x += delta.x();
	}
	for (auto &y : m_yvalues)
	{
		y += delta.y();
	}
	for (auto &z : m_zvalues)
	{
		z += delta.z();
	}
}

std::shared_ptr<BoundingBox> GeoGrid::bb() const { return m_bb; }

void GeoGrid::updateCache()
{
	if (currentBackend() == MeshBackend::kBvh)
	{
		m_members.clear();
		m_pending.clear();
		m_offsets.clear();
		m_ids.clear();
		m_xvalues.clear();
		m_yvalues.clear();
		m_zvalues.clear();
		return;
	}

	const auto n = m_rx * m_ry * m_rz;
	if (currentBackend() == MeshBackend::kRef)
	{
		m_members.clear();
		m_members.resize(n);
		m_pending.clear();
		m_offsets.clear();
		m_ids.clear();
	}
	else
	{
		m_members.clear();
		m_pending.clear();
		m_offsets.clear();
		m_ids.clear();
	}
	m_xvalues.resize(m_rx + 1);

	// Recording xlices to the grid.
	auto xlen = m_bb->xLength();
	m_xSlice = xlen / scalar(m_rx);
	auto k = 0u;
	m_xvalues[0] = m_bb->minX();
	for (auto i = 1u; i < m_rx + 1; i++)
	{
		m_xvalues[i] = m_xvalues[i - 1] + m_xSlice;
	}

	m_yvalues.resize(m_ry + 1);
	m_ySlice = m_bb->yLength() / (scalar)(m_ry);
	k = 0u;
	for (auto &yval : m_yvalues)
	{
		yval = m_bb->minY() + m_ySlice * k++;
	}

	m_zvalues.resize(m_rz + 1);
	m_zSlice = m_bb->zLength() / (scalar)(m_rz);
	k = 0u;
	for (auto &zval : m_zvalues)
	{
		zval = m_bb->minZ() + m_zSlice * k++;
	}

	m_c_xBoxSize = m_bb->xLength() / (scalar)(m_xvalues.size() - 1);
	m_c_yBoxSize = m_bb->yLength() / (scalar)(m_yvalues.size() - 1);
	m_c_zBoxSize = m_bb->zLength() / (scalar)(m_zvalues.size() - 1);
}

void GeoGrid::setResolution(unsigned int x, unsigned int y, unsigned int z)
{
	m_rx = x;
	m_ry = y;
	m_rz = z;

	updateCache();
}

void GeoGrid::setBb(const std::shared_ptr<BoundingBox> &bb)
{
	m_bb = bb;

	auto d = m_bb->diagonal();

	setResolution(MU::clamp((unsigned int)(d.x() * 84.0), 4u, 84u),
	              MU::clamp((unsigned int)(d.y() * 84.0), 4u, 84u),
	              MU::clamp((unsigned int)(d.z() * 84.0), 4u, 84u));
}

unsigned long GeoGrid::size() const { return m_rx * m_ry * m_rz; }

unsigned long GeoGrid::index(unsigned int a, unsigned int b,
                             unsigned int c) const
{
	return ((m_ry * m_rx) * c) + (m_rx * b) + a;
}

unsigned long GeoGrid::numVoxels() const { return size(); }

unsigned int GeoGrid::rx() const { return m_rx; }

void GeoGrid::setRx(unsigned int rx) { m_rx = rx; }

unsigned int GeoGrid::ry() const { return m_ry; }

void GeoGrid::setRy(unsigned int ry) { m_ry = ry; }

unsigned int GeoGrid::rz() const { return m_rz; }

void GeoGrid::setRz(unsigned int rz) { m_rz = rz; }

unsigned long GeoGrid::lookupVoxel(const v3s &v, int &a, int &b, int &c) const
{
	const auto less_or_equal = [](scalar lhs, scalar rhs) { return lhs <= rhs; };

	auto it = std::lower_bound(m_xvalues.begin(), m_xvalues.end() - 1u, v.x(),
	                           less_or_equal);
	a = it <= m_xvalues.begin() ? 0u : it - m_xvalues.begin() - 1u;

	it = std::lower_bound(m_yvalues.begin(), m_yvalues.end() - 1u, v.y(),
	                      less_or_equal);
	b = it <= m_yvalues.begin() ? 0u : it - m_yvalues.begin() - 1u;

	it = std::lower_bound(m_zvalues.begin(), m_zvalues.end() - 1u, v.z(),
	                      less_or_equal);
	c = it <= m_zvalues.begin() ? 0u : it - m_zvalues.begin() - 1u;

#if _DEBUG
	if (a < 0 || b < 0 || c < 0)
	{
		std::cerr << "index out of bounds in GeoGrid " << __LINE__ << std::endl;
	}
#endif

	return index(a, b, c);
}

unsigned long GeoGrid::linearLookupVoxel(const v3s &v, int &a, int &b,
                                         int &c) const
{

	a = (v.x() - m_bb->minX()) / m_c_xBoxSize;
	if (a == m_rx)
	{
		a--;
	}

	b = (v.y() - m_bb->minY()) / m_c_yBoxSize;
	if (b == m_ry)
	{
		b--;
	}

	c = (v.z() - m_bb->minZ()) / m_c_zBoxSize;
	if (c == m_rz)
	{
		c--;
	}

#if _DEBUG
	if (a < 0 || b < 0 || c < 0)
	{
		std::cerr << "index out of bounds in GeoGrid " << __LINE__ << std::endl;
	}
#endif

	return index(a, b, c);
}

void GeoGrid::locateAndRegister(const TriRef &tri, unsigned long triangleID)
{
	if (currentBackend() == MeshBackend::kRef)
	{
		locateAndRegisterRef(tri, triangleID);
		return;
	}
	if (currentBackend() == MeshBackend::kBvh)
	{
		return;
	}
	locateAndRegisterCsr(tri, triangleID);
}

void GeoGrid::locateAndRegisterRef(const TriRef &tri, unsigned long triangleID)
{
	int a1, b1, c1;
	auto idx1 = linearLookupVoxel(tri.p1, a1, b1, c1);

	int a2, b2, c2;
	auto idx2 = linearLookupVoxel(tri.p2, a2, b2, c2);

	int a3, b3, c3;
	auto idx3 = linearLookupVoxel(tri.p3, a3, b3, c3);

	// like in the most cases.
	if (idx1 == idx2 && idx2 == idx3)
	{
		if (indexIsValid(idx1))
		{
			if (m_members[idx1] == nullptr)
			{
				m_members[idx1] = std::make_unique<SearchResult>(
				    0ul, std::make_shared<std::vector<unsigned long>>());
			}

			m_members[idx1]->listRef->emplace_back(triangleID);
		}
		else
		{
			std::cerr << "Vertex added to GeoGrid wich has an invalid index"
			          << std::endl;
		}

		return;
	}

	auto aMin = std::min(a3, std::min(a1, a2));
	auto bMin = std::min(b3, std::min(b1, b2));
	auto cMin = std::min(c3, std::min(c1, c2));

	auto aMax = std::max(a3, std::max(a1, a2));
	auto bMax = std::max(b3, std::max(b1, b2));
	auto cMax = std::max(c3, std::max(c1, c2));

	// for(auto&& index:indices)
	for (auto x = aMin; x <= aMax; x++)
		for (auto y = bMin; y <= bMax; y++)
			for (auto z = cMin; z <= cMax; z++)
			{
				const auto idx = index(x, y, z);

				if (indexIsValid(idx))
				{
					if (!m_members[idx])
					{
						m_members[idx] = std::make_unique<SearchResult>(
						    0ul, std::make_shared<std::vector<unsigned long>>());
					}

					m_members[idx]->index = idx;
					m_members[idx]->listRef->emplace_back(triangleID);
				}
				else
				{
					std::cout << "Looking up for index invalid while adding points "
					          << idx << "\t x: " << x << "\t y: " << y << "\t z: " << z
					          << std::endl;
				}
			}
}

void GeoGrid::locateAndRegisterCsr(const TriRef &tri, unsigned long triangleID)
{
	int a1, b1, c1;
	auto idx1 = linearLookupVoxel(tri.p1, a1, b1, c1);

	int a2, b2, c2;
	auto idx2 = linearLookupVoxel(tri.p2, a2, b2, c2);

	int a3, b3, c3;
	auto idx3 = linearLookupVoxel(tri.p3, a3, b3, c3);

	const auto push = [&](unsigned long idx) {
		if (indexIsValid(static_cast<long>(idx)))
		{
			m_pending.emplace_back(static_cast<std::uint32_t>(idx),
			                       static_cast<std::uint32_t>(triangleID));
		}
	};

	if (idx1 == idx2 && idx2 == idx3)
	{
		push(idx1);
		return;
	}

	auto aMin = std::min(a3, std::min(a1, a2));
	auto bMin = std::min(b3, std::min(b1, b2));
	auto cMin = std::min(c3, std::min(c1, c2));

	auto aMax = std::max(a3, std::max(a1, a2));
	auto bMax = std::max(b3, std::max(b1, b2));
	auto cMax = std::max(c3, std::max(c1, c2));

	for (auto x = aMin; x <= aMax; x++)
		for (auto y = bMin; y <= bMax; y++)
			for (auto z = cMin; z <= cMax; z++)
			{
				push(index(x, y, z));
			}
}

void GeoGrid::finalize()
{
	if (currentBackend() == MeshBackend::kRef ||
	    currentBackend() == MeshBackend::kBvh)
	{
		return;
	}

	const auto n = size();
	m_offsets.assign(n + 1, 0);
	if (m_pending.empty())
	{
		m_ids.clear();
		return;
	}

	std::stable_sort(m_pending.begin(), m_pending.end(),
	                 [](const auto &a, const auto &b) { return a.first < b.first; });

	m_ids.resize(m_pending.size());
	std::uint32_t cursor = 0;
	std::uint32_t cell = 0;
	for (std::size_t i = 0; i < m_pending.size();)
	{
		const auto c = m_pending[i].first;
		while (cell < c && cell < n)
		{
			m_offsets[cell + 1] = cursor;
			cell++;
		}
		while (i < m_pending.size() && m_pending[i].first == c)
		{
			m_ids[cursor++] = m_pending[i].second;
			i++;
		}
		if (c < n)
		{
			m_offsets[c + 1] = cursor;
			cell = c + 1;
		}
	}
	while (cell < n)
	{
		m_offsets[cell + 1] = cursor;
		cell++;
	}

	unsigned long occupied = 0;
	for (unsigned long i = 0; i < n; i++)
	{
		if (m_offsets[i + 1] > m_offsets[i])
		{
			occupied++;
		}
	}

	std::cout << " -- mesh: csr GeoGrid " << m_rx << "x" << m_ry << "x" << m_rz
	          << ", " << occupied << " occupied, " << m_ids.size() << " ids --"
	          << std::endl;

	m_pending.clear();
	m_pending.shrink_to_fit();
}

const std::uint32_t *GeoGrid::cellIds(unsigned long idx, unsigned &count) const
{
	if (m_offsets.size() < 2 || idx + 1 >= m_offsets.size())
	{
		count = 0;
		return nullptr;
	}
	const auto a = m_offsets[idx];
	const auto b = m_offsets[idx + 1];
	count = static_cast<unsigned>(b - a);
	return count ? m_ids.data() + a : nullptr;
}

bool GeoGrid::hasTriangles(const long idx) const
{
	if (currentBackend() != MeshBackend::kRef)
	{
		unsigned count = 0;
		cellIds(static_cast<unsigned long>(idx), count);
		return count != 0;
	}
	return !(m_members[idx] == nullptr);
}

bool GeoGrid::indexIsValid(const long idx) const
{
	return !(idx < 0l || idx >= numVoxels());
}

const SearchResult *GeoGrid::getList(const Ray &ray, v3s &sp) const
{
	long retVal{-1l};
	long prevretVal{-2l};

	const auto &d = ray.direction();
	const auto &p = ray.origin();

	auto velX = d.xPositive() ? 1 : 0;
	auto velY = d.yPositive() ? 1 : 0;
	auto velZ = d.zPositive() ? 1 : 0;

	int idX;
	int idY;
	int idZ;

	do
	{
		//		std::cout << "sp: " << sp << std::endl;

		retVal = linearLookupVoxel(sp, idX, idY, idZ);
		PERF_COUNT(kMeshBucketLookup);

		//		std::cout << "\tidx: " << idX << "idx: " << idY << "idx: " << idZ
		//		          << std::endl;

		//		std::cout << "Retval  ::" << retVal << "::" << std::endl;
		if (!indexIsValid(retVal) || retVal == prevretVal)
		{
			return nullptr;
		}

		// std::cout << "index value: " << retVal << std::endl;
		// prevretVal = retVal;

		auto xVal = m_xvalues[idX + velX] - p.x();
		auto yVal = m_yvalues[idY + velY] - p.y();
		auto zVal = m_zvalues[idZ + velZ] - p.z();

		v3s intersectX = MU::rectAndXPlane(d, xVal);
		if (fabs(intersectX.y()) <= fabs(yVal) &&
		    fabs(intersectX.z()) <= fabs(zVal))
		{
			sp = p + intersectX + v3s((velX ? 1.0 : -1.0) / 100.0, 0.0, 0.0);
		}

		v3s intersectY = MU::rectAndYPlane(d, yVal);
		if (fabs(intersectY.x()) <= fabs(xVal) &&
		    fabs(intersectY.z()) <= fabs(zVal))
		{
			sp = p + intersectY + v3s(0.0, (velY ? 1.0 : -1.0) / 100.0, 0.0);
		}

		v3s intersectZ = MU::rectAndZPlane(d, zVal);
		if (fabs(intersectZ.x()) <= fabs(xVal) &&
		    fabs(intersectZ.y()) <= fabs(yVal))
		{
			sp = p + intersectZ + v3s(0.0, 0.0, (velZ ? 1.0 : -1.0) / 100.0);
		}

		if (hasTriangles(retVal))
		{
			return m_members[retVal].get();
		}
	} while (indexIsValid(retVal) && m_bb->contains(sp));

	return nullptr;
}
