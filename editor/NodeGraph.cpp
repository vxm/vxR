#include "NodeGraph.h"
#include "Scene.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace studio {
namespace {

using Index = std::size_t;

bool duplicate(const Node &node, const std::string &key) {
    return std::count_if(node.fields.begin(), node.fields.end(),
                         [&](const Field &f) { return f.key == key; }) > 1;
}

std::string output(const Node &node) {
    if (node.type == "vxShader") return "shader";
    if (node.type == "vxImage") return "imageNode";
    if (node.type == "vxGrid") return "grid";
    if (node.type == "vxGeometry" && node.get("prototype") == "1") {
        const auto path = node.get("filePath");
        if (path.size() <= 2 || path.front() != '"' || path.back() != '"' ||
            duplicate(node, "prototype") || Matrix::from(node).m != Matrix{}.m) return {};
        for (const auto &f : node.fields)
            if (f.key == "interiorEmission" || f.key.rfind("emission", 0) == 0) return {};
        if (!node.get("glassAbsorption").empty() &&
            (!node.get("smoothAngle").empty() || !node.get("shadowTransmit").empty())) return {};
        return "source";
    }
    return {};
}

// Match the dielectric vs GGX choice in Scene::readGgx/configureGlass.
// A bare IOR and the legacy refraction controls do not imply GGX.
bool dielectric(const Node &shader) {
    if (shader.get("microfracture", "0") != "0") return false;
    for (const auto *key : {"ior", "exteriorIor"})
        if (!shader.get(key).empty() && number(shader, key) <= 0) return false;
    const auto model = unquote(shader.get("brdf"));
    if (!model.empty()) return model != "ggx" && model != "GGX";
    for (const auto &f : shader.fields) {
        const auto &key = f.key;
        if (key == "metallic" || key == "conductor" || key == "roughBoundary" ||
            key == "diffuseSigma" || key == "edgeColor" || key == "cavityColor") return false;
        for (const auto *prefix : {"roughness", "albedo", "bump", "anisotropy",
                                   "subsurface", "curvature", "sand"})
            if (key.rfind(prefix, 0) == 0) return false;
    }
    return true;
}

const NodeLink &input(const NodeGraph &graph, Index consumer, const std::string &key) {
    for (const auto i : graph.inputs.at(consumer))
        if (graph.links[i].key == key) return graph.links[i];
    throw std::invalid_argument("This node has no " + key + " input.");
}

Index prototype(const NodeGraph &graph, Index instance) {
    const auto &source = input(graph, instance, "source");
    if (!source.provider) throw std::invalid_argument("Connect a valid mesh prototype first.");
    return *source.provider;
}

bool glass(const Node &node) {
    return !node.get("glassAbsorption").empty();
}

} // namespace

bool NodeGraph::accepts(Index provider, const std::string &key) const {
    return provider < keys_.size() && !key.empty() &&
           keys_[provider] == (key == "lightImageNode" ? "imageNode" : key);
}

NodeGraph::NodeGraph(const Document &doc) {
    const auto &nodes = doc.nodes();
    inputs.resize(nodes.size());
    outputs.resize(nodes.size());
    keys_.resize(nodes.size());
    std::unordered_map<std::string_view, Index> names;
    names.reserve(nodes.size());
    for (Index i = 0; i < nodes.size(); ++i) {
        const auto inserted = names.emplace(nodes[i].name, i);
        if (!inserted.second) inserted.first->second = nodes.size();
    }
    for (Index i = 0; i < nodes.size(); ++i)
        if (nodes[i].active() && names.at(nodes[i].name) == i)
            keys_[i] = output(nodes[i]);

    for (Index i = 0; i < nodes.size(); ++i) {
        const auto &node = nodes[i];
        auto add = [&](const std::string &key, bool required) {
            const auto raw = node.get(key);
            inputs[i].push_back(links.size());
            links.push_back({i, key, unquote(raw), {}, {}});
            auto &link = links.back();
            const auto found = names.find(link.name);
            if (duplicate(node, key)) link.issue = "Duplicate " + key + " field";
            else if (raw.empty() || (node.type == "vxGridGeometry" && raw == "\"\"")) {
                if (required) link.issue = "Missing " + key;
            } else if (raw.front() != '"' || raw.back() != '"') link.issue = "Expected a quoted name";
            else if (found == names.end()) link.issue = "Missing node";
            else if (found->second == nodes.size()) link.issue = "Ambiguous name";
            else if (!nodes[found->second].active()) link.issue = "Inactive node";
            else if (!accepts(found->second, key))
                link.issue = key == "source" ? "Invalid mesh prototype" : "Wrong node type";
            else if (key == "shader" && glass(node) && !dielectric(nodes[found->second]))
                link.issue = "Glass needs a dielectric";
            else {
                link.provider = found->second;
                outputs[found->second].push_back(links.size()-1);
            }
        };
        const auto &type = node.type;
        if (type == "vxDome") {
            add("imageNode", true);
            add("lightImageNode", true);
        } else if (type == "vxInstance") {
            add("source", true);
            const auto source = links.back().provider;
            if (source && glass(nodes[*source]) && !node.get("shader").empty()) {
                inputs[i].push_back(links.size());
                links.push_back({i, "shader", unquote(node.get("shader")), {}, "Glass must inherit"});
            } else add("shader", false);
        } else if (type == "vxGridCut" || type == "vxFractal" || type == "vxGridGeometry") {
            // An untargeted vxGridGeometry writes to every grid.
            add("grid", type != "vxGridGeometry");
        } else if (type == "vxGeometry" || type == "vxHeightField" || type == "vxPlane") {
            add("shader", glass(node));
        } else if (type == "vxCylinder" || type == "vxSphere" || type == "vxGrid" ||
                   type == "vxFractureCloud") {
            add("shader", true);
        }
    }
}

