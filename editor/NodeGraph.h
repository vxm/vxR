#pragma once

#include "Document.h"

namespace studio {

// A socket is present even when its optional field is absent. For example,
// an instance without a shader input inherits through its source link.
struct NodeLink {
    std::size_t consumer;
    std::string key, name;
    std::optional<std::size_t> provider;
    std::string issue; // Empty on valid links and unconnected optional inputs.
};

// One immutable snapshot of explicit scene references. The two adjacency
// lists store link indices by document node, including off-screen nodes.
struct NodeGraph {
    NodeGraph() = default;
    explicit NodeGraph(const Document &doc);
    std::vector<NodeLink> links;
    std::vector<std::vector<std::size_t>> inputs, outputs;
    const std::string &outputKey(std::size_t index) const { return keys_.at(index); }
    // Socket type check for hover feedback. Drop also checks the specific
    // consumer against the current document, including glass restrictions.
    bool accepts(std::size_t provider, const std::string &key) const;
private:
    std::vector<std::string> keys_;
};

// Check all receivers once when building a material menu. A dielectric-only
// selection can still use existing glass shaders, but no GGX preset.
struct MaterialTargets {
    std::string issue;
    bool dielectricOnly=false;
    bool allows(const Document &,const NodeGraph &,std::size_t provider) const;
};
MaterialTargets materialTargets(const Document &,const NodeGraph &,const std::vector<std::size_t> &);

// Return false for a no-op, throw for unsupported or ambiguous bindings.
// Successful edits are single steps in the document's existing undo history.
bool connectNode(Document &doc, std::size_t consumer, const std::string &key, std::size_t provider);
bool inheritShader(Document &doc, std::size_t instance);
bool assignMaterial(Document &,const std::vector<std::size_t> &selection,std::size_t provider);
std::size_t addMaterial(Document &,const std::string &block,const std::vector<std::size_t> &selection);

} // namespace studio
