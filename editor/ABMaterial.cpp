#include "ABMaterial.h"
#include "Scene.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace studio {
namespace {
using Indices = std::vector<std::size_t>;

void checkRoughness(double value) {
    if (!std::isfinite(value) || value < 0 || value > 1)
        throw std::runtime_error("Roughness must be a finite number from 0 to 1.");
}

std::string decimal(double value) {
    char text[64];
    const auto result = std::to_chars(text, text + sizeof(text), value);
    if (result.ec != std::errc{}) throw std::runtime_error("Could not format roughness.");
    return std::string(text, result.ptr);
}

bool geometry(const Node &node) {
    return (node.type == "vxGeometry" && node.get("prototype", "0") == "0") ||
           node.type == "vxInstance" || node.type == "vxHeightField" || node.type == "vxGrid" ||
           node.type == "vxCylinder" || node.type == "vxSphere" || node.type == "vxPlane" ||
           node.type == "vxFractureCloud";
}
} // namespace

ABMaterial inspectMaterial(const Document &doc, const Indices &selected) {
    if (selected.empty()) throw std::runtime_error("Select geometry that uses a GGX shader.");
    const auto &nodes = doc.nodes();
    std::unordered_map<std::string, std::size_t> names;
    names.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i)
        if (!names.emplace(nodes[i].name, i).second)
            throw std::runtime_error("Ambiguous scene name: " + nodes[i].name);

    auto resolve = [&](const std::string &raw) {
        const auto found = names.find(unquote(raw));
        return found == names.end() ? nodes.size() : found->second;
    };

    ABMaterial result{nodes.size(), selected, {}, 0.5};
    auto &targets = result.targets;
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    if (targets.back() >= nodes.size()) throw std::runtime_error("The selection no longer exists.");

    // Resolve each placement once. In vxR, an explicit shader on an instance
    // replaces its inherited material even when its color still comes from the mesh.
    Indices bindings(nodes.size(), nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const auto &node = nodes[i];
        if (!node.active()) continue;
        auto shader = node.get("shader");
        if (node.type == "vxInstance") {
            const auto source = resolve(node.get("source"));
            if (source >= nodes.size() || nodes[source].type != "vxGeometry" ||
                !nodes[source].active() || nodes[source].get("prototype") != "1")
                throw std::runtime_error("Missing or inactive prototype for " + node.name);
            if (shader.empty()) shader = nodes[source].get("shader");
            if (!nodes[source].get("glassAbsorption").empty() &&
                std::binary_search(targets.begin(), targets.end(), i))
                throw std::runtime_error("Glass instances must inherit their prototype's dielectric.");
        }
        if (!shader.empty()) bindings[i] = resolve(shader);
    }
    result.shader = bindings[targets.front()];
    for (const auto i : targets) {
        if (!nodes[i].active() || !geometry(nodes[i]))
            throw std::runtime_error("Select active geometry or mesh placements.");
        if (bindings[i] != result.shader)
            throw std::runtime_error("Select objects that share one GGX shader.");
    }
    if (result.shader >= nodes.size() || nodes[result.shader].type != "vxShader" || !nodes[result.shader].active())
        throw std::runtime_error("The selection needs an active shader.");
    const auto &material = nodes[result.shader];
    const auto brdf = unquote(material.get("brdf"));
    const auto roughness = material.get("roughness");
    if (brdf != "ggx" && brdf != "GGX" && !(brdf.empty() && !roughness.empty()))
        throw std::runtime_error("Choose a GGX shader for a roughness comparison.");
    if (!roughness.empty()) {
        std::istringstream input(roughness);
        if (!(input >> result.roughness) || !input.eof())
            throw std::runtime_error("The current roughness must be a scalar.");
        checkRoughness(result.roughness);
    }
    for (std::size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i] == result.shader) result.affected.push_back(i);
    return result;
}

bool applyRoughness(Document &doc, const Indices &selected, double roughness, bool local) {
    checkRoughness(roughness);
    const auto material = inspectMaterial(doc, selected);
    if (!local) {
        return roughness != material.roughness && doc.set(material.shader, "roughness", decimal(roughness));
    }

    const auto base = doc.nodes()[material.shader].name + "_B";
    auto name = base;
    std::unordered_set<std::string> names;
    for (const auto &node : doc.nodes()) names.insert(node.name);
    for (std::size_t n = 2; names.count(name); ++n) name = base + std::to_string(n);
    const auto reference = "\"" + name + "\"";
    NodeEdit clone{material.shader, {{"name", reference}}};
    if (roughness != material.roughness) clone.fields.emplace_back("roughness", decimal(roughness));
    std::vector<NodeEdit> overrides;
    overrides.reserve(material.targets.size());
    for (const auto index : material.targets) overrides.push_back({index, {{"shader", reference}}});
    return doc.setBatch(overrides, std::move(clone));
}
} // namespace studio
