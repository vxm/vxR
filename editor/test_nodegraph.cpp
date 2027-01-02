#include "NodeGraph.h"
#include "Workspace.h"
#include "Scene.h"

#include <iostream>
#include <stdexcept>

using namespace studio;

namespace {
void check(bool value, const char *why) {
    if (!value) throw std::runtime_error(why);
}

template <typename F> void reject(Document &doc, F attempt) {
    const auto before = doc.serialize();
    const bool undo = doc.canUndo(), redo = doc.canRedo();
    try { attempt(); }
    catch (const std::exception &) {
        check(doc.serialize() == before && doc.canUndo() == undo && doc.canRedo() == redo,
              "A rejected connection changed the document");
        return;
    }
    throw std::runtime_error("Accepted an invalid graph edit");
}

const std::string header = "#vxR scene\n#format ascii 1.0\n";

std::string node(const std::string &name, const std::string &type, const std::string &fields = {}) {
    return "node\n{\nname = \"" + name + "\"\ntype = \"" + type + "\"\n" + fields + "}\n";
}

std::string mesh(const std::string &name, const std::string &fields) {
    return node(name, "vxGeometry", "prototype = 1\nfilePath = \"mesh.ply\"\n" + fields);
}

std::string instance(const std::string &name, const std::string &fields) {
    return node(name, "vxInstance", "transform = " + Matrix{}.str() + "\n" + fields);
}

const NodeLink &socket(const NodeGraph &g, size_t owner, const std::string &key) {
    for (auto i : g.inputs.at(owner)) if (g.links.at(i).key == key) return g.links[i];
    throw std::runtime_error("Missing socket " + key);
}

void wiring() {
    const auto scene = header +
        node("ball", "vxSphere", "shader = \"copper\"\n") +
        node("copper", "vxShader", "roughness = 0.238\n") +
        node("gold", "vxShader") +
        node("dome", "vxDome", "imageNode = \"sky\"\nlightImageNode = \"sky\"\n") +
        node("sky", "vxImage", "imagePath = \"sky.exr\"\n") +
        node("clouds", "vxImage", "imagePath = \"clouds.exr\"\n") +
        node("tiger", "vxGrid", "shader = \"gold\"\n") +
        node("den", "vxGridCut", "grid = \"tiger\"\n") +
        node("shape", "vxGridGeometry") + node("detail", "vxFractal") +
        node("eye", "vxCamera");
    auto doc = Document::parse(scene);
    const NodeGraph graph(doc);
    check(graph.outputs[4].size() == 2 && socket(graph, 0, "shader").provider == 1 &&
          socket(graph, 7, "grid").provider == 6 && graph.outputKey(6) == "grid" &&
          graph.accepts(4, "lightImageNode") && !graph.accepts(4, "shader") &&
          !graph.accepts(0, "") && !graph.accepts(200, "shader"), "Incorrect socket types");
    check(socket(graph, 8, "grid").issue.empty() && !socket(graph, 9, "grid").issue.empty(),
          "Optional and required grid references were conflated");
    check(!connectNode(doc, 0, "shader", 1) && !doc.canUndo(), "Same input created undo history");
    check(connectNode(doc, 0, "shader", 2), "Could not replace the conductor");
    const auto edited = doc.serialize();
    check(socket(NodeGraph(Document::parse(edited)), 0, "shader").provider == 2 &&
          doc.undo() && doc.serialize() == scene && !doc.canUndo() &&
          doc.redo() && doc.serialize() == edited, "Lost the connection on reload, undo or redo");
    check(connectNode(doc, 3, "lightImageNode", 5) && doc.nodes()[3].get("imageNode") == "\"sky\"" &&
          NodeGraph(doc).outputs[4].size() == 1, "Changing the light image changed the background");
    check(connectNode(doc, 8, "grid", 6) && connectNode(doc, 9, "grid", 6) &&
          NodeGraph(doc).outputs[6].size() == 3, "Lost grid writers");
    reject(doc, [&] { connectNode(doc, 10, "shader", 1); });
    reject(doc, [&] { connectNode(doc, 3, "imageNode", 1); });
    reject(doc, [&] { connectNode(doc, 6, "shader", 6); });
    reject(doc, [&] { connectNode(doc, 0, "name", 2); });
    reject(doc, [&] { connectNode(doc, 0, "shader", 99); });
    reject(doc, [&] { connectNode(doc, 99, "shader", 1); });
}

void placements() {
    const auto scene = header + node("paint", "vxShader", "brdf = \"ggx\"\n") +
        node("clear", "vxShader", "ior = 1.5\n") +
        mesh("a", "shader = \"paint\"\n") + mesh("b", "shader = \"clear\"\n") +
        mesh("glass", "shader = \"clear\"\nglassAbsorption = 0 0 0\n") +
        instance("one", "source = \"a\"\n") + instance("two", "source = \"a\"\n") +
        node("badIndex", "vxShader", "ior = 0\n") + node("legacy", "vxShader", "roughness = 0.2\n") +
        node("other", "vxGeometry", "filePath = \"mesh.ply\"\n") +
        mesh("emitting", "emission = 1 1 1\n") + mesh("unshaded", "") +
        mesh("moved", "transform = [1 0 0 0 0 1 0 0 0 0 1 0 1 0 0 1]\n");
    auto doc = Document::parse(scene);
    const NodeGraph graph(doc);
    auto mixed=materialTargets(doc,graph,{2,4});
    check(mixed.issue.empty() && mixed.dielectricOnly && mixed.allows(doc,graph,1) &&
          !mixed.allows(doc,graph,0) && !mixed.allows(doc,graph,7),"Glass menu offered an incompatible shader");
    check(!materialTargets(doc,graph,{4,0}).issue.empty() && !materialTargets(doc,graph,{}).issue.empty(),
          "Invalid selection enabled shader assignment");
    check(graph.outputs[2].size() == 2 && socket(graph, 5, "source").provider == 2 &&
          !socket(graph, 5, "shader").provider && socket(graph, 5, "shader").issue.empty(),
          "Inheritance must flow through the prototype");
    check(connectNode(doc, 5, "source", 3) && NodeGraph(doc).outputs[2].size() == 1 &&
          doc.nodes()[6].get("source") == "\"a\"" && doc.undo() && doc.serialize() == scene,
          "A rewire changed siblings or the prototype");
    check(connectNode(doc, 5, "shader", 1), "Failed to add an override");
    reject(doc, [&] { connectNode(doc, 5, "source", 4); });
    check(inheritShader(doc, 5) && doc.serialize() == scene && !inheritShader(doc, 5),
          "Clear override did not restore the original assignment");
    check(connectNode(doc, 5, "source", 4), "Could not bind to a valid glass prototype");
    check(!materialTargets(doc,NodeGraph(doc),{2,5}).issue.empty(),"Locked glass allowed batch override");
    reject(doc, [&] { connectNode(doc, 5, "shader", 1); });
    for (size_t i : {0, 7, 8}) reject(doc, [&] { connectNode(doc, 4, "shader", i); });
    for (size_t i : {0, 5, 9, 10, 12}) reject(doc, [&] { connectNode(doc, 5, "source", i); });
    reject(doc, [&] { inheritShader(doc, 2); });
    doc.set(5, "shader", "\"paint\"");
    check(!socket(NodeGraph(doc), 5, "shader").issue.empty() && inheritShader(doc, 5),
          "Could not diagnose and repair an overridden glass instance");
    doc.set(5, "source", "\"unshaded\"");
    doc.set(5, "shader", "\"paint\"");
    reject(doc, [&] { inheritShader(doc, 5); });
}

void repair() {
    auto doc = Document::parse(header + node("pair", "vxShader") + node("pair", "vxShader") +
        node("disabled", "vxShader", "active = \"false\"\n") + node("fixed", "vxShader") +
        node("A", "vxSphere", "shader = \"pair\"\n") + node("B", "vxSphere", "shader = \"disabled\"\n") +
        node("C", "vxSphere", "shader = \"missing\"\n") + node("D", "vxSphere", "shader = \"C\"\n") +
        node("E", "vxSphere", "shader = \"pair\"\nshader = \"fixed\"\n"));
    const NodeGraph graph(doc);
    for (size_t i = 4; i <= 8; ++i) {
        const auto &link = socket(graph, i, "shader");
        check(!link.provider && !link.issue.empty(), "Silently resolved an invalid reference");
    }
    for (size_t i : {0, 1, 2}) reject(doc, [&] { connectNode(doc, 4, "shader", i); });
    reject(doc, [&] { connectNode(doc, 8, "shader", 3); });
    reject(doc, [&] { doc.eraseField(8, "shader"); });
    for (size_t i = 4; i <= 7; ++i) check(connectNode(doc, i, "shader", 3), "Repair failed");
    check(NodeGraph(doc).outputs[3].size() == 4, "Missing consumers after repair");
}

void fieldRemoval() {
    const std::string prefix = header + node("mat", "vxShader") + mesh("base", "shader = \"mat\"\n") +
        "node\r\n{\r\nname = \"piece\"\r\ntype = \"vxInstance\"\r\nsource = \"base\"\r\n"
        "transform = " + Matrix{}.str() + "\r\n// shader = \"keep this\"\r\n";
    const std::string suffix = "# keep this too\r\n}\r\n" + node("tail", "vxCamera");
    const std::string scene = prefix + "\tshader = \"mat\"  \r\n" + suffix;
    auto doc = Document::parse(scene);
    reject(doc, [&] { doc.eraseField(2, "name"); });
    reject(doc, [&] { doc.eraseField(2, "type"); });
    check(!doc.eraseField(2, "color") && !doc.canUndo(), "Absent field created history");
    check(inheritShader(doc, 2) && doc.serialize() == prefix + suffix &&
          doc.undo() && doc.serialize() == scene && !doc.canUndo() &&
          doc.redo() && doc.serialize() == prefix + suffix, "Lost CRLF, a comment or undo history");
    check(doc.set(3, "name", "\"renamed\"") && Document::parse(doc.serialize()).nodes()[3].name == "renamed",
          "A following node's offsets were lost");
}
} // namespace