static bool needsDielectric(const Document &doc,const NodeGraph &graph,Index consumer) {
    const auto &node=doc.nodes().at(consumer);
    input(graph,consumer,"shader");
    if (duplicate(node,"shader")) throw std::invalid_argument("Resolve the duplicate shader field first.");
    if (node.type=="vxInstance" && glass(doc.nodes()[prototype(graph,consumer)]))
        throw std::invalid_argument("Set the glass shader on the mesh prototype.");
    return glass(node);
}

MaterialTargets materialTargets(const Document &doc,const NodeGraph &graph,const std::vector<Index> &targets) {
    MaterialTargets result;
    if (targets.empty()) result.issue="Select one or more surfaces first.";
    for (auto i:targets) {
        try {
            // Always validate every target, even after a glass object.
            if (needsDielectric(doc,graph,i)) result.dielectricOnly=true;
        } catch (const std::invalid_argument &e) {
            result.issue=doc.nodes()[i].name+" — "+e.what();
            break;
        }
    }
    return result;
}

bool MaterialTargets::allows(const Document &doc,const NodeGraph &graph,Index provider) const {
    return issue.empty() && graph.accepts(provider,"shader") &&
           (!dielectricOnly || dielectric(doc.nodes()[provider]));
}

static void checkConnection(const Document &doc,const NodeGraph &graph,Index consumer,
                            const std::string &key,Index provider) {
    const auto &node = doc.nodes().at(consumer);
    const auto &target = doc.nodes().at(provider);
    if (key=="shader") {
        if (needsDielectric(doc,graph,consumer) && !dielectric(target))
            throw std::invalid_argument("Glass needs a dielectric shader with positive indices.");
    } else {
        input(graph, consumer, key);
        if (duplicate(node, key)) throw std::invalid_argument("Resolve the duplicate " + key + " field first.");
    }
    if (!graph.accepts(provider, key))
        throw std::invalid_argument("Choose an active, uniquely named output compatible with " + key + ".");
    if (key == "source") {
        if (!input(graph, provider, "shader").issue.empty())
            throw std::invalid_argument("Repair the prototype's material first.");
        if (glass(target) && (!node.get("shader").empty() || !node.get("shadowTransmit").empty()))
            throw std::invalid_argument("Glass instances must inherit their prototype's dielectric.");
    }
}

bool connectNode(Document &doc, Index consumer, const std::string &key, Index provider) {
    checkConnection(doc,NodeGraph(doc),consumer,key,provider);
    return doc.set(consumer, key, "\"" + doc.nodes().at(provider).name + "\"");
}

bool assignMaterial(Document &doc, const std::vector<Index> &selection, Index provider) {
    if (selection.empty()) throw std::invalid_argument("Select one or more surfaces first.");
    const auto &name=doc.nodes().at(provider).name;
    const NodeGraph graph(doc);
    std::vector<NodeEdit> edits;
    for (auto i:selection) {
        checkConnection(doc,graph,i,"shader",provider);
        edits.push_back({i,{{"shader","\""+name+"\""}}});
    }
    return doc.setBatch(edits);
}

Index addMaterial(Document &doc,const std::string &block,const std::vector<Index> &selection) {
    // Check against the same graph as drag-to-connect before the document changes.
    auto candidate=Document::parse(doc.serialize());
    const auto index=candidate.append(block);
    const auto &shader=candidate.nodes().at(index);
    const NodeGraph graph(candidate);
    if (shader.type!="vxShader" || !graph.accepts(index,"shader"))
        throw std::invalid_argument("Choose a unique shader name.");
    std::vector<NodeEdit> edits;
    for (auto i:selection) {
        checkConnection(candidate,graph,i,"shader",index);
        edits.push_back({i,{{"shader","\""+shader.name+"\""}}});
    }
    return doc.appendAndSet(block,edits);
}

bool inheritShader(Document &doc, Index instance) {
    const auto &node = doc.nodes().at(instance);
    if (node.type != "vxInstance") throw std::invalid_argument("Select a mesh instance.");
    if (node.get("shader").empty()) return false;
    const NodeGraph graph(doc);
    const auto source = prototype(graph, instance);
    if (!input(graph, source, "shader").provider)
        throw std::invalid_argument("Connect a valid shader to the prototype first.");
    // An empty quoted string is a literal material lookup in the renderer.
    return doc.eraseField(instance, "shader");
}

} // namespace studio
