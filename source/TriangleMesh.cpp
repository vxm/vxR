#include "TriangleMesh.h"
#include "CellMarcher.h"
#include "CompensatedSum.h"
#include "Curvature.h"
#include "PerfStats.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <tuple>

#define DRAWBBOX 0

using namespace vxCore;

const v2s TriangleMesh::defaultUV = {0.5, 0.5};

TriangleMesh::TriangleMesh() : Geometry() {}

std::vector<TriRef> &TriangleMesh::triangles() { return m_triangles; }

std::vector<v2s> &TriangleMesh::uvs() { return m_uvs; }

std::vector<v2s> TriangleMesh::uvs() const { return m_uvs; }

void TriangleMesh::setUvs(const std::vector<v2s> &uvs) { m_uvs = uvs; }

std::vector<v3s> &TriangleMesh::vertexNormals() { return m_vertexNormals; }

std::vector<v3s> TriangleMesh::vertexNormals() const { return m_vertexNormals; }

void TriangleMesh::setVertexNormals(const std::vector<v3s> &vertexNormals)
{
	m_vertexNormals = vertexNormals;
}

std::vector<v3s> TriangleMesh::vertices() const { return m_vertices; }

std::vector<v3s> &TriangleMesh::vertices() { return m_vertices; }

void TriangleMesh::setVertices(const std::vector<v3s> &vertices)
{
	m_vertices = vertices;
}

void TriangleMesh::clear()
{
	m_cornerNormals.clear();
	m_curvature.clear();
	m_bb->clear();
	m_vertices.clear();
	m_vertexNormals.clear();
	m_faceNormals.clear();
	m_uvs.clear();
	m_triangles.clear();
}

void TriangleMesh::open()
{
	m_cornerNormals.clear();
	m_curvature.clear();
	m_worldToMaterial = m_transform.inverse();
	m_openForEdition = true;
}

namespace
{

std::string bvhCachePath(const std::string &ply, const scalar transform[16])
{
	std::uint64_t hash = 14695981039346656037ull;
	const auto *bytes = reinterpret_cast<const unsigned char *>(transform);
	for (std::size_t i = 0; i < sizeof(scalar) * 16; ++i)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}

	std::ostringstream name;
	name << ply << '.' << std::hex << std::setfill('0') << std::setw(16) << hash
		 << ".mbvh";
	return name.str();
}

bool bvhCacheStamp(const std::string &ply, const Matrix44 &transform,
				   MeshBvh::CacheStamp &stamp)
{
	if (ply.empty())
	{
		return false;
	}

	std::error_code error;
	const auto bytes = std::filesystem::file_size(ply, error);
	if (error)
	{
		return false;
	}
	const auto mtime = std::filesystem::last_write_time(ply, error);
	if (error)
	{
		return false;
	}

	stamp.sourceBytes = static_cast<std::uint64_t>(bytes);
	stamp.sourceMtime =
		static_cast<std::int64_t>(mtime.time_since_epoch().count());
	transform.get(stamp.transform);
	return true;
}

} // namespace

void TriangleMesh::close(Use use)
{
	// Grid conversion consumes the triangles once and never casts a ray at
	// this temporary mesh. Avoid building or caching a tree for each copy.
	if (use == Use::Voxelization)
	{
		m_bb->close();
		m_openForEdition = false;
		return;
	}
	auto triangleID = 0ul;
	if (m_smoothAngle > 0 && !m_triangles.empty())
		prepareNormals();

	updateAccelerationStuctures();

	if (GeoGrid::backend() == MeshBackend::kBvh)
	{
		MeshBvh::CacheStamp stamp;
		const auto stamped = bvhCacheStamp(m_constructionPath, m_transform, stamp);
		const auto cachePath =
			stamped ? bvhCachePath(m_constructionPath, stamp.transform) : std::string{};

		if (stamped && m_bvh.readCache(cachePath, m_triangles.size(), stamp))
		{
			std::cout << " -- mesh: bvh cache " << m_bvh.buildInfo().triangles
					  << " tris, " << m_bvh.buildInfo().nodes << " nodes --"
					  << std::endl;
		}
		else
		{
			m_bvh.build(m_triangles);
			if (stamped && m_bvh.writeCache(cachePath, stamp))
			{
				std::cout << " -- mesh: bvh cache written " << cachePath << " --"
						  << std::endl;
			}
		}
		m_openForEdition = false;
		return;
	}

	for (auto &tref : m_triangles)
	{
		m_grid.locateAndRegister(tref, triangleID);
		triangleID++;
	}

	m_grid.finalize();
	m_openForEdition = false;
}

