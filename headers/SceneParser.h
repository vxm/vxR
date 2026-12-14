#ifndef VXSCENEPARSER_H
#define VXSCENEPARSER_H

#include <functional>

#include "FileUtils.h"
#include "Matrix44.h"
#include "Node.h"
#include "Status.h"
#include "StringUtils.h"
#include "Value.h"

using namespace std::string_literals;

const std::string attributeNameEqSp = "((?:[a-z][A-z0-9]*))(\\s+)(=)(\\s+)"s;
// rule descriptions
const std::string floatReg{"([+-]?\\d*\\.\\d+)(?![-+0-9\\.])"s};
const std::string spaceReg{"(\\s+)"s};
const std::string intReg{"(\\d+)"s};

// simple
const std::regex var_string{attributeNameEqSp + "(\".*?\")"s};
const std::regex var_int{attributeNameEqSp + "(\\d+)"s};
const std::regex var_float{attributeNameEqSp + floatReg};
const std::regex var_brakets{attributeNameEqSp + "(\\[.*?\\])"s};

// complex numbers
const std::regex var_float_float{attributeNameEqSp + floatReg + spaceReg +
								 floatReg};

const std::regex var_float_float_float{attributeNameEqSp + floatReg + spaceReg +
									   floatReg + spaceReg + floatReg};

const std::regex var_int_int{attributeNameEqSp + intReg + spaceReg + intReg};

const std::regex var_int_int_int{attributeNameEqSp + intReg + spaceReg +
								 intReg + spaceReg + intReg};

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
	///
	/// \brief getNodeByName
	/// \param name
	/// \return
	/// gets a node of any type with that name
	vxNodeHandle getNodeByName(const std::string &name);
};

} // namespace vxCore
#endif // VXSCENEPARSER_H
