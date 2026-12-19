#include "PLYImporter.h"
#include <map>

using namespace vxCore;

PLYImporter::PLYImporter(vxTriangleMeshHandle geo) : m_geo(geo) {}

vxTriangleMeshHandle PLYImporter::getGeometry() const { return m_geo; }

void PLYImporter::setGeometry(const vxTriangleMeshHandle &geo) { m_geo = geo; }

bool PLYImporter::processPLYFile(const std::string &fileName, TriangleMesh::Use use)
{
	if (!FileUtils::fileExists(fileName))
	{
		std::cerr << "PLY: File " << fileName << " doesn't exist" << std::endl;
		return false;
	}

	std::ifstream iFile(fileName);
	std::string line;
	auto nextLine = [&]() {
		if (!std::getline(iFile, line)) return false;
		if (!line.empty() && line.back() == '\r') line.pop_back();
		return true;
	};

	m_geo->clear();
	// Not optional lines.
	nextLine();
	if (line != "ply")
	{
		std::cerr << "PLY: File " << fileName << " doesn't contain ply info"
				  << std::endl;
		return false;
	}

	// checking if ASCII
	nextLine();
	if (line != "format ascii 1.0")
	{
		std::cerr << "PLY: File " << fileName << " is not ASCII" << std::endl;
		return false;
	}

	// Comments and object information are optional.
	while (nextLine() &&
		   (line.rfind("comment", 0) == 0 || line.rfind("obj_info", 0) == 0)) {}
	auto vertexAmountTok = StringUtils::tokenizeSpace(line);
	if (vertexAmountTok.size() != 3 || vertexAmountTok[0] != "element" || vertexAmountTok[1] != "vertex")
	{
		std::cerr << "PLY: vertex count is unexpected:: '" << line << "'"
				  << std::endl;
		return false;
	}

	auto numVertex = std::stoul(vertexAmountTok[2]);
	std::cout << "PLY: Num vertex: " << numVertex << std::endl;
	unsigned int nFaces{0u};

	std::map<std::string, size_t> properties;
	bool vertices = true;
	// reading properties.
	do
	{
		if (!nextLine()) return false;

		auto &&lineTokens = StringUtils::tokenizeSpace(line);
		const auto ts = lineTokens.size();

		if (ts > 1)
		{
			if (vertices && lineTokens[0] == "property" && lineTokens[1] != "list")
			{
				// Needs to be three but not in case is a list.
				if (ts != 3)
				{
					std::cerr << "Property description is not correct." << std::endl;
					return false;
				}

				std::cout << "PLY: parameter: " << lineTokens[2] << " of type, "
						  << lineTokens[1] << std::endl;

				properties.emplace(lineTokens[2], properties.size());
			}
		}

		// In this same block there must be
		// another block face of properties
		if (ts == 3 && lineTokens[0] == "element" && lineTokens[1] == "face")
		{
			vertices = false;
			nFaces = std::stoi(lineTokens[2]);
			std::cout << "PLY: num faces: " << nFaces << std::endl;
		}
	} while (line != "end_header");

	m_geo->open();

	std::cout << "Reading vertex data" << std::endl;

	const auto missing = properties.size();
	auto index = [&](const char *name) {
		const auto it = properties.find(name);
		return it == properties.end() ? missing : it->second;
	};
	const auto x = index("x"), y = index("y"), z = index("z");
	const auto nx = index("nx"), ny = index("ny"), nz = index("nz");
	if (x == missing || y == missing || z == missing) return false;
	auto u = index("u"), v = index("v");
	if (u == missing && v == missing) { u = index("s"); v = index("t"); }
	if (u == missing && v == missing) { u = index("texture_u"); v = index("texture_v"); }
	if ((u == missing) != (v == missing))
		throw std::invalid_argument("Incomplete UV pair in " + fileName);
	for (size_t k = 0; k < numVertex; ++k)
	{
		if (!nextLine()) return false;
		auto values = StringUtils::tokenizeSpace(line);
		if (values.size() != missing) return false;
		auto read = [&](size_t i) {
			const scalar value = std::stod(values[i]);
			if (!std::isfinite(value)) throw std::invalid_argument("Invalid vertex in " + fileName);
			return value;
		};
		m_geo->addVertexTransformed({read(x), read(y), read(z)});
		if (nx != missing && ny != missing && nz != missing)
			m_geo->addVertexNormalTransformed({read(nx), read(ny), read(nz)});
		if (u != missing) m_geo->addUV({read(u), read(v)});
	}
	for (unsigned int k = 0; k < nFaces; ++k)
	{
		if (!nextLine()) return false;
		const auto tokens = StringUtils::tokenizeSpace(line);
		if (tokens.empty()) return false;
		const bool quad = tokens[0] == "4";
		if ((!quad && tokens[0] != "3") || tokens.size() != (quad ? 5u : 4u))
			throw std::invalid_argument("Expected triangle or quad indices in " + fileName);
		auto vertex = [&](size_t i) {
			const auto id = std::stoul(tokens[i]);
			if (id >= numVertex) throw std::invalid_argument("Invalid vertex index in " + fileName);
			return id;
		};
		const auto a = vertex(1), b = vertex(2), c = vertex(3);
		m_geo->addTriangle(a, b, c).computeArea();
		if (quad) m_geo->addTriangle(vertex(4), a, c).computeArea();
	}
	if (!m_geo->triangleCount()) return false;

	std::cout << "PLY: file "s << fileName << " :: '"s << m_geo->vertexCount()
			  << "' vertices "s
			  << " :: '"s << m_geo->triangleCount() << "' triangles taken"s
			  << std::endl;

	m_geo->close(use);
	auto bb = m_geo->boundingBox();
	std::cout << "final bb min " << bb->minX() << " " << bb->minY() << " "
			  << bb->minZ() << std::endl;
	std::cout << "final bb max " << bb->maxX() << " " << bb->maxY() << " "
			  << bb->maxZ() << std::endl;

	iFile.close();

	return true;
}