std::vector<std::size_t> TriangleMesh::positionGroups() const
{
	// PLYs with per-face normals or UV seams may duplicate every corner.
	// Group exactly coincident positions for this calculation alone.
	std::vector<std::size_t> group(m_vertices.size());
	{
		std::vector<std::size_t> order(m_vertices.size());
		std::iota(order.begin(), order.end(), std::size_t{0});
		const auto key = [&](std::size_t i) {
			const auto &p = m_vertices[i];
			return std::make_tuple(p.x(), p.y(), p.z(), i);
		};
		std::sort(order.begin(), order.end(), [&](std::size_t i, std::size_t j) {
			return key(i) < key(j);
		});
		std::size_t first = order.front();
		for (auto i : order)
		{
			if (m_vertices[i] != m_vertices[first])
				first = i;
			group[i] = first;
		}
	}

	return group;
}

void TriangleMesh::prepareNormals()
{
	// Each connected fan at a vertex gets its own angle-weighted normal.
	// A point contact, boundary or non-manifold edge cannot merge two fans.
	const auto group = positionGroups();
	const std::size_t count = 3 * m_triangles.size();
	std::vector<std::size_t> parent(count);
	std::iota(parent.begin(), parent.end(), std::size_t{0});
	const auto root = [&](std::size_t c) {
		while (parent[c] != c)
		{
			parent[c] = parent[parent[c]];
			c = parent[c];
		}
		return c;
	};
	const auto next = [](std::size_t i) { return i % 3 == 2 ? i - 2 : i + 1; };
	struct Edge { std::size_t low, high, start; };
	std::vector<Edge> edges;
	edges.reserve(count);
	const auto corners = [](const TriRef &t) {
		return std::array<const v3s *, 3>{&t.p1, &t.p2, &t.p3};
	};
	for (std::size_t f = 0; f < m_triangles.size(); ++f)
	{
		const auto &t = m_triangles[f];
		if (!(t.n1.dot(t.n1) > 0))
			continue;
		const auto p = corners(t);
		for (int i = 0; i < 3; ++i)
		{
			const auto a = group[p[i] - m_vertices.data()];
			const auto b = group[p[(i + 1) % 3] - m_vertices.data()];
			edges.push_back({std::min(a, b), std::max(a, b), 3 * f + i});
		}
	}
	std::sort(edges.begin(), edges.end(), [](const Edge &a, const Edge &b) {
		return std::tie(a.low, a.high, a.start) < std::tie(b.low, b.high, b.start);
	});
	// Include equality even when cos(90 degrees) rounds just above zero.
	const scalar threshold = std::cos(m_smoothAngle * MU::PI / 180)
							 - 4 * std::numeric_limits<scalar>::epsilon();
	for (std::size_t i = 0; i < edges.size();)
	{
		std::size_t end = i + 1;
		while (end < edges.size() && edges[i].low == edges[end].low && edges[i].high == edges[end].high)
			++end;
		if (end - i == 2)
		{
			const auto a = edges[i].start, b = edges[i + 1].start;
			const auto &ta = m_triangles[a / 3], &tb = m_triangles[b / 3];
			if (*corners(ta)[a % 3] == *corners(tb)[next(b) % 3] && ta.n1.dot(tb.n1) >= threshold)
			{
				parent[root(a)] = root(next(b));
				parent[root(next(a))] = root(b);
			}
		}
		i = end;
	}
	m_cornerNormals.assign(count, v3s::zero);
	for (std::size_t f = 0; f < m_triangles.size(); ++f)
	{
		const auto &t = m_triangles[f];
		const auto p = corners(t);
		for (int i = 0; i < 3; ++i)
		{
			const auto u = *p[(i + 1) % 3] - *p[i], v = *p[(i + 2) % 3] - *p[i];
			const scalar angle = std::atan2(u.cross(v).length(), u.dot(v));
			m_cornerNormals[root(3 * f + i)] += t.n1 * angle;
		}
	}
	for (std::size_t i = 0; i < count; ++i)
	{
		auto &n = m_cornerNormals[i];
		if (parent[i] == i && n.dot(n) > 0)
			n.setUnit();
	}
	for (std::size_t i = 0; i < count; ++i)
		m_cornerNormals[i] = m_cornerNormals[root(i)];
	for (std::size_t i = 0; i < count; ++i)
	{
		auto &n = m_cornerNormals[i];
		const auto &face = m_triangles[i / 3].n1;
		if (!(n.dot(face) > 0))
			n = face;
	}
}

