#include "Mesh.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace studio {
namespace {

using Index = std::uint32_t;

// The preview expands flat triangles into independent vertices. Bound both
// the source arrays and expanded buffers, even for corrupted mesh headers.
constexpr Index maxPoints = 4'000'000;
constexpr Index maxTriangles = 4'000'000;
constexpr double tau = 6.28318530717958647693;

struct Vec {
    double x, y, z;
    Vec operator-(Vec b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec cross(Vec b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
};

Vertex vertex(Vec p, Vec n) {
    const double len = std::hypot(n.x, n.y, n.z);
    if (!std::isfinite(len) || !(std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)})
                                <= std::numeric_limits<float>::max()))
        throw std::runtime_error("Point exceeds the preview coordinate range");
    if (len == 0) return {float(p.x), float(p.y), float(p.z), 0, 1, 0};
    return {float(p.x), float(p.y), float(p.z), float(n.x/len), float(n.y/len), float(n.z/len)};
}

void quad(Mesh &m, Index a, Index b, Index c, Index d) {
    m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
}

// Cap individual lines and avoid allocating streams for millions of rows.
struct PlyReader {
    std::ifstream file;
    char line[4096];

    explicit PlyReader(const std::filesystem::path &path) : file(path, std::ios::binary) {
        if (!file) throw std::runtime_error("Cannot open " + path.string());
    }
    const char *next() {
        if (!file.getline(line, sizeof line)) throw std::runtime_error("Invalid or truncated PLY row");
        return line;
    }
    static const char *skip(const char *s) {
        while (*s == ' ' || *s == '\t' || *s == '\r') ++s;
        return s;
    }
    static double number(const char *&s) {
        char *end;
        const double value = std::strtod(s, &end);
        if (end == s || !std::isfinite(value) || (*end && skip(end) == end))
            throw std::runtime_error("Invalid PLY vertex");
        s = end;
        return value;
    }
    Index index(const char *&s) const {
        s = skip(s);
        Index i;
        const auto result = std::from_chars(s, line + file.gcount(), i);
        if (result.ec != std::errc{} || (*result.ptr && skip(result.ptr) == result.ptr))
            throw std::runtime_error("Invalid PLY face");
        s = result.ptr;
        return i;
    }
};

