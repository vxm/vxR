#include "FractureCloud.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "MathUtils.h"
#include "Matrix44.h"

using namespace vxCore;

namespace
{

scalar sphereHit(const Ray &ray, const v3s &center, scalar radius)
{
	const v3s d = ray.direction();
	const v3s toCenter = center - ray.origin();
	const scalar a = d.dot(d);
	if (radius <= 0 || a <= 0)
		return -1;
	const scalar t = toCenter.dot(d) / a;
	const v3s offset = toCenter - d * t;
	const scalar chord2 = radius * radius - offset.dot(offset);
	if (chord2 < 0)
		return -1;
	const scalar halfChord = std::sqrt(chord2 / a);
	const scalar entry = t - halfChord;
	if (entry >= 0)
		return entry;
	const scalar exit = t + halfChord;
	return exit > 0 ? exit : -1;
}

bool slab(const Ray &ray, const scalar min[3], const scalar max[3], scalar &tEnter)
{
	scalar t0 = 0;
	scalar t1 = std::numeric_limits<scalar>::max();
	const v3s o = ray.origin();
	const v3s d = ray.direction();
	const scalar origin[3] = {o.x(), o.y(), o.z()};
	const scalar dir[3] = {d.x(), d.y(), d.z()};
	for (int i = 0; i < 3; ++i)
	{
		if (std::fabs(dir[i]) < scalar(1e-12))
		{
			if (origin[i] < min[i] || origin[i] > max[i])
				return false;
			continue;
		}
		scalar ta = (min[i] - origin[i]) / dir[i];
		scalar tb = (max[i] - origin[i]) / dir[i];
		if (ta > tb)
			std::swap(ta, tb);
		t0 = std::max(t0, ta);
		t1 = std::min(t1, tb);
		if (t0 > t1)
			return false;
	}
	tEnter = t0;
	return true;
}

std::uint64_t cellKey(int x, int y, int z)
{
	return (std::uint64_t(std::uint32_t(x)) << 42) ^ (std::uint64_t(std::uint32_t(y)) << 21) ^
		   std::uint64_t(std::uint32_t(z));
}

} // namespace

FractureCloud::FractureCloud()
{
	m_type = VisibleType::kSemitransparent;
}

void FractureCloud::setHost(const v3s &center, scalar radius, scalar fill)
{
	m_hostCenter = center;
	m_hostRadius = radius;
	m_hostFill = fill;
}

void FractureCloud::setPoints(std::vector<v3s> points, std::vector<v3s> normals)
{
	m_centers.clear();
	m_normals.clear();
	m_centers.reserve(points.size());
	m_normals.reserve(points.size());
	const Matrix44 normalMatrix = m_transform.inverse().transpose();
	for (std::size_t i = 0; i < points.size(); ++i)
	{
		m_centers.push_back(m_transform.transformPoint(points[i]));
		v3s n = i < normals.size() ? normals[i] : v3s(0, 0, 0);
		if (n.length() > 0)
		{
			n = normalMatrix.transformVector(n);
			if (n.length() > 0)
				n.setUnit();
		}
		m_normals.push_back(n);
	}
	fitToHost();
	subsample();
	if (m_hostRadius > 0)
	{
		const scalar limit = std::max(scalar(0), m_hostRadius - m_radius);
		std::vector<v3s> keptCenters;
		std::vector<v3s> keptNormals;
		keptCenters.reserve(m_centers.size());
		keptNormals.reserve(m_normals.size());
		for (std::size_t i = 0; i < m_centers.size(); ++i)
		{
			if ((m_centers[i] - m_hostCenter).length() > limit)
				continue;
			keptCenters.push_back(m_centers[i]);
			keptNormals.push_back(i < m_normals.size() ? m_normals[i] : v3s(0, 0, 0));
		}
		m_centers.swap(keptCenters);
		m_normals.swap(keptNormals);
	}
	buildTree();
	updateBoundingBox();
}

v3s FractureCloud::shadingNormal(std::size_t index) const
{
	if (index >= m_normals.size())
		return {};
	return m_normals[index];
}

void FractureCloud::fitToHost()
{
	if (!(m_hostRadius > 0) || m_centers.empty())
		return;

	v3s centroid;
	for (const auto &p : m_centers)
		centroid += p;
	centroid = centroid / scalar(m_centers.size());

	scalar maxDist = 0;
	for (const auto &p : m_centers)
		maxDist = std::max(maxDist, (p - centroid).length());
	if (!(maxDist > 0))
		return;

	const scalar target = std::max(scalar(0), m_hostRadius * m_hostFill - m_radius);
	const scalar scale = target / maxDist;
	for (auto &p : m_centers)
		p = m_hostCenter + (p - centroid) * scale;
}

void FractureCloud::subsample()
{
	if (!(m_minDistance > 0) || m_centers.size() < 2)
		return;

	const scalar cell = m_minDistance;
	std::unordered_map<std::uint64_t, std::vector<v3s>> grid;
	std::vector<v3s> kept;
	std::vector<v3s> keptNormals;
	kept.reserve(m_centers.size());
	keptNormals.reserve(m_normals.size());
	const scalar min2 = m_minDistance * m_minDistance;

	for (std::size_t i = 0; i < m_centers.size(); ++i)
	{
		const v3s &p = m_centers[i];
		const int cx = int(std::floor(p.x() / cell));
		const int cy = int(std::floor(p.y() / cell));
		const int cz = int(std::floor(p.z() / cell));
		bool far = true;
		for (int dz = -1; dz <= 1 && far; ++dz)
			for (int dy = -1; dy <= 1 && far; ++dy)
				for (int dx = -1; dx <= 1 && far; ++dx)
				{
					const auto it = grid.find(cellKey(cx + dx, cy + dy, cz + dz));
					if (it == grid.end())
						continue;
					for (const auto &q : it->second)
					{
						if ((p - q).dot(p - q) < min2)
						{
							far = false;
							break;
						}
					}
				}
		if (!far)
			continue;
		kept.push_back(p);
		keptNormals.push_back(i < m_normals.size() ? m_normals[i] : v3s(0, 0, 0));
		grid[cellKey(cx, cy, cz)].push_back(p);
	}
	m_centers.swap(kept);
	m_normals.swap(keptNormals);
}

