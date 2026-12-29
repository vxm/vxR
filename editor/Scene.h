#pragma once
#include "Document.h"
#include "Mesh.h"
#include <array>
#include <cmath>
#include <filesystem>

namespace studio {

struct Vec {
    double x=0, y=0, z=0;
    Vec operator+(Vec v) const { return {x+v.x, y+v.y, z+v.z}; }
    Vec operator-(Vec v) const { return {x-v.x, y-v.y, z-v.z}; }
    Vec operator*(double s) const { return {x*s, y*s, z*s}; }
    double dot(Vec v) const { return x*v.x + y*v.y + z*v.z; }
    Vec cross(Vec v) const { return {y*v.z-z*v.y, z*v.x-x*v.z, x*v.y-y*v.x}; }
    double length() const { return std::hypot(x,y,z); }
    Vec unit(Vec fallback) const { const auto n=length(); return n>1e-12 ? *this*(1/n) : fallback; }
};

// vxR rows become OpenGL columns, including translation in slots 12-14.
struct Matrix {
    std::array<double,16> m{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    Vec axis(int i) const { return {m[4*i],m[4*i+1],m[4*i+2]}; }
    void set(int i, Vec v) { m[4*i]=v.x; m[4*i+1]=v.y; m[4*i+2]=v.z; }
    Vec point(Vec v) const { return axis(0)*v.x+axis(1)*v.y+axis(2)*v.z+axis(3); }
    Matrix operator*(const Matrix &) const;
    std::string str() const;
    static Matrix from(const Node &node);
};

struct Camera {
    Vec pivot{}, forward{0,0,1}, up{0,1,0};
    double distance=8, tanX=.6, tanY=.3375;
    Vec eye() const { return pivot-forward*distance; }
    Vec right() const { return forward.cross(up).unit({-1,0,0}); }
    Matrix view() const;
    Matrix projection(double nearZ, double farZ) const;
    Matrix placement() const;
    void orbit(double x, double y);
    static Camera from(const Node &node, const std::filesystem::path &directory);
};

struct Item {
    size_t node;
    std::string key, type;
    Matrix model;
    Vec color{.5,.5,.5};
    double roughness=.6, metal=0;
    std::filesystem::path path;
    bool smooth=false;
    double width=1, depth=1, scale=1;
    Mesh load() const;
};

std::string unquote(const std::string &s);
double number(const Node &, const std::string &key, double fallback=0);
std::vector<Item> items(const Document &, const std::filesystem::path &directory);
bool movable(const Node &node);
// Append a placement and, for a standalone mesh, an invisible prototype if needed.
// The caller selects the returned placement index. Undo removes both in one step.
std::size_t addInstance(Document &doc, std::size_t selected);
void validatePreview(const Document &);
std::vector<std::filesystem::path> sceneAssets(const Document &, const std::filesystem::path &directory);
std::string copyInDirectory(const Document &, const std::filesystem::path &from,
                            const std::filesystem::path &to);
} // namespace studio
