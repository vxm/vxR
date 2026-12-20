#ifndef VXNODE_H
#define VXNODE_H

#include "Color.h"
#include "Value.h"
#include "Vector.h"
#include <map>
#include <vector>

namespace vxCore
{

static unsigned long nNodes{0};

using namespace std::string_literals;
// Attribute should have default values.
using Attribute = std::pair<std::string, Value>;

///
/// One block of a .vx file. Attributes keep the parser's typed values.
/// bind() hangs the runtime object (a mesh, a shader, a light) on the node
/// so later lookups can find it by name.
///
class Node
{

	bool m_active{true};
	std::string m_name;
	std::string m_type;
	Matrix44 transform{Matrix44::identity44};

	std::vector<Attribute> m_attributes;
	int id{0};
	std::shared_ptr<void> m_sharedObj;

public:
	void bind(std::shared_ptr<void> node) { m_sharedObj = node; }

	std::shared_ptr<void> node() const { return m_sharedObj; }

	Node();
	~Node() { nNodes--; }

	Node(Node &&other)
		: m_name{std::move(other.m_name)}, m_type{std::move(other.m_type)},
		  m_attributes{std::move(other.m_attributes)}
	{
		id = nNodes++;
	}

	Node(const Node &other)
		: m_name{other.m_name}, m_type{other.m_type}, m_attributes{
														  other.m_attributes}
	{
		id = nNodes++;
	}

	Node(const Node &&other)
		: m_name{std::move(other.m_name)}, m_type{std::move(other.m_type)},
		  m_attributes{std::move(other.m_attributes)}
	{
		id = nNodes++;
	}

	// Adds the attribute identifying it first.
	void addAttribute(const Attribute &attr);
	const Value *attribute(const std::string &name) const
	{
		for (const auto &entry : m_attributes)
			if (entry.first == name) return &entry.second;
		return nullptr;
	}

	friend std::ostream &operator<<(std::ostream &os, const Node &v)
	{
		os << "Node ::" << v.id << ":: " << v.m_name << std::endl
		   << "Type: " << v.m_type << std::endl;

		for (const auto nodeAttr : v.m_attributes)
		{
			os << "\t" << nodeAttr.first << std::endl;
		}

		return os;
	}

	///
	/// \brief getColor
	/// \param attrName
	/// \return
	/// The attribute as a color with each channel divided by 256, so a
	/// scene value of 255 is just under 1. Missing attributes return black
	/// and print an error.
	Color getColor(const std::string &attrName);
	///
	/// \brief getScalar
	/// \param attrName
	/// \return
	///
	scalar getScalar(const std::string &attrName);
	///
	/// \brief getVector3d
	/// \param attrName
	/// \return
	///
	v3s getVector3d(const std::string &attrName);
	///
	/// \brief getVector2d
	/// \param attrName
	/// \return
	///
	v2s getVector2d(const std::string &attrName);
	///
	/// \brief getInt
	/// \param attrName
	/// \return
	///
	int getInt(const std::string &attrName);
	///
	/// \brief getString
	/// \param attrName
	/// \return
	/// The string with its quotes already removed. Missing attributes return empty.
	std::string getString(const std::string &attrName);
	///
	/// \brief getBool
	/// \param attrName
	/// \return
	///
	bool getBool(const std::string attrName);
	///
	/// \brief getMatrix
	/// \param attrName
	/// \return
	///
	Matrix44 getMatrix(const std::string attrName);

	std::string name() const;
	void setName(const std::string &name);
	std::string type() const;
	void setType(const std::string &type);
	std::vector<Attribute> attributes() const;
	void setAttributes(const std::vector<Attribute> &attributes);
	bool active() const;
	void setActive(bool active);
};

using vxNodeHandle = std::shared_ptr<Node>;

using nodeMap = std::map<std::string, vxNodeHandle>;
} // namespace vxCore
#endif // VXNODE_H
