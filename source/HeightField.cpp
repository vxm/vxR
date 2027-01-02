#include "HeightField.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

#include "FileUtils.h"
#include "Node.h"
#include "SandStain.h"

namespace vxCore
{
namespace
{
// VXH1 stores binary64 samples. No display transfer or normalization.
std::vector<scalar> readSamples(const std::string &path, size_t &nx, size_t &nz, scalar scale)
{
	static_assert(sizeof(scalar) == 8 && std::numeric_limits<scalar>::is_iec559);
	std::ifstream input(path, std::ios::binary);
	char line[80];
	if (!input.getline(line, sizeof(line)))
		throw std::invalid_argument("Cannot read height field header: " + path);
	std::istringstream header(line);
	std::string magic, extra;
	if (!(header >> magic >> nx >> nz) || magic != "VXH1" || header >> extra ||
		nx < 2 || nz < 2 || nx > std::numeric_limits<std::streamsize>::max() / sizeof(scalar) / nz)
		throw std::invalid_argument("Expected VXH1 columns rows (at least 2 by 2): " + path);

	const auto start = input.tellg();
	const auto bytes = static_cast<std::streamsize>(nx * nz * sizeof(scalar));
	input.seekg(0, std::ios::end);
	if (!input || input.tellg() - start != bytes)
		throw std::invalid_argument("Wrong height field payload size: " + path);
	std::vector<scalar> heights(nx * nz);
	input.seekg(start);
	if (!input.read(reinterpret_cast<char *>(heights.data()), bytes))
		throw std::invalid_argument("Cannot read height field samples: " + path);
	const std::uint16_t one = 1;
	for (auto &h : heights)
	{
		if (*reinterpret_cast<const unsigned char *>(&one) == 0)
		{
			auto *p = reinterpret_cast<unsigned char *>(&h);
			std::reverse(p, p + sizeof(h));
		}
		h *= scale;
		if (!std::isfinite(h))
			throw std::invalid_argument("Non-finite height field sample: " + path);
	}
	return heights;
}
}

SandStainMap::SandStainMap(const std::string &path, v2s first, v2s extent)
	: origin(first), size(extent)
{
	if (!(size.x() > 0 && size.y() > 0) || !std::isfinite(origin.x()) || !std::isfinite(origin.y()) ||
		!std::isfinite(origin.x()+size.x()) || !std::isfinite(origin.y()+size.y()))
		throw std::invalid_argument("Expected finite sandStainOrigin and positive sandStainSize");
	fractions = readSamples(path, nx, nz, 1);
	for (const auto f : fractions)
		if (f < 0 || f > 1)
			throw std::invalid_argument("sandStainMap fractions must be in [0,1]: " + path);
}

scalar SandStainMap::fractionAt(const v3s &centre, scalar fallback) const
{
	const scalar u = (centre.x()-origin.x())/size.x(), v = (centre.z()-origin.y())/size.y();
	if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1)) return fallback;
	const scalar x = u*(nx-1), z = v*(nz-1);
	const auto i = std::min(size_t(x), nx-2), j = std::min(size_t(z), nz-2);
	const scalar fx = x-i, fz = z-j;
	const auto *p = fractions.data() + j*nx + i;
	return (1-fz)*((1-fx)*p[0] + fx*p[1]) + fz*((1-fx)*p[nx] + fx*p[nx+1]);
}

void TriangleMesh::setHeightLayout(size_t nx, size_t nz)
{
	// The cell lookup below relies on the two triangles per cell in VXH
	// order and a common world vertical. General affines retain mesh tracing.
	m_heightCells = {};
	if (nx < 2 || nz < 2 || m_vertices.size()/nx != nz || m_vertices.size()%nx ||
		m_triangles.size() != 2*(nx-1)*(nz-1))
		throw std::invalid_argument("Inconsistent height field layout");
	for (int row = 0; row < 3; ++row)
		for (int col = 0; col < 3; ++col)
			if (m_transform(row,col) != (row == col ? 1 : 0)) return;
	m_heightCells = {nx-1,nz-1};
}

