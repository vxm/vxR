#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace studio {

// Local space preview buffers. Scene coordinates remain double precision.
struct Vertex {
    float x, y, z, nx, ny, nz;
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

Mesh loadPLY(const std::filesystem::path &path, bool smooth);
Mesh loadHeight(const std::filesystem::path &path, double width, double depth, double scale);
Mesh sphereMesh();
Mesh cylinderMesh();
Mesh boxMesh();
Mesh planeMesh();

} // namespace studio