std::optional<v3s> TriangleMesh::geometricNormal(const Collision &hit) const
{
	if (!m_cornerNormals.empty() && hit.m_primitiveId < m_triangles.size())
		return m_triangles[hit.m_primitiveId].n1;
	return std::nullopt;
}

void TriangleMesh::prepareCurvature()
{
	if (!m_curvature.empty() || m_triangles.empty() || m_vertices.empty())
		return;
	const auto group = positionGroups();
	// Area-weighted geometric normals keep bumps and authored shading
	// normals out of the measurement. Use authored normals for orientation
	// only, e.g. if the import transform reversed the winding.
	struct Vertex
	{
		v3s normal = v3s::zero;
		CompensatedSum bending, area;
	};
	std::vector<Vertex> vertices(m_vertices.size());
	const auto vertex = [&](const v3s &p) -> Vertex & {
		return vertices[group[&p - m_vertices.data()]];
	};
	for (const auto &t : m_triangles)
	{
		const auto n = (t.p2 - t.p1).cross(t.p3 - t.p1);
		vertex(t.p1).normal += n;
		vertex(t.p2).normal += n;
		vertex(t.p3).normal += n;
	}
	for (std::size_t i = 0; i < vertices.size(); ++i)
	{
		auto &n = vertices[i].normal;
		const scalar length = n.length();
		n = length > 0 ? n / length : v3s::zero;
		if (i < m_vertexNormals.size() && n.dot(m_vertexNormals[i]) < 0)
			n.invert();
	}

	// H = half the surface divergence of the linearly interpolated normal.
	// Multiplying by twice the triangle area cancels the denominator of
	// the barycentric gradients. Average over each vertex's incident faces.
	for (const auto &t : m_triangles)
	{
		const v3s u = t.p2 - t.p1, v = t.p3 - t.p1;
		const v3s cross = u.cross(v);
		const scalar area2 = cross.length();
		if (!(area2 > 0))
			continue;
		const v3s n = cross / area2;
		auto &a = vertex(t.p1), &b = vertex(t.p2), &c = vertex(t.p3);
		const scalar bending = 0.5 * ((b.normal - a.normal).dot(v.cross(n)) +
									  (c.normal - a.normal).dot(n.cross(u)));
		for (auto *corner : {&a, &b, &c})
		{
			corner->bending.add(bending);
			corner->area.add(area2);
		}
	}
	m_curvature.resize(vertices.size());
	for (std::size_t i = 0; i < vertices.size(); ++i)
	{
		const auto &a = vertices[group[i]];
		const scalar area = a.area.value();
		m_curvature[i] = area > 0 ? a.bending.value() / area : 0;
	}
}