Mesh readPLY(const std::filesystem::path &path, bool smooth, PLYBounds *bounds,
             const TriangleSink *sink=nullptr) {
    PlyReader in(path);
    const auto header = [&]() {
        std::string s(in.next());
        if (!s.empty() && s.back() == '\r') s.pop_back();
        return s;
    };
    if (header() != "ply" || header() != "format ascii 1.0")
        throw std::runtime_error("Expected an ASCII PLY file");

    Index count = 0, faces = 0;
    std::vector<std::string> props;
    std::array<double, 64> values;
    for (;;) {
        const auto line = header();
        if (line == "end_header") break;
        std::istringstream row(line);
        std::string token, kind, name;
        row >> token >> kind;
        if (token == "element") {
            if (kind == "vertex" && !count && row >> count && count && count <= maxPoints) continue;
            if (kind == "face" && count && !faces && row >> faces && faces && faces <= maxTriangles) continue;
            throw std::runtime_error("Unsupported PLY element or preview limit exceeded");
        }
        if (token == "property" && !faces) {
            if (!count || !(row >> name) || kind == "list" || props.size() == values.size())
                throw std::runtime_error("Invalid PLY vertex properties");
            props.push_back(name);
        }
    }
    const auto field = [&](const char *name) {
        return std::size_t(std::find(props.begin(), props.end(), name) - props.begin());
    };
    auto x = field("x"), y = field("y"), z = field("z");
    auto nx = field("nx"), ny = field("ny"), nz = field("nz");
    if (!count || !faces || std::max({x, y, z}) >= props.size())
        throw std::runtime_error("Expected PLY positions and faces");
    const auto bytes = std::filesystem::file_size(path);
    if (bytes < 6ULL*count + 8ULL*faces)
        throw std::runtime_error("Truncated PLY data");
    if (bounds) {
        auto u = field("u"), v = field("v");
        if (std::min(u, v) == props.size()) { u = field("s"); v = field("t"); }
        if (std::min(u, v) == props.size()) { u = field("texture_u"); v = field("texture_v"); }
        if ((u == props.size()) != (v == props.size())) throw std::runtime_error("Incomplete PLY UV pair");
        bounds->hasUV = u < props.size();
    }
    const bool authored = !bounds && !sink && std::max({nx, ny, nz}) < props.size();
    const bool flat = !smooth && !authored;
    std::vector<Vec> points(count), normals(flat ? 0 : count);
    for (Index i = 0; i < count; ++i) {
        const char *row = in.next();
        for (std::size_t p = 0; p < props.size(); ++p) values[p] = in.number(row);
        if (*in.skip(row)) throw std::runtime_error("Unexpected PLY vertex data");
        points[i] = {values[x], values[y], values[z]};
        if (authored) normals[i] = {values[nx], values[ny], values[nz]};
    }

    Mesh mesh;
    std::vector<bool> used;
    if (bounds) used.resize(count);
    else if (!sink) {
        mesh.vertices.reserve(flat ? 3*faces : count);
        mesh.indices.reserve(3*faces);
    }
    Index triangles = 0;
    bool hasArea = false;
    auto triangle = [&](Index a, Index b, Index c) {
        if (a >= count || b >= count || c >= count || ++triangles > maxTriangles)
            throw std::runtime_error("PLY index or triangle count out of range");
        if (sink) {
            auto point=[](Vec v) { return SurfacePoint{v.x,v.y,v.z}; };
            (*sink)(point(points[a]),point(points[b]),point(points[c]));
            return;
        }
        const Vec normal = (points[b]-points[a]).cross(points[c]-points[a]);
        if (bounds) {
            used[a] = used[b] = used[c] = true;
            hasArea = hasArea || std::hypot(normal.x, normal.y, normal.z) > 0;
            return;
        }
        for (auto i : {a, b, c}) {
            if (flat) {
                mesh.indices.push_back(Index(mesh.vertices.size()));
                mesh.vertices.push_back(vertex(points[i], normal));
            } else {
                if (!authored) normals[i] = normals[i] + normal;
                mesh.indices.push_back(i);
            }
        }
    };
    for (Index i = 0; i < faces; ++i) {
        const char *row = in.next();
        const auto n = in.index(row);
        if (n != 3 && n != 4) throw std::runtime_error("Expected a triangle or quad in PLY");
        const auto a = in.index(row), b = in.index(row), c = in.index(row);
        triangle(a, b, c);
        if (n == 4) triangle(in.index(row), a, c);
        if (*in.skip(row)) throw std::runtime_error("Unexpected PLY face data");
    }
    if (bounds) {
        if (!hasArea) throw std::runtime_error("Mesh has no nondegenerate faces");
        bounds->minimum.fill(std::numeric_limits<double>::max());
        bounds->maximum.fill(std::numeric_limits<double>::lowest());
        for (Index i = 0; i < count; ++i) if (used[i]) {
            const double p[] = {points[i].x, points[i].y, points[i].z};
            for (int j = 0; j < 3; ++j) {
                bounds->minimum[j] = std::min(bounds->minimum[j], p[j]);
                bounds->maximum[j] = std::max(bounds->maximum[j], p[j]);
            }
        }
        for (int j = 0; j < 3; ++j)
            bounds->center[j] = .5*bounds->minimum[j] + .5*bounds->maximum[j];
        const Vec center{bounds->center[0], bounds->center[1], bounds->center[2]};
        for (Index i = 0; i < count; ++i) if (used[i]) {
            const auto d = points[i] - center;
            bounds->radius = std::max(bounds->radius, std::hypot(d.x, d.y, d.z));
        }
        if (!(bounds->radius > 0) || !std::isfinite(bounds->radius))
            throw std::runtime_error("Invalid mesh extent");
    } else if (!flat)
        for (Index i = 0; i < count; ++i) mesh.vertices.push_back(vertex(points[i], normals[i]));
    return mesh;
}

} // namespace

Mesh loadPLY(const std::filesystem::path &path, bool smooth) {
    return readPLY(path, smooth, nullptr);
}

PLYBounds loadPLYBounds(const std::filesystem::path &path) {
    PLYBounds bounds;
    readPLY(path, false, &bounds);
    return bounds;
}

void visitPLY(const std::filesystem::path &path, const TriangleSink &sink) {
    readPLY(path,false,nullptr,&sink);
}

static Mesh readHeight(const std::filesystem::path &path, double width, double depth, double scale,
                       const TriangleSink *sink) {
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
    std::ifstream file(path, std::ios::binary);
    char line[80];
    if (!file.getline(line, sizeof line)) throw std::runtime_error("Cannot read " + path.string());
    std::istringstream header(line);
    Index nx, nz;
    std::string magic, extra;
    if (!(header >> magic >> nx >> nz) || magic != "VXH1" || header >> extra ||
        nx < 2 || nz < 2 || nx > maxPoints/nz || !(width > 0 && depth > 0) ||
        !std::isfinite(width) || !std::isfinite(depth) || !std::isfinite(scale))
        throw std::runtime_error("Invalid VXH1 dimensions or preview limit exceeded");
    const auto bytes = nx*nz*sizeof(double);
    if (std::filesystem::file_size(path) != std::uintmax_t(file.tellg()) + bytes)
        throw std::runtime_error("Incorrect VXH1 payload size");
    std::vector<double> h(nx*nz);
    if (!file.read(reinterpret_cast<char *>(h.data()), bytes))
        throw std::runtime_error("Truncated VXH1 payload");
    const std::uint16_t one = 1;
    for (auto &v : h) {
        if (!*reinterpret_cast<const unsigned char *>(&one)) {
            auto *p = reinterpret_cast<unsigned char *>(&v);
            std::reverse(p, p+sizeof(v));
        }
        v *= scale;
        if (!std::isfinite(v)) throw std::runtime_error("Invalid VXH1 height");
    }

    Mesh mesh;
    if (!sink) {
        mesh.vertices.reserve(h.size());
        mesh.indices.reserve(6*(nx-1)*(nz-1));
    }
    auto point=[&](Index i) {
        return SurfacePoint{(double(i%nx)/(nx-1)-.5)*width, h[i], (double(i/nx)/(nz-1)-.5)*depth};
    };
    auto cell=[&](Index a,Index b,Index c,Index d) {
        if (!sink) { quad(mesh,a,b,c,d); return; }
        const auto first=point(a), third=point(c);
        (*sink)(first,point(b),third);
        (*sink)(first,third,point(d));
    };
    const double dx = width/(nx-1), dz = depth/(nz-1);
    for (Index z = 0; z < nz; ++z) {
        for (Index x = 0; x < nx; ++x) {
            const Index a = z*nx+x, b = a+1, c = a+nx, d = c+1;
            if (!sink) {
                const Index l = x ? a-1 : a, r = x+1 < nx ? b : a;
                const Index back = z ? a-nx : a, front = z+1 < nz ? c : a;
                // Match vxR's central differences and shorter diagonal exactly.
                const Vec n{(h[l]-h[r])/((r-l)*dx), 1, (h[back]-h[front])/(((front-back)/nx)*dz)};
                const auto p=point(a);
                mesh.vertices.push_back(vertex({p[0],p[1],p[2]},n));
            }
            if (x+1 < nx && z+1 < nz) {
                if (std::abs(h[a]-h[d]) <= std::abs(h[b]-h[c])) cell(a, c, d, b);
                else cell(b, a, c, d);
            }
        }
    }
    return mesh;
}

