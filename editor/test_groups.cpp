#include "Scene.h"

#include <iostream>
#include <stdexcept>

using studio::Document;
using Indices = std::vector<std::size_t>;
using Names = std::vector<std::string>;

namespace {
const std::string header = "#vxR scene\r\n#format ascii 1.0\r\n";
const std::string comments = "// ordinary comment\r\n"
    "// vxRStudio.group v2 \"Future\" \"stairs\"\r\n"
    "// vxRStudio.group v1 \"Malformed\" \"unfinished\r\n";
const std::string stairs = "node\r\n{\r\nname = \"stairs\"\r\ntype = \"vxGeometry\"\r\n"
    "    filePath = \"models/stairs.ply\"\r\n}\r\n";
const std::string scene = header + comments + stairs +
    "node\r\n{\r\nname = \"stone\"\r\ntype = \"vxGeometry\"\r\nprototype = 1\r\n"
    "filePath = \"models/stone.ply\"\r\n}\r\n"
    "node\r\n{\r\nname = \"stone 1\"\r\ntype = \"vxInstance\"\r\nsource = \"stone\"\r\n"
    "transform = [1 0 0 0 0 1 0 0 0 0 1 0 1.0000000000000002 2 3 1]\r\n}\r\n"
    "node\r\n{\r\nname = \"ball\"\r\ntype = \"vxSphere\"\r\nradius = 0.5\r\n}";

void check(bool success, const char *why) {
    if (!success) throw std::runtime_error(why);
}

template<class F>
void reject(F edit) {
    try { edit(); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("Accepted an invalid selection group");
}

void persistence() {
    auto doc = Document::parse(scene);
    check(doc.groups().empty() && doc.serialize() == scene, "Unrecognized metadata changed the scene");
    const std::string name = "Courtyard \"A\" \\ Vénus";
    check(doc.createGroup("  " + name + "  ", {2,0,2}), "Could not create saved selection");
    check(doc.createGroup("Foreground", {2,3}), "Overlapping groups failed");
    const auto saved = doc.serialize();
    check(saved.find(comments) != std::string::npos, "Lost unrelated comments");
    for (auto i = saved.find('\n'); i != std::string::npos; i = saved.find('\n', i+1))
        check(i > 0 && saved[i-1] == '\r', "Inserted LF into CRLF scene");
    auto reopened = Document::parse(saved);
    check(reopened.serialize() == saved && reopened.nodes().size() == 4 && !reopened.canUndo(),
          "Reload changed text, scene nodes or history");
    check(reopened.groups().size() == 2 && reopened.groups()[0].name == name &&
          reopened.groups()[0].members == Names{"stairs","stone 1"} &&
          reopened.groupIndices(0) == Indices{0,2} && reopened.groupIndices(1) == Indices{2,3},
          "Group order, member order, escaping or shared membership changed");
    check(!reopened.updateGroup(0,{2,0}) && !reopened.renameGroup(0,name) && !reopened.canUndo(),
          "Unchanged membership or name dirtied the scene");

    const auto copy = Document::parse(studio::copyInDirectory(reopened,"/court","/court/studies"));
    check(copy.nodes()[0].get("filePath") == "\"../models/stairs.ply\"" &&
          copy.nodes()[1].get("filePath") == "\"../models/stone.ply\"" &&
          copy.nodes()[2].get("source") == "\"stone\"" &&
          copy.nodes()[2].get("transform") == doc.nodes()[2].get("transform") &&
          copy.groupIndices(0) == Indices{0,2} && copy.groups()[0].name == name,
          "Save a Copy changed assets, instance data or group references");

    auto removed = saved;
    removed.erase(removed.find(stairs),stairs.size());
    auto partial = Document::parse(removed);
    check(partial.groupIndices(0) == Indices{1} && partial.groups()[0].members.size() == 2,
          "External deletion discarded a member or selected the wrong object");
    check(partial.renameGroup(0,"Moved") &&
          Document::parse(partial.serialize()).groups()[0].members == Names{"stairs","stone 1"},
          "Rename discarded a missing reference");
    auto reordered = Document::parse(removed + "\r\n" + stairs);
    check(reordered.groupIndices(0) == Indices{1,3}, "Resolved members by stale indices");
    const auto ambiguous = Document::parse(saved + "\r\n" + stairs);
    check(ambiguous.groupIndices(0) == Indices{2}, "An ambiguous member selected an unrelated object");
    reordered.set(1,"active","\"false\"");
    check(reordered.groupIndices(0) == Indices{1,3}, "Inactive member lost its membership");
}

void history() {
    auto doc = Document::parse(scene);
    doc.createGroup("Pair",{0,2});
    doc.createGroup("Unrelated",{3});
    doc.createGroup("Instance",{2});
    const auto saved = doc.serialize();
    check(doc.renameGroup(0,"Court") && doc.updateGroup(0,{0,2,3}), "Group editing failed");
    const auto edited = doc.serialize();
    doc.erase(2);
    check(doc.groups().size() == 2 && doc.groups()[0].name == "Court" &&
          doc.groups()[0].members == Names{"stairs","ball"} && doc.groupIndices(0) == Indices{0,2} &&
          doc.groupIndices(1) == Indices{2},
          "Deleting a node left dangling memberships");
    check(doc.undo() && doc.serialize() == edited && doc.groupIndices(2) == Indices{2},
          "One undo did not restore the node and both groups");
    check(doc.undo() && doc.undo() && doc.serialize() == saved, "Rename or update undo failed");
    reject([&]{ doc.createGroup("   ",{0}); });
    reject([&]{ doc.createGroup(" Pair ",{2}); });
    reject([&]{ doc.createGroup("Break\nline",{2}); });
    reject([&]{ doc.createGroup(std::string("N\0ul",4),{2}); });
    reject([&]{ doc.createGroup("Empty",{}); });
    reject([&]{ doc.renameGroup(1,"Pair"); });
    reject([&]{ doc.updateGroup(0,{}); });
    check(doc.serialize() == saved && doc.redo() && doc.redo() && doc.serialize() == edited,
          "Invalid edits changed the scene or lost redo");
    doc.deleteGroup(0);
    check(doc.nodes().size() == 4 && doc.groupIndices(0) == Indices{3} &&
          doc.groupIndices(1) == Indices{2} && !doc.canRedo(),
          "Deleting a group removed geometry or kept stale redo");
    check(doc.undo() && doc.serialize() == edited, "Delete group undo failed");
    while (doc.undo()) {}
    check(doc.serialize() == scene && doc.groups().empty(), "Undo changed original scene bytes");
    auto ambiguous = Document::parse(scene + "\r\n" + stairs);
    reject([&]{ ambiguous.createGroup("Ambiguous",{0,2}); });
}

void duplicateMetadata() {
    const std::string duplicates =
        "// vxRStudio.group v1 \"Stones\" \"stone 1\"\r\n"
        "// vxRStudio.group v1 \"Stones\" \"stairs\"\r\n";
    const auto input = header + duplicates + scene.substr(header.size());
    auto doc = Document::parse(input);
    check(doc.groups().empty() && doc.serialize() == input, "Duplicate metadata was resolved or rewritten");
    reject([&]{ doc.createGroup("Stones",{0}); });
    doc.createGroup("Pair",{0,2});
    reject([&]{ doc.renameGroup(0,"Stones"); });
    check(doc.undo() && doc.serialize() == input, "Undo lost duplicate metadata");
}

void mixedEdits() {
    auto doc = Document::parse(scene);
    const auto newInstance = studio::addInstance(doc,2);
    doc.createGroup("Copies",{2,newInstance});
    const auto original = doc.serialize();
    const std::string pose = "[1 0 0 0 0 1 0 0 0 0 1 0 1.0000000000000002 6 3 1]";
    doc.setBatch({{2,{{"transform",pose}}},{newInstance,{{"transform",pose}}}});
    doc.renameGroup(0,"Moved copies");
    const auto changed = doc.serialize();
    check(doc.undo() && doc.undo() && doc.serialize() == original, "Group and transform undo interfered");
    check(doc.undo() && doc.undo() && doc.serialize() == scene, "Membership disrupted placement undo");
    while (doc.redo()) {}
    const auto reopened = Document::parse(doc.serialize());
    check(doc.serialize() == changed && reopened.groupIndices(0) == Indices{2,newInstance} &&
          reopened.nodes()[2].get("transform") == pose && reopened.nodes()[newInstance].get("transform") == pose,
          "Mixed history lost a placement or a transform");
}
} // namespace

int main() {
    persistence();
    history();
    duplicateMetadata();
    mixedEdits();
    std::cout << "Named group tests passed\n";
}