static v3s barycentrics(const TriRef &t, const v3s &point)
{
	const v3s u = t.p2 - t.p1, v = t.p3 - t.p1, p = point - t.p1;
	const v3s n = u.cross(v);
	const scalar det = n.dot(n);
	if (!(det > 0))
		return v3s::constX;
	const scalar b = p.cross(v).dot(n) / det;
	const scalar c = u.cross(p).dot(n) / det;
	return {1 - b - c, b, c};
}

scalar TriangleMesh::curvatureMask(const Collision &hit, scalar scale) const
{
	if (m_curvature.empty() || hit.m_primitiveId >= m_triangles.size() || !(scale > 0))
		return 0;
	const auto &t = m_triangles[hit.m_primitiveId];
	const v3s w = barycentrics(t, hit.position());
	const auto h = [&](const v3s &q) { return m_curvature[&q - m_vertices.data()]; };
	return Curvature::smooth(w.x() * h(t.p1) + w.y() * h(t.p2) + w.z() * h(t.p3), scale);
}

void TriangleMesh::updateAccelerationStuctures()
{
	m_bb->close();
	if (GeoGrid::backend() != MeshBackend::kBvh)
	{
		m_grid.setBb(m_bb);
	}
}

std::string TriangleMesh::constructionPath() const
{
	return m_constructionPath;
}

void TriangleMesh::setConstructionPath(const std::string &constructionPath)
{
	m_constructionPath = constructionPath;
}

void TriangleMesh::addVertexTransformed(const v3s &v3)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	const auto &newPoint = m_transform.transformPoint(v3);
	m_bb->extend(newPoint);
	m_vertices.emplace_back(newPoint);
}

void TriangleMesh::addVertexNormalTransformed(const v3s &normal)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	m_vertexNormals.emplace_back(m_transform.transformNormal(normal));
}

void TriangleMesh::addUV(const v2s &uv)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	m_uvs.push_back(uv);
}

TriRef &TriangleMesh::addTriangle(unsigned long a, unsigned long b,
								  unsigned long c)
{
	if (!m_openForEdition)
	{
		std::cerr << "You are editing a geometry when is closed for edition"
				  << std::endl;
	}

	auto &&uvRefA = m_uvs.empty() ? defaultUV : m_uvs[a];
	auto &&uvRefB = m_uvs.empty() ? defaultUV : m_uvs[b];
	auto &&uvRefC = m_uvs.empty() ? defaultUV : m_uvs[c];

	const auto &va = m_vertices[a];
	const auto &vb = m_vertices[b];
	const auto &vc = m_vertices[c];
	// TriRef keeps the normals by reference. The referent has to be a member
	// that outlives the triangle, not a local copy.
	const bool authored = a < m_vertexNormals.size() && b < m_vertexNormals.size() &&
						  c < m_vertexNormals.size();
	if (!m_windingVisibility && !(m_smoothAngle > 0) && authored)
	{
		m_triangles.emplace_back(va, vb, vc, m_vertexNormals[a],
								 m_vertexNormals[b], m_vertexNormals[c], uvRefA,
								 uvRefB, uvRefC);
	}
	else
	{
		auto face = (vb - va).cross(vc - va);
		if (face.dot(face) > 0)
			face.setUnit();
		if (!m_windingVisibility && m_smoothAngle > 0 && a < m_vertexNormals.size() && face.dot(m_vertexNormals[a]) < 0)
			face.invert();
		if (m_windingVisibility && !(m_smoothAngle > 0))
		{
			// TriRef uses n1 for culling. Keep any authored shading normals
			// separate, just as for the generated smooth normals.
			for (const auto i : {a, b, c})
				m_cornerNormals.push_back(authored && m_vertexNormals[i].dot(face) > 0 ?
										  m_vertexNormals[i] : face);
		}
		m_faceNormals.push_back(face);
		const auto &n = m_faceNormals.back();
		m_triangles.emplace_back(va, vb, vc, n, n, n, uvRefA, uvRefB, uvRefC);
	}

	return m_triangles.back();
}

