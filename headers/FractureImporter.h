#ifndef VXFRACTUREIMPORTER_H
#define VXFRACTUREIMPORTER_H

#include <string>
#include <vector>

#include "Vector.h"

namespace vxCore
{

///
/// Reads a mesh or point cloud and keeps only the vertices.
/// Faces are ignored: laser microfractures are a point set, not a surface.
/// ASCII PLY with x y z is the supported file.
///
class FractureImporter
{
public:
	///
	/// \brief readPoints
	/// Loads every vertex from an ASCII PLY. Returns false when the file
	/// cannot be read or has no finite xyz vertices.
	///
	static bool readPoints(const std::string &fileName, std::vector<v3s> &points);
};

} // namespace vxCore

#endif