vxTriangleMeshHandle buildHeightField(Node &node)
{
	const auto *file = node.attribute("filePath");
	const auto *size = node.attribute("size");
	const auto *scale = node.attribute("heightScale");
	const auto *matrix = node.attribute("transform");
	if (!file || file->valueType != ValueType::kString || file->asString().empty() ||
		!size || size->valueType != ValueType::kVector2d ||
		(scale && scale->valueType != ValueType::kScalar && scale->valueType != ValueType::kInt) ||
		(matrix && matrix->valueType != ValueType::kMatrix44))
		throw std::invalid_argument("Expected filePath, size X Z and optional heightScale and transform on " + node.name());
	const auto extent = size->asVector2d();
	const auto transform = matrix ? matrix->asMatrix44() : Matrix44::identity44;
	const scalar determinant = transform.det3x3();
	if (!(extent.x() > 0 && extent.y() > 0) || !std::isfinite(extent.x()) ||
		!std::isfinite(extent.y()) || !std::isfinite(determinant) || determinant == 0 ||
		transform(0,3) || transform(1,3) || transform(2,3) || transform(3,3) != 1)
		throw std::invalid_argument("Expected positive size and invertible affine transform on " + node.name());
	size_t nx, nz;
	const auto h = readSamples(FileUtils::resolve(file->asString()), nx, nz,
							   scale ? node.getScalar("heightScale") : 1);
	const scalar dx = extent.x() / (nx - 1), dz = extent.y() / (nz - 1);
	const auto normalMatrix = transform.inverse().transpose();

	// A PLY cache key omits the physical size and height scale, so leave
	// constructionPath empty. Never share accelerators across different scales.
	auto mesh = std::make_shared<TriangleMesh>();
	mesh->setTransform(transform);
	mesh->setWindingVisibility();
	mesh->open();
	mesh->vertices().reserve(h.size());
	mesh->vertexNormals().reserve(h.size());
	mesh->uvs().reserve(h.size());
	mesh->triangles().reserve(2 * (nx - 1) * (nz - 1));
	for (size_t z = 0; z < nz; ++z)
		for (size_t x = 0; x < nx; ++x)
		{
			const size_t i = z * nx + x;
			const scalar u = scalar(x) / (nx - 1), v = scalar(z) / (nz - 1);
			mesh->addVertexTransformed({(u - .5) * extent.x(), h[i], (v - .5) * extent.y()});
			mesh->addUV({u, v});
			// Central differences in physical units, one-sided at the rim.
			const auto l = x ? i - 1 : i, r = x + 1 < nx ? i + 1 : i;
			const auto b = z ? i - nx : i, f = z + 1 < nz ? i + nx : i;
			const v3s n((h[l] - h[r]) / ((r - l) * dx), 1, (h[b] - h[f]) / (((f - b) / nx) * dz));
			const auto world = normalMatrix.transformVector(n);
			const scalar length = world.length();
			if (!(length > 0) || !std::isfinite(length))
				throw std::invalid_argument("Invalid height field slope on " + node.name());
			mesh->vertexNormals().push_back(world / length);
		}
	// TriRef borrows the vertex arrays. Finish all three before adding faces.
	auto face = [&](size_t a, size_t b, size_t c) {
		if (determinant < 0) std::swap(b, c);
		const auto area = mesh->addTriangle(a, b, c).computeArea();
		if (!(area > 0) || !std::isfinite(area))
			throw std::invalid_argument("Degenerate height field triangle on " + node.name());
	};
	for (size_t z = 0; z + 1 < nz; ++z)
		for (size_t x = 0; x + 1 < nx; ++x)
		{
			const auto a = z * nx + x, b = a + 1, c = a + nx, d = c + 1;
			// Choose the shorter diagonal on ridges.
			if (std::abs(h[a] - h[d]) <= std::abs(h[b] - h[c]))
			{
				face(a, c, d);
				face(a, d, b);
			}
			else
			{
				face(a, c, b);
				face(b, c, d);
			}
		}
	mesh->close();
	mesh->setHeightLayout(nx,nz);
	mesh->updateBoundingBox();
	return mesh;
}
}