unsigned long TriangleMesh::vertexCount() const { return m_vertices.size(); }

unsigned long TriangleMesh::triangleCount() const { return m_triangles.size(); }

unsigned long TriangleMesh::vertexNormalsCount() const
{
	return m_vertexNormals.size();
}

unsigned long TriangleMesh::uvsCount() const { return m_uvs.size(); }

bool TriangleMesh::throwRay(const Ray &ray) const
{
	return Geometry::throwRay(ray);
}

int TriangleMesh::throwRay(const Ray &ray, Collision &col) const
{
#if DRAWBBOX
	col.setColor(m_baseColor);
	col.setValid(true);

	return 1;
#else
	PERF_COUNT(kMeshCast);
	const auto mode = GeoGrid::backend();
	const int hit = mode == MeshBackend::kRef ? throwRayRef(ray, col) :
					mode == MeshBackend::kBvh ? throwRayBvh(ray, col) : throwRayCsr(ray, col);
	if (hit && !m_cornerNormals.empty())
	{
		const auto &t = m_triangles[col.m_primitiveId];
		const auto *n = m_cornerNormals.data() + 3 * col.m_primitiveId;
		const v3s w = barycentrics(t, col.position());
		const v3s smooth = n[0] * w.x() + n[1] * w.y() + n[2] * w.z();
		// Avoid flipping a shading normal across the horizon at silhouettes.
		const bool interior = ray.m_vision == VisionType::kInterior;
		col.setNormal(smooth.follows(ray.direction()) != interior ? smooth.unit() : t.n1);
	}
	return hit;
#endif
}

int TriangleMesh::throwRayRef(const Ray &ray, Collision &col) const
{
	auto &&p = ray.origin();

	std::vector<Collision> cols;
	auto &&sp = col.position();

	auto prev = m_grid.size();

	do
	{
		const auto triangles = m_grid.getList(ray, sp);

		if (!triangles || prev == triangles->index)
		{
			break;
		}

		prev = triangles->index;

		for (const auto &id : *(triangles->listRef))
		{
			if (m_triangles[id].throwRay(ray, col))
			{
				if (!ray.direction().follows((col.position() - ray.origin()).unit()))
				{
					col.m_primitiveId = id;
					cols.emplace_back(col);
				}
			}
		}
	} while (cols.empty());

	if (!cols.empty())
	{
		auto mind = (cols[0].position() - p).length();
		col = cols[0];
		int i{0};
		for (auto &&c : cols)
		{
			i++;
			auto ds = (c.position() - p).length();
			if (ds < mind)
			{
				col = c;
			}
		}

		col.setColor(m_color);
		col.setValid(true);
		return 1;
	}

	col.setValid(false);
	return 0;
}

int TriangleMesh::throwRayCsr(const Ray &ray, Collision &col) const
{
	auto &&p = ray.origin();
	const RayInv ri(ray);
	CellMarcher march;
	if (!m_bb || !march.init(*m_bb, m_grid.rx(), m_grid.ry(), m_grid.rz(), ri, ray))
	{
		col.setValid(false);
		return 0;
	}

	do
	{
		PERF_COUNT(kMeshBucketLookup);
		unsigned count = 0;
		const auto idx = march.linearIndex(m_grid.rx(), m_grid.ry());
		const auto *ids = m_grid.cellIds(idx, count);
		if (!count)
		{
			continue;
		}

		std::vector<Collision> cols;
		for (unsigned i = 0; i < count; i++)
		{
			if (m_triangles[ids[i]].throwRay(ray, col))
			{
				if (!ray.direction().follows((col.position() - ray.origin()).unit()))
				{
					col.m_primitiveId = ids[i];
					cols.emplace_back(col);
				}
			}
		}

		if (!cols.empty())
		{
			auto mind = (cols[0].position() - p).length();
			col = cols[0];
			for (auto &&c : cols)
			{
				auto ds = (c.position() - p).length();
				if (ds < mind)
				{
					col = c;
				}
			}

			col.setColor(m_color);
			col.setValid(true);
			return 1;
		}
	} while (march.advance());

	col.setValid(false);
	return 0;
}

