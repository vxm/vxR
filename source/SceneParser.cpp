#include "SceneParser.h"

#include <cmath>
#include <limits>
#include <stdexcept>

using namespace vxCore;

#define COUT_PARSING 0

SceneParser::SceneParser(const std::string &fileName) : m_fileName(fileName) {}

decltype(auto) SceneParser::getLine(std::ifstream &f, std::string &line) const
{
	decltype(auto) ln = std::getline(f, line);

	if (f.fail() || (ln && line[0] == '/' && line[1] == '/'))
	{
		line.clear();
	}
	else
	{
		if (!line.empty() && *line.rbegin() == '\r')
		{
			line.erase(line.length() - 1, 1);
		}
	}
	return ln;
}

Attribute SceneParser::parseAttribute(const std::string &txt)
{
#if COUT_PARSING
	std::cout << "\t\tParsing attribute: " << txt << std::endl;
#endif
	std::smatch base_match;

	Attribute ret;
	if (std::regex_match(txt, base_match, var_string))
	{
		ret.first = base_match[1].str();
		auto strLiteral = base_match[5].str();
		auto convert = strLiteral.substr(1, strLiteral.size() - 2);
		ret.second = Value(convert);
#if COUT_PARSING
		std::cout << " string (" << ret.first << ")="
				  << "(" << ret.second.asString() << ")" << std::endl;
#endif
	}
	else if (std::regex_match(txt, base_match, var_number))
	{
		ret.first = base_match[1].str();
		const auto number = base_match[5].str();
		const scalar value = std::stod(number);
		// Keep integer tokens for count fields. Never round light or material
		// parameters through a single-precision intermediate.
		if (number.find_first_of(".eE") == std::string::npos &&
			value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max())
			ret.second.setInt(static_cast<int>(value));
		else
			ret.second.setScalar(value);
	}
	else if (std::regex_match(txt, base_match, var_vector2))
	{
		ret.first = base_match[1].str();
		ret.second.setVector2d(v2s(std::stod(base_match[5]), std::stod(base_match[7])));
	}
	else if (std::regex_match(txt, base_match, var_vector3))
	{
		ret.first = base_match[1].str();
		ret.second.setVector3d(v3s(std::stod(base_match[5]), std::stod(base_match[7]),
								  std::stod(base_match[9])));
	}
	else if (std::regex_match(txt, base_match, var_brakets))
	{
		ret.first = base_match[1].str();

		scalar m[16];
		auto matValues =
			base_match[5].str().substr(1, base_match[5].str().size() - 2);
		std::stringstream strValue(matValues);
		for (auto &v : m)
		{
			if (!(strValue >> v) || !std::isfinite(v))
				throw std::invalid_argument(ret.first + " needs 16 finite matrix entries");
		}
		if (!(strValue >> std::ws).eof())
			throw std::invalid_argument(ret.first + " has extra matrix entries");

		ret.second.setMatrix44(Matrix44(m));

#if COUT_PARSING
		std::cout << " matrix (" << ret.first << ")=";
		for (unsigned int i = 0; i < 4; i++)
			for (unsigned int j = 0; j < 4; j++)
			{
				std::cout << "[" << (ret.second.asMatrix44()->operator()(i, j)) << "]";
			}
		std::cout << ")" << std::endl;
#endif
	}

	// Do not silently drop malformed optional fields that control whether
	// the scene has any light or what is carved out of a solid grid.
	if (ret.first.empty())
	{
		const auto field = txt.substr(0, txt.find_first_of(" \t="));
		if (field == "emission" || field == "emissionOpticalDepth" || field == "emissionFacing" ||
			field == "emissionMeanFreePath" || field == "interiorEmission" || field == "emissionLayer" ||
			field == "emissionCurvatureScale" || field == "meshLightSamples" || field == "subsurfaceBed" ||
			field == "subsurfaceSandReturn" || field == "sandSurfaceTransport" ||
			field == "subsurfaceOptics" || field == "sandOptics" || field == "sandStain" ||
			field == "sandStainMap" || field == "sandStainOrigin" || field == "sandStainSize" ||
			field == "sandGrainRadius" || field == "sandScatterDistance" ||
			field == "lensModel" || field == "spectralTransport" || field == "lensGhosts" ||
			field == "terrain" || field == "ambientC" || field == "surfaceC" ||
			field == "pressurePa" || field == "scaleHeight" || field == "edgeFade" ||
			field == "splitPower" || field == "splitOffsetMM" || field == "splitRotation" ||
			field == "blockVariation" || field == "circleStrength" || field == "circlePattern" ||
			field == "interiorPalette" || field == "roll")
			throw std::invalid_argument("Malformed scene attribute: " + field);
	}
	return ret;
}

