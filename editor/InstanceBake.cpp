#include "InstanceBake.h"
#include "NodeGraph.h"

#include <cmath>
#include <stdexcept>
#include <unordered_set>

namespace studio {
namespace {

bool finite(Vec v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void validate(const InstanceSnapshot &s, double radius) {
    if (s.instances.empty() || s.instances.size() > maxBakeCount)
        throw std::invalid_argument("Bake between 1 and 4096 placements at a time.");
    if (s.tick < 0 || s.tick > maxSimulationTick || !(radius >= 1e-6 && radius <= 1e4) ||
        s.prototype.empty() || s.prototype.size() > 1024 ||
        s.prototype.find_first_of("\"\r\n\0", 0, 4) != std::string::npos)
        throw std::invalid_argument("Invalid simulation tick, radius or prototype.");
    std::unordered_set<std::uint64_t> ids;
    for (const auto &p : s.instances) {
        if (!p.id || !ids.insert(p.id).second || !finite(p.position) || !finite(p.velocity) ||
            p.position.y < radius || (p.grounded && (p.position.y != radius || p.velocity.y != 0)))
            throw std::invalid_argument("Invalid particle identity, motion or ground contact.");
        for (double coordinate : {p.position.x, p.position.y, p.position.z})
            if (coordinate + radius == coordinate)
                throw std::invalid_argument("Particle too small to represent at this position.");
    }
}

PLYBounds prototypeBounds(const Document &doc, std::size_t index, const std::filesystem::path &directory) {
    const NodeGraph graph(doc);
    if (index == doc.nodes().size() || graph.outputKey(index) != "source")
        throw std::invalid_argument("Choose a unique, active, non-emitting mesh prototype at the identity transform.");
    const auto &node = doc.nodes()[index];
    bool mapped = false;
    for (auto socket : graph.inputs[index]) {
        const auto &link = graph.links[socket];
        if (link.key != "shader") continue;
        if (!link.issue.empty()) throw std::invalid_argument("Repair the prototype shader before baking.");
        if (link.provider) {
            const auto &shader = doc.nodes()[*link.provider];
            mapped = !shader.get("albedoMap").empty() || !shader.get("roughnessMap").empty();
        }
    }
    const auto path = (directory / unquote(node.get("filePath"))).lexically_normal();
    const auto bounds = loadPLYBounds(path);
    if (mapped && !bounds.hasUV) throw std::invalid_argument("Textured instances need mesh UVs.");
    return bounds;
}

} // namespace

std::size_t bakeInstances(Document &doc, const InstanceSnapshot &snapshot, double radius,
                          const std::filesystem::path &directory) {
    validate(snapshot, radius);
    const auto first = doc.nodes().size();
    std::size_t index = first;
    std::unordered_set<std::string> names;
    names.reserve(first + snapshot.instances.size());
    for (std::size_t i = 0; i < first; ++i) {
        const auto &name = doc.nodes()[i].name;
        names.insert(name);
        if (name == snapshot.prototype) index = i;
    }

    const auto bounds = prototypeBounds(doc, index, directory);
    const double scale = radius / bounds.radius;
    const double determinant = scale * scale * scale;
    if (!(determinant > 0) || !std::isfinite(determinant))
        throw std::invalid_argument("Mesh scaling would create a singular transform.");
    Matrix model;
    model.m[0] = model.m[5] = model.m[10] = scale;
    // Keep a constant offset throughout flight. The mesh fits the requested
    // radius about its own bounds center. Vertically its lowest vertex tracks
    // the bottom of the simulation proxy so a broad base rests on y=0 too.
    const Vec anchor{bounds.center[0], bounds.minimum[1], bounds.center[2]};
    const auto offset = anchor * scale;
    std::vector<std::string> blocks;
    blocks.reserve(snapshot.instances.size());
    for (const auto &p : snapshot.instances) {
        model.set(3, Vec{p.position.x, p.position.y - radius, p.position.z} - offset);
        if (!finite(model.axis(3))) throw std::invalid_argument("Invalid mesh translation.");
        const auto base = snapshot.prototype + "_particle_" + std::to_string(p.id);
        auto name = base;
        for (std::size_t suffix = 2; !names.insert(name).second; ++suffix)
            name = base + "_" + std::to_string(suffix);
        blocks.push_back("node\n{\nname = \"" + name + "\"\ntype = \"vxInstance\"\nactive = \"true\"\n"
                         "    source = \"" + snapshot.prototype + "\"\n    transform = " + model.str() + "\n}\n");
    }
    doc.appendBatch(blocks);
    return first;
}

} // namespace studio
