#include "Document.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using studio::Document;

namespace {
void check(bool result, const char *message) {
    if (!result) throw std::runtime_error(message);
}

template<class F>
void reject(F attempt) {
    try { attempt(); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("Accepted an invalid edit or scene");
}

void checkOffsets(const Document &doc) {
    const auto text = doc.serialize();
    for (std::size_t i = 0; i < doc.nodes().size(); ++i) {
        for (const auto &f : doc.nodes()[i].fields)
            check(text.compare(doc.valueOffset(i, f), f.value.size(), f.value) == 0,
                  "Field offset does not point to the value");
    }
}

void roundTrip(const std::string &text) {
    auto doc = Document::parse(text);
    check(doc.serialize() == text, "Serialization changed unedited text");
    checkOffsets(doc);
}

void multiFieldEdits() {
    const std::string start = "#vxR scene\r\n#format ascii 1.0\r\nnode\r\n{\r\n"
        "name = \"A\"\r\ntype = \"vxCylinder\"\r\n\tradius = ";
    const std::string middle = "  \r\n# keep this\r\nheight = ";
    const std::string end = "}\r\nnode\n{\nname = \"B\"\ntype = \"vxGeometry\"\n}";
    const auto original = start + "1" + middle + "2.50\r\n" + end;
    auto doc = Document::parse(original);
    const std::vector<std::pair<std::string, std::string>> changes = {
        {"radius", " 1.0000000000000002 "}, {"active", "\"true\""},
        {"height", "7e-8"}, {"segments", "32"}
    };
    const auto expected = start + "1.0000000000000002" + middle + "7e-8\r\n"
        "    active = \"true\"\r\n    segments = 32\r\n" + end;
    check(doc.setMany(0, changes) && doc.serialize() == expected, "Multi-field text or precision lost");
    const auto &next = doc.nodes()[1].fields.front();
    check(doc.valueOffset(1, next) == expected.find("\"B\""), "Offset after multi-field edit");
    check(!doc.setMany(0, changes), "Repeated changes must be a no-op");
    check(doc.undo() && doc.serialize() == original && !doc.canUndo(), "Expected a single undo");
    check(!doc.setMany(0, {}) && !doc.setMany(0, {{"height", "2.50"}, {"radius", "1"}}),
          "Empty or unchanged batch must be a no-op");
    reject([&] { doc.setMany(0, {{"radius", "3"}, {"height", "4 5"}}); });
    reject([&] { doc.setMany(0, {{"radius", "3"}, {"radius", "4"}}); });
    reject([&] { doc.setMany(0, {{"active", "\"true\""}, {"name", "\"B\""}}); });
    check(doc.serialize() == original && !doc.canUndo() && doc.nodes()[0].get("radius") == "1",
          "Failed multi-field edit must be atomic");
    check(doc.redo() && doc.serialize() == expected && !doc.canRedo(), "Multi-field redo lost");
}

void groupEdits() {
    const std::string prefix = "#vxR scene\r\n#format ascii 1.0\r\n"
        "node\r\n{\r\nname = \"A\"\r\ntype = \"vxCylinder\"\r\nheight = ";
    const std::string middle = "\r\n}\r\n// untouched\r\nnode\n{\nname = \"B\"\ntype = \"vxGeometry\"\n}\n"
        "node\n{\nname = \"C\"\ntype = \"vxGeometry\"\n";
    const std::string suffix = "}\nnode\n{\nname = \"D\"\ntype = \"vxShader\"\n}";
    const std::string matrix = "[1 0 0 0 0 1 0 0 0 0 1 0 1.0000000000000002 2 3 1]";
    const auto original = prefix + "1234.56789" + middle + suffix;
    auto doc = Document::parse(original);
    const std::vector<studio::NodeEdit> changes = {
        {2, {{"transform", matrix}}}, {1, {{"name", "\"B\""}}}, {0, {{"height", "1"}, {"radius", "2"}}}
    };
    const auto expected = prefix + "1\r\n    radius = 2" + middle + "    transform = " + matrix + "\n" + suffix;
    check(doc.setBatch(changes) && doc.serialize() == expected, "Unsorted group changes lost precision or comments");
    checkOffsets(doc);
    check(!doc.setBatch(changes) && !doc.setBatch({}), "Empty or identical group edit");
    check(doc.undo() && !doc.canUndo() && doc.serialize() == original, "Group must undo in one step");
    checkOffsets(doc);
    reject([&] { doc.setBatch({{0, {{"height", "7"}}}, {2, {{"transform", "1 2"}}}}); });
    reject([&] { doc.setBatch({{0, {{"height", "7"}}}, {0, {{"radius", "3"}}}}); });
    reject([&] { doc.setBatch({{0, {{"height", "7"}}}, {2, {{"name", "\"D\""}}}}); });
    reject([&] { doc.setBatch({{0, {{"name", "\"F\""}}}, {2, {{"name", "\"F\""}}}}); });
    check(doc.serialize() == original && !doc.canUndo() && doc.nodes()[0].get("height") == "1234.56789",
          "Invalid group edit partially committed");
    check(doc.redo() && !doc.canRedo() && doc.serialize() == expected, "Group redo lost");
    checkOffsets(doc);
    const std::string prototype = "node\n{\nname = \"mesh\"\ntype = \"vxGeometry\"\nprototype = 1\n}";
    const std::string instance = "node\n{\nname = \"copy\"\ntype = \"vxInstance\"\nsource = \"mesh\"\n}";
    check(doc.appendBatch({prototype, instance}) == 5, "Wrong appended instance index");
    const auto extended = expected + "\r\n\r\n" + prototype + "\r\n\r\n" + instance + "\r\n";
    check(doc.serialize() == extended && doc.nodes()[5].name == "copy", "Incorrect batch append");
    checkOffsets(doc);
    check(doc.undo() && doc.serialize() == expected && doc.nodes().size() == 4, "Partial batch undo");
    reject([&] { doc.appendBatch({}); });
    reject([&] { doc.appendBatch({prototype, prototype}); });
    reject([&] { doc.appendBatch({prototype, "node\n{\nname = \"A\"\ntype = \"vxGeometry\"\n}"}); });
    reject([&] { doc.appendBatch({prototype, "node\n{"}); });
    check(doc.serialize() == expected && doc.nodes().size() == 4, "Partial batch append");
    check(doc.redo() && doc.serialize() == extended && !doc.canRedo(), "Batch append redo lost");
    checkOffsets(doc);
    doc.setBatch({{5, {{"transform", matrix}}}, {0, {{"height", "100"}}}});
    doc.erase(2);
    check(doc.undo() && doc.undo() && doc.serialize() == extended, "Deletion disturbed group offsets");
    checkOffsets(doc);
    check(doc.undo() && doc.undo() && doc.serialize() == original, "Batch edits changed source");
    check(doc.setBatch(changes) && !doc.canRedo(), "Group edit kept stale redo");
}

void edits() {
    const std::string header = "#vxR scene\r\n#format ascii 1.0\r\n// intro\r\n";
    const std::string item = "node\r\n{\r\nname = \"A\"\r\ntype = \"vxUnknown\"\r\n"
        "    // a note\r\n    filePath = \"path = with spaces.vxh\"\r\n"
        "\tsize \t=   1.125e+1  2.25e-7 \t\r\n    active = \"false\"\r\n}";
    const std::string other = "node\n{\nname = \"B\"\ntype = \"vxGeometry\"\n}";
    Document empty;
    empty.append(other);
    reject([&] { empty.append(other); });
    check(empty.undo() && empty.nodes().empty(), "Undo on a new document");
    const std::string original = header + item + "\r\n# another\r\n" + other;
    auto doc = Document::parse(original);
    check(doc.nodes().size() == 2 && !doc.nodes()[0].active() && doc.nodes()[1].active(), "Active");
    check(doc.nodes()[0].get("filePath") == "\"path = with spaces.vxh\"", "Quoted paths");
    check(!doc.undo() && !doc.redo(), "Empty history");
    const std::string size = "1.125e+1  2.25e-7";
    check(!doc.set(0, "size", size) && !doc.canUndo(), "No-op edit");
    doc.set(0, "size", "9 8");
    auto expected = original;
    expected.replace(expected.find(size), size.size(), "9 8");
    check(doc.serialize() == expected, "Edits must preserve all surrounding whitespace");
    doc.set(0, "heightScale", "+0.000000000000000124");
    check(doc.serialize().find("heightScale = +0.000000000000000124\r\n}") != std::string::npos,
          "Inserted field lost precision or line ending");
    doc.set(1, "transform", "[1 0 0 0 0 1 0 0 0 0 1 0 .125 -3E-2 0 1]");
    check(doc.duplicate(0) == 2 && doc.duplicate(0) == 3, "Duplicate position");
    check(doc.nodes()[2].name != doc.nodes()[3].name, "Duplicates must have distinct names");
    doc.erase(1);
    doc.set(1, "active", "\"true\"");
    check(doc.nodes()[1].active() && !doc.nodes()[0].active(), "Edit after delete");
    doc.erase(0);
    doc.append(other);
    const auto changed = doc.serialize();
    roundTrip(changed);
    while (doc.undo()) roundTrip(doc.serialize());
    check(doc.serialize() == original, "Undo must restore all original bytes");
    while (doc.redo()) roundTrip(doc.serialize());
    check(doc.serialize() == changed, "Redo must restore all edited bytes");
    check(doc.undo(), "Undo append");
    const auto before = doc.serialize();
    reject([&] { doc.append(other + "\n" + other); });
    reject([&] { doc.append(doc.serialize()); });
    reject([&] { doc.set(0, "active", "enabled"); });
    reject([&] { doc.set(0, "name", doc.nodes()[1].get("name")); });
    reject([&] { doc.set(0, "size", "1e400 0"); });
    reject([&] { doc.set(0, "size", "1"); });
    reject([&] { doc.set(0, "size", "1 .2\n}"); });
    reject([&] { doc.set(0, "transform", "[1 0 NaN]"); });
    reject([&] { doc.set(0, "transform", "[1 0 0 0]"); });
    reject([&] { doc.set(0, "active", "\"maybe\""); });
    reject([&] { doc.set(0, "bad key", "0"); });
    check(doc.serialize() == before && doc.canRedo(), "Invalid edit changed document or history");
    check(doc.set(0, "size", "5 4") && !doc.canRedo(), "New edit must discard redo history");
    reject([] { Document::parse("not a scene"); });
    reject([&] { Document::parse(header + item.substr(0, item.size()-1)); });
}
} // namespace

int main(int argc, char **argv) {
    try {
        edits();
        multiFieldEdits();
        groupEdits();
        for (int i = 1; i < argc; ++i) {
            std::ifstream file(argv[i], std::ios::binary);
            if (!file) throw std::runtime_error("Cannot open " + std::string(argv[i]));
            try {
                roundTrip(std::string(std::istreambuf_iterator<char>(file), {}));
            } catch (const std::exception &e) {
                throw std::runtime_error(std::string(argv[i]) + " " + e.what());
            }
        }
        std::cout << "Document tests passed (" << argc - 1 << " scene files)\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