void palette() {
    using namespace studio;
    check(inspectorFor(Workspace::shaders)==2 && inspectorFor(Workspace::render)==1 &&
          inspectorFor(Workspace::scene)==0,"Wrong workspace inspector");
    const auto original=header+node("matte","vxShader")+node("ball","vxSphere","shader = \"matte\"\n")+
        mesh("stone","shader = \"matte\"\n")+instance("chip","source = \"stone\"\n")+
        node("window","vxGeometry","glassAbsorption = 0.2 0.3 0.1\n");
    auto doc=Document::parse(original);
    check(matchesScope(doc.nodes()[0],Scope::shaders) && matchesScope(doc.nodes()[3],Scope::instances)
        && !matchesScope(doc.nodes()[3],Scope::shapes),"Outliner scopes");
    check(suggestion(doc,"matte")=="matte_2","Unique preset name");
    for (size_t i=0;i<std::size(surfaces);++i) {
        const auto block=shaderBlock("study",i);
        reject(doc,[&]{ addMaterial(doc,block,{1,4}); });
        const auto index=addMaterial(doc,block,{1,3});
        check(index==5 && doc.nodes()[3].get("shader")=="\"study\"" &&
            doc.nodes()[2].get("shader")=="\"matte\"","Unexpected assignment");
        const auto bound=doc.serialize();
        check(doc.undo() && doc.serialize()==original && doc.redo() && doc.serialize()==bound,"Atomic palette undo");
        reject(doc,[&]{ assignMaterial(doc,{1,4},index); });
        reject(doc,[&]{ addMaterial(doc,block,{}); });
        check(assignMaterial(doc,{1,3},0) && doc.undo() && doc.serialize()==bound,"Undo shared assignment");
        check(doc.undo() && doc.serialize()==original,"Undo new shader");
    }
    reject(doc,[&]{ shaderBlock("bad\nnode",0); });
}

int main() {
    try {
        wiring();
        placements();
        repair();
        fieldRemoval();
        palette();
        std::cout << "Scene node graph checks passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
