#include "ABMaterial.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>

using namespace studio;
using Indices = std::vector<std::size_t>;

namespace {
void check(bool success, const char *message) {
    if (!success) throw std::runtime_error(message);
}

template<class F>
void reject(Document &doc, F attempt) {
    const auto before = doc.serialize();
    try { attempt(); }
    catch (const std::runtime_error &) {
        check(doc.serialize() == before, "A rejected edit changed the scene");
        return;
    }
    throw std::runtime_error("Accepted an unsupported comparison");
}

std::size_t find(const Document &doc, const std::string &name) {
    for (std::size_t i = 0; i < doc.nodes().size(); ++i)
        if (doc.nodes()[i].name == name) return i;
    throw std::runtime_error("Missing node " + name);
}

void court(const std::string &root) {
    std::ifstream input(root + "/editor/examples/Copper-Court.vx", std::ios::binary);
    check(bool(input), "Missing Copper Court");
    const std::string source{std::istreambuf_iterator<char>(input), {}};
    auto doc = Document::parse(source);
    const auto original = find(doc, "venus"), proto = find(doc, "venus_proto");
    const auto first = find(doc, "venus_instance"), last = find(doc, "venus_proto_instance");
    const auto copper = find(doc, "copper"), sand = find(doc, "sand");
    const auto selection = doc.groupIndices(1);
    const auto a = inspectMaterial(doc, {last, first, last});
    check(selection == Indices{first, last} && a.targets == selection && a.shader == copper &&
          a.roughness == 0.33 && a.affected == Indices{original, proto, first, last},
          "Incorrect shared shader impact list");
    check(!applyRoughness(doc, selection, a.roughness, false) && !doc.canUndo(),
          "Unchanged shared roughness dirtied the scene");

    for (const double value : {a.roughness, 0.48, 0.33333333333333331}) {
        check(applyRoughness(doc, selection, value, true), "Failed to create a local override");
        const auto b = doc.serialize();
        const auto reopened = Document::parse(b);
        const auto variant = inspectMaterial(reopened, reopened.groupIndices(1));
        check(variant.shader == find(reopened, "copper_B") && variant.roughness == value &&
              variant.affected == selection && reopened.groupIndices(0) == doc.groupIndices(0),
              "Lost bindings or membership on reopen");
        check(inspectMaterial(reopened, {original}).affected == Indices{original, proto} &&
              reopened.nodes()[original].get("shader") == "\"copper\"" &&
              reopened.nodes()[proto].get("shader") == "\"copper\"",
              "Local shader override changed the original or prototype");
        const auto &clone = reopened.nodes()[variant.shader];
        for (const auto &field : reopened.nodes()[copper].fields)
            if (field.key != "name" && !(field.key == "roughness" && value != a.roughness))
                check(clone.get(field.key) == field.value, "Unrelated shader field changed");
        check(doc.undo() && doc.serialize() == source && !doc.canUndo(), "Local edit was not one undo step");
        check(doc.redo() && doc.serialize() == b && doc.undo(), "Local redo changed source");
    }
    check(applyRoughness(doc, selection, 0.48, false) &&
          inspectMaterial(doc, {original}).roughness == 0.48 && doc.nodes()[first].get("shader").empty(),
          "Shared edit failed to reach the original and inheriting instances");
    check(doc.undo() && doc.serialize() == source, "Shared undo failed");

    reject(doc, [&] { applyRoughness(doc, {}, 0.48, true); });
    reject(doc, [&] { applyRoughness(doc, {proto}, 0.48, true); });
    reject(doc, [&] { applyRoughness(doc, {first, sand}, 0.48, true); });
    reject(doc, [&] { applyRoughness(doc, {doc.nodes().size()}, 0.48, true); });
    for (const auto v : {-0.1, 1.01, std::numeric_limits<double>::quiet_NaN()})
        reject(doc, [&] { applyRoughness(doc, selection, v, true); });
    doc.set(proto, "glassAbsorption", "0 1 0");
    reject(doc, [&] { applyRoughness(doc, selection, 0.48, true); });
    doc.undo();
    doc.set(first, "shader", "\"quartz\"");
    check(inspectMaterial(doc, {last}).affected == Indices{original, proto, last},
          "Included an independently shaded instance");
    doc.set(copper, "active", "\"false\"");
    reject(doc, [&] { applyRoughness(doc, {last}, 0.48, true); });
}

void history() {
    const std::string source = "#vxR scene\r\n#format ascii 1.0\r\n"
        "node\r\n{\r\nname = \"x\"\r\ntype = \"vxShader\"\r\nbrdf = \"ggx\"\r\n// preserve me\r\n}\r\n"
        "node\r\n{\r\nname = \"x_B\"\r\ntype = \"vxSphere\"\r\nshader = \"x\"\r\n}";
    auto doc = Document::parse(source);
    doc.createGroup("Orbit", {1});
    const auto grouped = doc.serialize();
    check(inspectMaterial(doc, {1}).roughness == 0.5, "Incorrect default GGX roughness");
    applyRoughness(doc, {1}, 0.2, true);
    const auto after = doc.serialize();
    check(doc.nodes()[1].get("shader") == "\"x_B2\"" &&
          after.find("// preserve me\r\n    roughness = 0.2\r\n}") != std::string::npos,
          "Lost shader comment, newline style or unique clone name");
    doc.set(2, "roughness", "0.4");
    check(doc.undo() && doc.serialize() == after && doc.undo() && doc.serialize() == grouped &&
          doc.undo() && doc.serialize() == source && doc.redo() && doc.redo() && doc.serialize() == after,
          "Append and rebind damaged earlier edit history");
    doc.undo();
    try {
        doc.setBatch({{1, {{"name", "\"x\""}}}}, NodeEdit{0, {{"name", "\"copy\""}}});
        throw std::runtime_error("Duplicate binding target accepted");
    } catch (const std::invalid_argument &) {}
    check(doc.serialize() == grouped && doc.canRedo() && doc.nodes().size() == 2,
          "Failed transaction left a clone or truncated redo history");
}
} // namespace

int main(int argc, char **argv) try {
    check(argc == 2, "Expected repository root");
    court(argv[1]);
    history();
    std::cout << "A/B material checks passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