Status SceneParser::parseNodeBody(std::ifstream &inFile,
								  const vxNodeHandle &node)
{
	Status status;
	std::string line;
	bool found{false};
	// Not optional lines.
	do
	{
		if (!getLine(inFile, line))
			throw std::invalid_argument("Unterminated scene node " + node->name());

		// continue till body is open.
		if (line == "{")
		{
			continue;
		}

		// Check the body is not finished
		if (line == "}")
		{
			found = true;
		}
		else
		{
			const auto ind = line.find_first_not_of(" \t");
			if (ind == std::string::npos)
			{
				continue;
			}

			// then we are reading an attribute
			line.erase(line.find_last_not_of(" \t") + 1);
			const auto &&attr = parseAttribute(line.substr(ind));
			if (!attr.first.empty())
			{
				node->addAttribute(attr);
			}
		}
	} while (!found);

	return status;
}

VS SceneParser::procesScene()
{
	if (!FileUtils::fileExists(m_fileName))
	{
		std::cerr << "Scene file " << m_fileName << " doesn't exist" << std::endl;
		return VS::kError;
	}

	std::ifstream iFile(m_fileName);
	std::string line;

	// Not optional lines.
	getLine(iFile, line);
	std::cout << "line: '" << line << "'" << std::endl;

	// checking this contains a vx scene description
	if (line != "#vxR scene")
	{
		std::cerr << "scene parse: '" << m_fileName
				  << "' doesn't contain vxR scene information." << std::endl;
		return VS::kError;
	}

	// checking if ASCII
	getLine(iFile, line);
	std::cout << "line: '" << line << "'" << std::endl;
	if (line != "#format ascii 1.0"s)
	{
		std::cerr << "scene parse: File " << m_fileName << " is not ASCII"
				  << std::endl;
		return VS::kError;
	}

	// capturing nodes.
	while (getLine(iFile, line))
	{
		if (line == "node")
		{
			auto newNode = std::make_shared<Node>();
			parseNodeBody(iFile, newNode);
			const auto nodeName{newNode->name()};

			if (m_nodes.find(nodeName) != m_nodes.end())
			{
				std::cerr << "Node '" << nodeName
						  << "' not added. There is already a node"
						  << " with that name in scene" << std::endl;
			}
			else if (newNode->active())
			{
				m_nodes[nodeName] = newNode;
			}
		}
	}

	iFile.close();

	std::cout << "scene parse: " << m_fileName << " finished:: '"
			  << m_nodes.size() << "' nodes taken" << std::endl;
	return VS::kSuccess;
}

void SceneParser::printDatabaseInfo()
{
	for (const auto &node : m_nodes)
	{
		std::cout << (*node.second) << std::endl;
	}
}

void SceneParser::clear() { m_nodes.clear(); }

std::vector<vxNodeHandle> SceneParser::getNodesByType(const std::string &type)
{
	std::vector<vxNodeHandle> ret;
	for (const auto &nodePair : m_nodes)
	{
		const auto &node = nodePair.second;
		if (node->type() == type)
		{
			ret.emplace_back(nodePair.second);
		}
	}

	return ret;
}

vxNodeHandle SceneParser::getNodeByName(const std::string &name)
{
	vxNodeHandle ret;

	auto found = m_nodes.find(name);

	if (found != m_nodes.end())
	{
		ret = found->second;
	}

	return ret;
}
