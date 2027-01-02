#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace studio {

struct Field {
    std::string key, value; // Raw value, including quotes or matrix brackets.
    std::size_t offset = 0; // Byte offset in the node text.
};

struct Node {
    std::string name, type;
    std::vector<Field> fields;
    std::string get(const std::string &key, const std::string &fallback = "") const;
    bool active() const;
};

struct NodeEdit {
    std::size_t index;
    std::vector<std::pair<std::string, std::string>> fields;
};

struct SavedGroup {
    std::string name;
    std::vector<std::string> members; // Stable scene node names, including unresolved references.
};

class Document {
public:
    static Document parse(const std::string &text);
    const std::vector<Node> &nodes() const { return nodes_; }
    std::string serialize() const { return text_; }
    std::size_t valueOffset(std::size_t index, const Field &field) const {
        return ranges_.at(index).offset + field.offset;
    }

    bool set(std::size_t index, const std::string &key, const std::string &rawValue);
    // Remove the complete assignment line to restore an optional field's default.
    bool eraseField(std::size_t index, const std::string &key);
    // Validate and apply all fields of one node as a single undoable edit.
    bool setMany(std::size_t index, const std::vector<std::pair<std::string, std::string>> &changes);
    // One undo step. A clone, if given, appends an edited copy of an existing
    // block. All indices and field offsets refer to the same input document.
    bool setBatch(const std::vector<NodeEdit> &changes, std::optional<NodeEdit> clone = {});
    // Append a new definition and rebind its consumers in one undo step.
    std::size_t appendAndSet(const std::string &block, const std::vector<NodeEdit> &changes);
    void validate(std::size_t index, const std::string &key, const std::string &rawValue) const;
    std::size_t append(const std::string &block);
    // Append all blocks as one undo step, returning the final node index.
    std::size_t appendBatch(const std::vector<std::string> &blocks);
    std::size_t duplicate(std::size_t index);
    void erase(std::size_t index);

    const std::vector<SavedGroup> &groups() const { return groups_; }
    bool createGroup(const std::string &name, const std::vector<std::size_t> &indices);
    bool renameGroup(std::size_t group, const std::string &name);
    bool updateGroup(std::size_t group, const std::vector<std::size_t> &indices);
    void deleteGroup(std::size_t group);
    // Resolves unique names in current document order. Visibility is a viewport concern.
    std::vector<std::size_t> groupIndices(std::size_t group) const;

    bool undo();
    bool redo();
    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ < history_.size(); }

private:
    struct Range {
        std::size_t offset, length;
    };
    struct Edit {
        std::size_t index, offset;
        std::string before, after;
    };
    using Batch = std::vector<Edit>;
    struct Change {
        Batch nodes, groups, appended;
    };
    void readGroups();
    std::string groupName(const std::string &name, std::size_t except) const;
    std::vector<std::string> memberNames(const std::vector<std::size_t> &indices) const;
    Edit groupEdit(std::size_t index, const SavedGroup &replacement) const;
    void applyGroups(const Batch &groups, bool forward);
    void applyChange(const Change &change, bool forward);
    Edit prepare(std::size_t index, const std::vector<std::pair<std::string, std::string>> &changes) const;
    Batch prepareAppend(const std::vector<std::string> &blocks) const;
    Batch prepareBatch(const std::vector<NodeEdit> &changes) const;
    void apply(const Batch &batch, bool forward);
    void applyOne(const Edit &edit, bool forward);
    void applyAppend(const Batch &batch, bool forward);
    void commit(Edit edit);
    void commit(Batch batch, Batch groups = {}, Batch appended = {});

    std::string text_ = "#vxR scene\n#format ascii 1.0\n";
    std::vector<Node> nodes_;
    std::vector<Range> ranges_;
    std::vector<SavedGroup> groups_;
    std::vector<Range> groupRanges_;
    std::unordered_set<std::string> ambiguousGroups_;
    std::vector<Change> history_;
    std::size_t cursor_ = 0;
};

} // namespace studio
