#pragma once

#include <cstddef>
#include <string>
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

class Document {
public:
    static Document parse(const std::string &text);
    const std::vector<Node> &nodes() const { return nodes_; }
    std::string serialize() const { return text_; }
    std::size_t valueOffset(std::size_t index, const Field &field) const {
        return ranges_.at(index).offset + field.offset;
    }

    bool set(std::size_t index, const std::string &key, const std::string &rawValue);
    // Validate and apply all fields of one node as a single undoable edit.
    bool setMany(std::size_t index, const std::vector<std::pair<std::string, std::string>> &changes);
    // One undo step for multiple nodes. All indices refer to the same input document.
    bool setBatch(const std::vector<NodeEdit> &changes);
    void validate(std::size_t index, const std::string &key, const std::string &rawValue) const;
    std::size_t append(const std::string &block);
    // Append all blocks as one undo step, returning the final node index.
    std::size_t appendBatch(const std::vector<std::string> &blocks);
    std::size_t duplicate(std::size_t index);
    void erase(std::size_t index);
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
    Edit prepare(std::size_t index, const std::vector<std::pair<std::string, std::string>> &changes) const;
    void apply(const Batch &batch, bool forward);
    void applyOne(const Edit &edit, bool forward);
    void applyAppend(const Batch &batch, bool forward);
    void commit(Edit edit);
    void commit(Batch batch);

    std::string text_ = "#vxR scene\n#format ascii 1.0\n";
    std::vector<Node> nodes_;
    std::vector<Range> ranges_;
    std::vector<Batch> history_;
    std::size_t cursor_ = 0;
};

} // namespace studio