Mesh loadHeight(const std::filesystem::path &path, double width, double depth, double scale) {
    return readHeight(path,width,depth,scale,nullptr);
}

void visitHeight(const std::filesystem::path &path, double width, double depth, double scale,
                 const TriangleSink &sink) {
    readHeight(path,width,depth,scale,&sink);
}

Mesh sphereMesh() {
    Mesh mesh;
    constexpr Index segments = 48, rings = 24;
    mesh.vertices.push_back({0,-1,0, 0,-1,0});
    for (Index i = 1; i < rings; ++i) {
        const double latitude = tau*(double(i)/rings-.5)/2;
        for (Index j = 0; j < segments; ++j) {
            const double angle = tau*j/segments;
            const Vec p{std::cos(latitude)*std::cos(angle), std::sin(latitude),
                        std::cos(latitude)*std::sin(angle)};
            mesh.vertices.push_back(vertex(p, p));
        }
    }
    const Index top = Index(mesh.vertices.size());
    mesh.vertices.push_back({0,1,0, 0,1,0});
    for (Index j = 0; j < segments; ++j) {
        const Index a = j+1, b = (j+1)%segments+1;
        mesh.indices.insert(mesh.indices.end(), {0, a, b});
        const Index last = (rings-2)*segments;
        for (Index k = 0; k < last; k += segments)
            quad(mesh, a+k, a+k+segments, b+k+segments, b+k);
        mesh.indices.insert(mesh.indices.end(), {top, b+last, a+last});
    }
    return mesh;
}

Mesh cylinderMesh() {
    Mesh mesh;
    constexpr Index segments = 48;
    mesh.vertices = {{0,-.5,0, 0,-1,0}, {0,.5,0, 0,1,0}};
    for (Index j = 0; j < segments; ++j) {
        const double angle = tau*j/segments;
        const Vec radial{std::cos(angle), 0, std::sin(angle)};
        for (double sign : {-1., 1.}) {
            const Vec p{radial.x, sign*.5, radial.z};
            mesh.vertices.push_back(vertex(p, radial));
            mesh.vertices.push_back(vertex(p, {0, sign, 0}));
        }
        const Index a = 2+4*j, b = 2+4*((j+1)%segments);
        quad(mesh, a, a+2, b+2, b);
        mesh.indices.insert(mesh.indices.end(), {0, a+1, b+1, 1, b+3, a+3});
    }
    return mesh;
}

Mesh planeMesh() {
    Mesh mesh;
    mesh.vertices = {{-.5,0,-.5, 0,1,0}, {-.5,0,.5, 0,1,0},
                     {.5,0,.5, 0,1,0}, {.5,0,-.5, 0,1,0}};
    quad(mesh, 0, 1, 2, 3);
    return mesh;
}

Mesh boxMesh() {
    Mesh mesh;
    const Vec p[] = {{-.5,-.5,-.5}, {.5,-.5,-.5}, {.5,.5,-.5}, {-.5,.5,-.5},
                     {-.5,-.5,.5}, {.5,-.5,.5}, {.5,.5,.5}, {-.5,.5,.5}};
    const Index faces[][4] = {{3,2,1,0}, {4,5,6,7}, {0,1,5,4}, {7,6,2,3}, {0,4,7,3}, {1,2,6,5}};
    for (const auto &f : faces) {
        const Index start = Index(mesh.vertices.size());
        const auto n = (p[f[1]]-p[f[0]]).cross(p[f[2]]-p[f[0]]);
        for (auto i : f) mesh.vertices.push_back(vertex(p[i], n));
        quad(mesh, start, start+1, start+2, start+3);
    }
    return mesh;
}

} // namespace studio