void FractureCloud::buildTree()
{
	m_nodes.clear();
	m_order.resize(m_centers.size());
	for (std::uint32_t i = 0; i < m_order.size(); ++i)
		m_order[i] = i;
	if (m_order.empty())
		return;
	m_nodes.reserve(m_order.size() * 2);
	buildNode(0, std::uint32_t(m_order.size()));
}

std::uint32_t FractureCloud::buildNode(std::uint32_t start, std::uint32_t count)
{
	Node node;
	node.start = start;
	node.count = count;
	node.min[0] = node.min[1] = node.min[2] = std::numeric_limits<scalar>::max();
	node.max[0] = node.max[1] = node.max[2] = -std::numeric_limits<scalar>::max();
	v3s centroid;
	for (std::uint32_t i = 0; i < count; ++i)
	{
		const v3s &c = m_centers[m_order[start + i]];
		node.min[0] = std::min(node.min[0], c.x() - m_radius);
		node.min[1] = std::min(node.min[1], c.y() - m_radius);
		node.min[2] = std::min(node.min[2], c.z() - m_radius);
		node.max[0] = std::max(node.max[0], c.x() + m_radius);
		node.max[1] = std::max(node.max[1], c.y() + m_radius);
		node.max[2] = std::max(node.max[2], c.z() + m_radius);
		centroid += c;
	}
	centroid = centroid / scalar(count);

	const std::uint32_t id = std::uint32_t(m_nodes.size());
	m_nodes.push_back(node);
	if (count <= 4)
		return id;

	const scalar ext[3] = {node.max[0] - node.min[0], node.max[1] - node.min[1],
						   node.max[2] - node.min[2]};
	int axis = 0;
	if (ext[1] > ext[axis])
		axis = 1;
	if (ext[2] > ext[axis])
		axis = 2;
	const scalar mid = axis == 0 ? centroid.x() : axis == 1 ? centroid.y() : centroid.z();
	auto begin = m_order.begin() + start;
	auto end = begin + count;
	auto split = std::partition(begin, end, [&](std::uint32_t index) {
		const v3s &c = m_centers[index];
		return (axis == 0 ? c.x() : axis == 1 ? c.y() : c.z()) < mid;
	});
	std::uint32_t leftCount = std::uint32_t(split - begin);
	if (leftCount == 0 || leftCount == count)
		leftCount = count / 2;

	m_nodes[id].count = 0;
	m_nodes[id].left = buildNode(start, leftCount);
	m_nodes[id].right = buildNode(start + leftCount, count - leftCount);
	return id;
}

bool FractureCloud::hitSphere(const Ray &ray, const v3s &center, scalar &tHit) const
{
	tHit = sphereHit(ray, center, m_radius);
	return tHit >= 0;
}

int FractureCloud::closestHit(const Ray &ray, Collision &col, bool any) const
{
	if (m_nodes.empty())
	{
		col.setValid(false);
		return 0;
	}

	scalar best = std::numeric_limits<scalar>::max();
	std::uint32_t bestIndex = 0;
	bool found = false;
	std::uint32_t stack[64];
	std::size_t sp = 0;
	stack[sp++] = 0;
	while (sp)
	{
		const Node &node = m_nodes[stack[--sp]];
		scalar tEnter = 0;
		if (!slab(ray, node.min, node.max, tEnter) || tEnter > best)
			continue;
		if (node.count)
		{
			for (std::uint32_t i = 0; i < node.count; ++i)
			{
				const auto index = m_order[node.start + i];
				scalar tHit = -1;
				if (!hitSphere(ray, m_centers[index], tHit) || tHit >= best)
					continue;
				best = tHit;
				bestIndex = index;
				found = true;
				if (any)
					break;
			}
			if (any && found)
				break;
			continue;
		}
		if (sp + 2 > 64)
			continue;
		stack[sp++] = node.left;
		stack[sp++] = node.right;
	}

	if (!found)
	{
		col.setValid(false);
		return 0;
	}

	const v3s point = ray.origin() + ray.direction() * best;
	const v3s normal = (point - m_centers[bestIndex]).unit();
	col.setPosition(point);
	col.setNormal(normal);
	col.setUV(MU::normalToCartesian(normal));
	col.setColor(m_color);
	col.m_primitiveId = bestIndex;
	col.setValid(true);
	return 1;
}

void FractureCloud::updateBoundingBox()
{
	m_bb->clear();
	for (const auto &c : m_centers)
	{
		m_bb->extend({c.x() + m_radius, c.y() + m_radius, c.z() + m_radius});
		m_bb->extend({c.x() - m_radius, c.y() - m_radius, c.z() - m_radius});
	}
}

bool FractureCloud::throwRay(const Ray &ray) const { return hasCollision(ray); }

int FractureCloud::throwRay(const Ray &ray, Collision &col) const
{
	return closestHit(ray, col, false);
}

bool FractureCloud::hasCollision(const Ray &ray) const
{
	Collision col;
	return closestHit(ray, col, true) == 1;
}
