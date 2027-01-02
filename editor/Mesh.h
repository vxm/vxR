#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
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
// Bounds of vertices used by faces, measured before OpenGL float conversion.
struct PLYBounds {
    std::array<double, 3> minimum{}, maximum{}, center{};
    double radius = 0; // Greatest vertex distance from the bounds center.
    bool hasUV = false;
};
PLYBounds loadPLYBounds(const std::filesystem::path &path);
Mesh loadHeight(const std::filesystem::path &path, double width, double depth, double scale);
// Reuse the preview's validated source readers for one-off precision queries.
// Triangles are emitted before float conversion with no extra GL buffers.
using SurfacePoint = std::array<double,3>;
using TriangleSink = std::function<void(SurfacePoint,SurfacePoint,SurfacePoint)>;
void visitPLY(const std::filesystem::path &path, const TriangleSink &sink);
void visitHeight(const std::filesystem::path &path, double width, double depth, double scale,
                 const TriangleSink &sink);
Mesh sphereMesh();
Mesh cylinderMesh();
Mesh boxMesh();
Mesh planeMesh();

} // namespace studio
