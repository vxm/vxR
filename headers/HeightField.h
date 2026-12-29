#ifndef VXHEIGHTFIELD_H
#define VXHEIGHTFIELD_H

#include "TriangleMesh.h"

namespace vxCore
{
class Node;

// Tessellate once at scene load. All ray types use the ordinary mesh backend.
vxTriangleMeshHandle buildHeightField(Node &node);
}

#endif
