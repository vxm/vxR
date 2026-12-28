#ifndef VXSCENEPARSER_H
#define VXSCENEPARSER_H

#include <functional>
#include <set>

#include "FileUtils.h"
#include "Matrix44.h"
#include "Node.h"
#include "Status.h"
#include "StringUtils.h"
#include "Value.h"

using namespace std::string_literals;

const std::string attributeNameEqSp = "((?:[a-z][A-z0-9]*))(\\s+)(=)(\\s+)"s;
// One numeric grammar for scalars and vectors, including scientific notation.
const std::string numberReg{R"(([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?))"};
const std::string spaceReg{"(\\s+)"s};
const std::regex var_string{attributeNameEqSp + "(\".*?\")"s};
const std::regex var_number{attributeNameEqSp + numberReg};
const std::regex var_brakets{attributeNameEqSp + "(\\[.*?\\])"s};
const std::regex var_vector2{attributeNameEqSp + numberReg + spaceReg + numberReg};
const std::regex var_vector3{attributeNameEqSp + numberReg + spaceReg + numberReg +
							 spaceReg + numberReg};

namespace vxCore
{

using Attribute = std::pair<std::string, Value>;
using VS = Status::code;

///
/// Reads an ASCII .vx file into named nodes. Inactive nodes are dropped.
/// FileUtils::path is the directory of the file, and later relative paths
/// are resolved against it.
///
class SceneParser
{
	std::string m_fileName;
	nodeMap m_nodes;

public:
	SceneParser(const std::string &fileName);

	decltype(auto) getLine(std::ifstream &f, std::string &line) const;

	///
	/// \brief parseAttribute
	/// \param txt
	/// \return
	/// One "name = value" line. The value may be a string, number, vector, or matrix.
	std::pair<std::string, Value> parseAttribute(const std::string &txt);

	///
	/// \brief parseNodeBody
	/// \param inFile
	/// \param node
	/// \return
	/// Reads attributes until the closing brace and stores them on node.
	Status parseNodeBody(std::ifstream &inFile, const vxNodeHandle &node);

	///
	/// \brief procesScene
	/// \return
	/// Parses the whole file. The scene header must be "#vxR scene" and
	/// "#format ascii 1.0".
	VS procesScene();

	void printDatabaseInfo();

	///
	/// \brief clear
	/// Drops every parsed node.
	void clear();

	///
	/// \brief getNodesByType
	/// \param type
	/// \return
	/// Active nodes whose type matches, in file order.
	std::vector<vxNodeHandle> getNodesByType(const std::string &type);

	/// Input filenames mentioned by active nodes, as written in the scene.
	/// A mesh may occur in hundreds of nodes. Visit its contents only once.
	std::set<std::string> assetPaths() const
	{
		std::set<std::string> paths;
		for (const auto &entry : m_nodes)
			for (const auto &[key, value] : entry.second->attributes())
				if (value.valueType == ValueType::kString &&
					(key == "filePath" || key == "imagePath" || key == "albedoMap" ||
					 key == "roughnessMap" || key == "densityFile" || key == "lensFile"))
					paths.insert(value.asString());
		return paths;
	}

	///
	/// \brief getNodeByName
	/// \param name
	/// \return
	/// gets a node of any type with that name
	vxNodeHandle getNodeByName(const std::string &name);
};

} // namespace vxCore
#endif // VXSCENEPARSER_H