int TriangleMesh::throwRayBvh(const Ray &ray, Collision &col) const
{
	if (m_bvh.throwRay(m_triangles, ray, col))
	{
		col.setColor(m_color);
		col.setValid(true);
		return 1;
	}
	col.setValid(false);
	return 0;
}

bool TriangleMesh::hasCollision(const Ray &ray) const
{
	if (GeoGrid::backend() == MeshBackend::kRef)
	{
		return hasCollisionRef(ray);
	}
	if (GeoGrid::backend() == MeshBackend::kBvh)
	{
		return hasCollisionBvh(ray);
	}
	return hasCollisionCsr(ray);
}

bool TriangleMesh::hasCollisionRef(const Ray &ray) const
{
	Collision col;

	m_bb->throwRay(ray, col);

	if (col.position().distance(ray.origin()) > ray.length())
	{
		return false;
	}

	// const auto &p = ray.origin();

	auto sp = col.position();

	auto prev = m_grid.size();

	do
	{
		const auto triangles = m_grid.getList(ray, sp);

		if (!triangles || prev == triangles->index)
		{
			break;
		}

		prev = triangles->index;

		for (const auto &id : *(triangles->listRef))
		{
			if (m_triangles[id].throwRay(ray, col))
			{
				return !(ray.length() > 0.0 &&
						 col.position().distance(ray.origin()) > ray.length());
			}
		}
	} while (m_bb->contains(sp));

	return false;
}

bool TriangleMesh::hasCollisionCsr(const Ray &ray) const
{
	Collision col;

	m_bb->throwRay(ray, col);

	if (col.position().distance(ray.origin()) > ray.length())
	{
		return false;
	}

	const RayInv ri(ray);
	CellMarcher march;
	if (!m_bb || !march.init(*m_bb, m_grid.rx(), m_grid.ry(), m_grid.rz(), ri, ray))
	{
		return false;
	}

	do
	{
		PERF_COUNT(kMeshBucketLookup);
		unsigned count = 0;
		const auto idx = march.linearIndex(m_grid.rx(), m_grid.ry());
		const auto *ids = m_grid.cellIds(idx, count);
		for (unsigned i = 0; i < count; i++)
		{
			if (m_triangles[ids[i]].throwRay(ray, col))
			{
				return !(ray.length() > 0.0 &&
						 col.position().distance(ray.origin()) > ray.length());
			}
		}
	} while (march.advance());

	return false;
}

bool TriangleMesh::hasCollisionBvh(const Ray &ray) const
{
	return m_bvh.hasCollision(m_triangles, ray);
}

void TriangleMesh::updateBoundingBox()
{
	m_bb->clear();

	for (const auto &v : m_vertices)
	{
		m_bb->extend(v);
	}
}

void TriangleMesh::translate(const v3s &delta)
{
	// Translate the input of the inverse transform when seating a mesh on a grid.
	m_worldToMaterial.setOrigin(m_worldToMaterial.transformPoint(delta.inverted()));
	for (auto &v : m_vertices)
	{
		v += delta;
	}
	if (m_bb)
	{
		m_bb->setMinX(m_bb->minX() + delta.x());
		m_bb->setMinY(m_bb->minY() + delta.y());
		m_bb->setMinZ(m_bb->minZ() + delta.z());
		m_bb->setMaxX(m_bb->maxX() + delta.x());
		m_bb->setMaxY(m_bb->maxY() + delta.y());
		m_bb->setMaxZ(m_bb->maxZ() + delta.z());
	}
	m_bvh.translate(delta);
	m_grid.translate(delta);
}
