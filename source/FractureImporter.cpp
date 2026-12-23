#include "FractureImporter.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <map>

#include "FileUtils.h"
#include "StringUtils.h"

using namespace vxCore;

bool FractureImporter::readPoints(const std::string &fileName, std::vector<v3s> &points)
{
	points.clear();
	if (!FileUtils::fileExists(fileName))
	{
		std::cerr << "Fracture PLY: File " << fileName << " doesn't exist" << std::endl;
		return false;
	}

	std::ifstream iFile(fileName);
	std::string line;
	auto nextLine = [&]() {
		if (!std::getline(iFile, line))
			return false;
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		return true;
	};

	if (!nextLine() || line != "ply")
	{
		std::cerr << "Fracture PLY: File " << fileName << " doesn't contain ply info" << std::endl;
		return false;
	}
	if (!nextLine() || line != "format ascii 1.0")
	{
		std::cerr << "Fracture PLY: File " << fileName << " is not ASCII" << std::endl;
		return false;
	}

	while (nextLine() && (line.rfind("comment", 0) == 0 || line.rfind("obj_info", 0) == 0))
	{
	}

	auto vertexAmountTok = StringUtils::tokenizeSpace(line);
	if (vertexAmountTok.size() != 3 || vertexAmountTok[0] != "element" ||
		vertexAmountTok[1] != "vertex")
	{
		std::cerr << "Fracture PLY: vertex count is unexpected:: '" << line << "'" << std::endl;
		return false;
	}

	const auto numVertex = std::stoul(vertexAmountTok[2]);
	std::map<std::string, size_t> properties;
	bool vertices = true;
	do
	{
		if (!nextLine())
			return false;
		auto &&lineTokens = StringUtils::tokenizeSpace(line);
		const auto ts = lineTokens.size();
		if (ts > 1 && vertices && lineTokens[0] == "property" && lineTokens[1] != "list")
		{
			if (ts != 3)
			{
				std::cerr << "Fracture PLY: property description is not correct." << std::endl;
				return false;
			}
			properties.emplace(lineTokens[2], properties.size());
		}
		if (ts == 3 && lineTokens[0] == "element" && lineTokens[1] == "face")
			vertices = false;
	} while (line != "end_header");

	const auto missing = properties.size();
	auto index = [&](const char *name) {
		const auto it = properties.find(name);
		return it == properties.end() ? missing : it->second;
	};
	const auto x = index("x"), y = index("y"), z = index("z");
	if (x == missing || y == missing || z == missing)
		return false;

	points.reserve(numVertex);
	for (size_t k = 0; k < numVertex; ++k)
	{
		if (!nextLine())
			return false;
		auto values = StringUtils::tokenizeSpace(line);
		if (values.size() != missing)
			return false;
		const scalar px = std::stod(values[x]);
		const scalar py = std::stod(values[y]);
		const scalar pz = std::stod(values[z]);
		if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz))
			return false;
		points.push_back({px, py, pz});
	}

	std::cout << "Fracture PLY: " << points.size() << " vertices from " << fileName << std::endl;
	return !points.empty();
}
