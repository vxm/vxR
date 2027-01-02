#include "Document.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace studio {
namespace {
using View = std::string_view;

View line(View text, std::size_t &pos) {
    const auto end = text.find('\n', pos);
    auto result = text.substr(pos, end - pos);
    pos = end == View::npos ? text.size() : end + 1;
    if (!result.empty() && result.back() == '\r') result.remove_suffix(1);
    return result;
}

View trim(View s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == View::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") + 1 - first);
}

bool comment(View s) {
    s = trim(s);
    return s.empty() || s.front() == '#' || s.substr(0, 2) == "//";
}

// SceneParser ignores lines beginning with //. Keep the version in the
// prefix so future formats and ordinary user comments pass through intact.
constexpr View groupPrefix = "// vxRStudio.group v1 ";

bool validName(View name) {
    return !name.empty() && name.find_first_of("\r\n\0", 0, 3) == View::npos;
}

bool parseGroup(View raw, SavedGroup &group) {
    if (raw.substr(0, groupPrefix.size()) != groupPrefix) return false;
    std::istringstream input{std::string(raw.substr(groupPrefix.size()))};
    std::unordered_set<std::string> seen;
    while (input >> std::ws && !input.eof()) {
        std::string token;
        if (input.peek() != '"' || !(input >> std::quoted(token)) || !validName(token)) return false;
        if (group.name.empty()) {
            group.name = trim(token);
            if (group.name.empty()) return false;
        } else {
            if (!seen.insert(token).second) return false;
            group.members.push_back(std::move(token));
        }
        const auto next = input.peek();
        if (next == std::char_traits<char>::eof()) break;
        if (next != ' ' && next != '\t') return false;
    }
    return !group.members.empty();
}

// Only selected names need a map. Never resolve an ambiguous name to the
// first of two objects after a scene has been edited outside Studio.
std::vector<std::size_t> resolve(const std::vector<Node> &nodes, const std::vector<std::string> &names) {
    std::unordered_map<View, std::size_t> found;
    found.reserve(names.size());
    for (const auto &name : names) found.emplace(name, View::npos);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        auto match = found.find(nodes[i].name);
        if (match != found.end()) match->second = match->second == View::npos ? i : nodes.size();
    }
    std::vector<std::size_t> result;
    result.reserve(found.size());
    for (const auto &entry : found)
        if (entry.second < nodes.size()) result.push_back(entry.second);
    std::sort(result.begin(), result.end());
    return result;
}

bool validKey(View key) {
    return !key.empty() && key.front() >= 'a' && key.front() <= 'z' &&
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == View::npos;
}

// Match the numeric forms in SceneParser. Never reformat user-supplied numbers.
int components(const std::string &value) {
    if (value.empty() || value.find_first_of("\r\n\0", 0, 3) != std::string::npos)
        throw std::invalid_argument("Enter a single value on one line");
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') return 0;

    const bool matrix = value.front() == '[' && value.back() == ']';
    const auto *p = value.c_str() + matrix;
    const auto *end = value.c_str() + value.size() - matrix;
    int count = 0;
    while (p < end) {
        if (*p == ' ' || *p == '\t') {
            ++p;
            continue;
        }
        char *next;
        errno = 0;
        const double d = std::strtod(p, &next);
        if (next == p || errno == ERANGE || !std::isfinite(d) ||
            View(p, next - p).find_first_not_of("0123456789+-.eE") != View::npos ||
            (next < end && *next != ' ' && *next != '\t'))
            throw std::invalid_argument("Use a quoted string or finite decimal numbers");
        ++count;
        p = next;
    }
    if (matrix ? count != 16 : count < 1 || count > 3)
        throw std::invalid_argument("Expected a scalar, a pair, three values or a bracketed 4 x 4 matrix");
    return count;
}

Node readNode(View text, std::size_t &pos) {
    const auto start = pos;
    if (line(text, pos) != "node") throw std::invalid_argument("Expected a node");
    Node node;
    bool open = false;
    while (pos < text.size()) {
        auto raw = line(text, pos);
        if (comment(raw)) continue;
        if (!open) {
            if (raw != "{") throw std::invalid_argument("Expected an opening brace after node");
            open = true;
            continue;
        }
        if (raw == "}") {
            if (node.name.empty() || node.type.empty())
                throw std::invalid_argument("Each node needs a name and a type");
            return node;
        }
        const auto eq = raw.find('=');
        constexpr View spaces = " \t";
        if (eq == View::npos || !eq || eq + 1 == raw.size() ||
            spaces.find(raw[eq - 1]) == View::npos || spaces.find(raw[eq + 1]) == View::npos)
            throw std::invalid_argument("Expected key = value in node " + node.name);
        const auto key = trim(raw.substr(0, eq));
        const auto value = trim(raw.substr(eq + 1));
        if (!validKey(key) || value.empty())
            throw std::invalid_argument("Invalid attribute in node " + node.name);
        Field field{std::string(key), std::string(value), std::size_t(value.data() - text.data()) - start};
        const auto count = components(field.value);
        if (key == "name" || key == "type") {
            auto &label = key == "name" ? node.name : node.type;
            if (count || !label.empty()) throw std::invalid_argument("Expected one quoted " + field.key);
            label = value.substr(1, value.size() - 2);
        }
        if (key == "active" && value != "\"true\"" && value != "\"false\"")
            throw std::invalid_argument("Active must be \"true\" or \"false\"");
        if (key == "transform" && count != 16)
            throw std::invalid_argument("Transform needs a bracketed 4 x 4 matrix");
        node.fields.push_back(std::move(field));
    }
    throw std::invalid_argument("Unterminated node " + node.name);
}

std::string newline(View text) {
    const auto pos = text.find('\n');
    return pos != View::npos && pos && text[pos-1] == '\r' ? "\r\n" : "\n";
}

Node replacementNode(const std::string &text, std::size_t start) {
    if (start == std::string::npos) throw std::invalid_argument("Expected a node block");
    auto pos = start;
    Node replacement = readNode(text, pos);
    if (pos != text.size()) throw std::invalid_argument("Expected exactly one node block");
    return replacement;
}
} // namespace

std::string Node::get(const std::string &key, const std::string &fallback) const {
    for (const auto &field : fields) if (field.key == key) return field.value;
    return fallback;
}

bool Node::active() const {
    return get("active") != "\"false\"";
}

Document Document::parse(std::string text) {
    std::size_t pos = 0;
    if (line(text, pos) != "#vxR scene" || line(text, pos) != "#format ascii 1.0")
        throw std::invalid_argument("Expected a vxR ASCII 1.0 scene");
    Document doc;
    while (pos < text.size()) {
        const auto start = pos;
        if (comment(line(text, pos))) continue;
        pos = start;
        doc.nodes_.push_back(readNode(text, pos));
        doc.ranges_.push_back({start, pos - start});
    }
    doc.text_ = std::move(text);
    doc.readGroups();
    return doc;
}

void Document::readGroups() {
    groups_.clear();
    groupRanges_.clear();
    ambiguousGroups_.clear();
    const auto end = ranges_.empty() ? text_.size() : ranges_.front().offset;
    std::unordered_set<std::string> names;
    std::size_t pos = 0;
    while (pos < end) {
        const auto start = pos;
        SavedGroup group;
        if (!parseGroup(line(text_, pos), group)) continue;
        if (!names.insert(group.name).second) {
            ambiguousGroups_.insert(group.name);
            continue;
        }
        groups_.push_back(std::move(group));
        groupRanges_.push_back({start, pos - start});
    }
    // A duplicate from an external edit must never become active merely
    // because Studio renamed or removed the other entry.
    if (!ambiguousGroups_.empty()) {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            if (ambiguousGroups_.count(groups_[i].name)) continue;
            if (kept != i) {
                groups_[kept] = std::move(groups_[i]);
                groupRanges_[kept] = groupRanges_[i];
            }
            ++kept;
        }
        groups_.resize(kept);
        groupRanges_.resize(kept);
    }
}

std::string Document::groupName(const std::string &name, std::size_t except) const {
    std::string clean(trim(name));
    if (!validName(clean)) throw std::invalid_argument("Enter a group name on one line.");
    if (ambiguousGroups_.count(clean)) throw std::invalid_argument("Duplicate group names in the scene file.");
    for (std::size_t i = 0; i < groups_.size(); ++i)
        if (i != except && groups_[i].name == clean)
            throw std::invalid_argument("A group with this name already exists.");
    return clean;
}

std::vector<std::size_t> Document::groupIndices(std::size_t group) const {
    return resolve(nodes_, groups_.at(group).members);
}

std::vector<std::string> Document::memberNames(const std::vector<std::size_t> &indices) const {
    if (indices.empty()) throw std::invalid_argument("Select at least one object.");
    auto ordered = indices;
    std::sort(ordered.begin(), ordered.end());
    ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());
    std::vector<std::string> names;
    names.reserve(ordered.size());
    for (const auto i : ordered) names.push_back(nodes_.at(i).name);
    if (resolve(nodes_, names) != ordered)
        throw std::invalid_argument("Each selected object must have a unique scene name.");
    return names;
}

Document::Edit Document::groupEdit(std::size_t index, const SavedGroup &replacement) const {
    Range range{};
    if (index < groupRanges_.size()) range = groupRanges_[index];
    else if (groupRanges_.empty()) {
        line(text_, range.offset);
        line(text_, range.offset);
    } else range.offset = groupRanges_.back().offset + groupRanges_.back().length;
    auto before = text_.substr(range.offset, range.length);
    std::ostringstream output;
    if (!replacement.members.empty()) {
        output << groupPrefix << std::quoted(replacement.name);
        for (const auto &member : replacement.members) output << ' ' << std::quoted(member);
        if (before.empty() || before.back() == '\n') output << newline(before.empty() ? View(text_) : View(before));
    }
    return {index, range.offset, std::move(before), output.str()};
}

bool Document::createGroup(const std::string &name, const std::vector<std::size_t> &indices) {
    const SavedGroup group{groupName(name, groups_.size()), memberNames(indices)};
    commit({}, {groupEdit(groups_.size(), group)});
    return true;
}

bool Document::renameGroup(std::size_t index, const std::string &name) {
    auto group = groups_.at(index);
    const auto clean = groupName(name, index);
    if (clean == group.name) return false;
    group.name = clean;
    commit({}, {groupEdit(index, group)});
    return true;
}

bool Document::updateGroup(std::size_t index, const std::vector<std::size_t> &indices) {
    const auto &original = groups_.at(index);
    const SavedGroup group{original.name, memberNames(indices)};
    if (original.members.size() == group.members.size()) {
        const std::unordered_set<View> existing(original.members.begin(), original.members.end());
        if (std::all_of(group.members.begin(), group.members.end(),
                        [&](const auto &name) { return existing.count(name); })) return false;
    }
    commit({}, {groupEdit(index, group)});
    return true;
}

void Document::deleteGroup(std::size_t index) {
    if (index >= groups_.size()) throw std::out_of_range("Unknown group");
    commit({}, {groupEdit(index, {})});
}

void Document::validate(std::size_t index, const std::string &key, const std::string &rawValue) const {
    if (!validKey(key)) throw std::invalid_argument("Invalid field name");
    const std::string value(trim(rawValue));
    const int count = components(value);
    const auto old = nodes_.at(index).get(key);
    if (!old.empty() && components(old) != count)
        throw std::invalid_argument("Keep the original value type and number of components");
    if (key == "transform" && count != 16)
        throw std::invalid_argument("Expected a bracketed 4 x 4 matrix");
    if (key == "active" && value != "\"true\"" && value != "\"false\"")
        throw std::invalid_argument("Active must be \"true\" or \"false\"");
}

bool Document::set(std::size_t index, const std::string &key, const std::string &rawValue) {
    return setMany(index, {{key, rawValue}});
}

bool Document::eraseField(std::size_t index, const std::string &key) {
    if (!validKey(key) || key == "name" || key == "type")
        throw std::invalid_argument("Expected an optional field");
    const auto range = ranges_.at(index);
    const Field *match = nullptr;
    for (const auto &field : nodes_[index].fields) if (field.key == key) {
        if (match) throw std::invalid_argument("Duplicate field " + key);
        match = &field;
    }
    if (!match) return false;
    const auto before = text_.substr(range.offset, range.length);
    const auto start = before.rfind('\n', match->offset);
    const auto end = before.find('\n', match->offset);
    if (start == std::string::npos || end == std::string::npos)
        throw std::logic_error("Missing field boundaries");
    commit(Edit{index, range.offset, before, before.substr(0, start+1) + before.substr(end+1)});
    return true;
}

bool Document::setMany(std::size_t index,
                       const std::vector<std::pair<std::string, std::string>> &changes) {
    auto edit = prepare(index, changes);
    if (edit.before == edit.after) return false;
    commit(std::move(edit));
    return true;
}

Document::Batch Document::prepareBatch(const std::vector<NodeEdit> &changes) const {
    Batch batch;
    batch.reserve(changes.size());
    std::unordered_set<std::size_t> indices;
    indices.reserve(changes.size());
    for (const auto &change : changes) {
        if (!indices.insert(change.index).second) throw std::invalid_argument("Duplicate node in edit");
        auto edit = prepare(change.index, change.fields);
        if (edit.before != edit.after) batch.push_back(std::move(edit));
    }
    std::sort(batch.begin(), batch.end(), [](const Edit &a, const Edit &b) { return a.index < b.index; });
    return batch;
}

std::size_t Document::appendAndSet(const std::string &block,const std::vector<NodeEdit> &changes) {
    commit(prepareBatch(changes), {}, prepareAppend({block}));
    return nodes_.size()-1;
}

bool Document::setBatch(const std::vector<NodeEdit> &changes, std::optional<NodeEdit> clone) {
    auto batch=prepareBatch(changes);
    if (batch.empty() && !clone) return false;
    Batch appended;
    if (clone) appended = prepareAppend({prepare(clone->index, clone->fields).after});
    commit(std::move(batch), {}, std::move(appended));
    return true;
}

Document::Edit Document::prepare(std::size_t index,
                                const std::vector<std::pair<std::string, std::string>> &changes) const {
    const auto range = ranges_.at(index);
    const auto &fields = nodes_[index].fields;
    auto before = text_.substr(range.offset, range.length);
    auto after = before;
    struct Replacement {
        std::size_t offset, length;
        View value;
    };
    std::vector<Replacement> replacements;
    std::unordered_set<View> keys;
    for (const auto &[key, rawValue] : changes) {
        if (!keys.insert(key).second) throw std::invalid_argument("Duplicate field " + key);
        validate(index, key, rawValue);
        const auto value = trim(rawValue);
        const auto it = std::find_if(fields.begin(), fields.end(),
                                     [wanted = View(key)](const Field &f) { return f.key == wanted; });
        if (it == fields.end()) {
            after.insert(after.rfind('}'), "    " + key + " = " + std::string(value) + newline(before));
        } else if (it->value != value) {
            replacements.push_back({it->offset, it->value.size(), value});
        }
    }
    // Work backwards so all byte offsets still refer to the original text.
    std::sort(replacements.begin(), replacements.end(),
              [](const Replacement &a, const Replacement &b) { return a.offset > b.offset; });
    for (const auto &r : replacements) after.replace(r.offset, r.length, r.value);
    return {index, range.offset, std::move(before), std::move(after)};
}

std::size_t Document::append(const std::string &block) {
    return appendBatch({block});
}

std::size_t Document::appendBatch(const std::vector<std::string> &blocks) {
    commit({}, {}, prepareAppend(blocks));
    return nodes_.size() - 1;
}

Document::Batch Document::prepareAppend(const std::vector<std::string> &blocks) const {
    if (blocks.empty()) throw std::invalid_argument("Expected a node block");
    const auto nl = newline(text_);
    Batch batch;
    batch.reserve(blocks.size());
    auto offset = text_.size();
    for (const auto &block : blocks) {
        std::string after = batch.empty() && text_.back() != '\n' ? nl + nl : nl;
        const auto begin = block.find_first_not_of("\r\n");
        if (begin == std::string::npos) throw std::invalid_argument("Expected a node block");
        after += block.substr(begin, block.find_last_not_of("\r\n") - begin + 1);
        after += nl;
        batch.push_back({nodes_.size() + batch.size(), offset, {}, std::move(after)});
        offset += batch.back().after.size();
    }
    return batch;
}

std::size_t Document::duplicate(std::size_t index) {
    const auto range = ranges_.at(index);
    const auto &node = nodes_[index];
    std::unordered_set<std::string> names;
    for (const auto &n : nodes_) names.insert(n.name);
    const auto base = node.name + "_copy";
    auto name = base;
    for (int n = 2; names.count(name); ++n) name = base + std::to_string(n);
    auto block = text_.substr(range.offset, range.length);
    for (const auto &field : node.fields)
        if (field.key == "name") block.replace(field.offset, field.value.size(), "\"" + name + "\"");
    return append(block);
}

void Document::erase(std::size_t index) {
    const auto range = ranges_.at(index);
    const auto &name = nodes_[index].name;
    Batch edits;
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        const auto &members = groups_[i].members;
        auto found = std::find(members.begin(), members.end(), name);
        if (found == members.end()) continue;
        auto updated = groups_[i];
        updated.members.erase(updated.members.begin() + (found - members.begin()));
        edits.push_back(groupEdit(i, updated));
    }
    commit({{index, range.offset, text_.substr(range.offset, range.length), {}}}, std::move(edits));
}

// Only the affected node is reparsed. Offsets within other nodes stay valid.
// Unedited parts of the file (including comments and line endings) stay verbatim.
void Document::applyOne(const Edit &edit, bool forward) {
    const auto &before = forward ? edit.before : edit.after;
    const auto &after = forward ? edit.after : edit.before;
    const auto index = edit.index;
    if (after.empty()) {
        nodes_.erase(nodes_.begin() + index);
        ranges_.erase(ranges_.begin() + index);
    } else {
        const auto start = after.find_first_not_of("\r\n");
        Node replacement = replacementNode(after, start);
        if (forward && (before.empty() || replacement.name != nodes_[index].name)) {
            for (const auto &node : nodes_)
                if (node.name == replacement.name)
                    throw std::invalid_argument("A node named " + node.name + " already exists");
        }
        if (before.empty()) {
            nodes_.insert(nodes_.begin() + index, Node{});
            ranges_.insert(ranges_.begin() + index, Range{});
        }
        nodes_[index] = std::move(replacement);
        ranges_[index] = {edit.offset + start, after.size() - start};
    }
    text_.replace(edit.offset, before.size(), after);
    for (auto i = index + !after.empty(); i < ranges_.size(); ++i)
        ranges_[i].offset = ranges_[i].offset - before.size() + after.size();
}

void Document::applyAppend(const Batch &batch, bool forward) {
    if (!forward) {
        text_.resize(batch.front().offset);
        ranges_.resize(batch.front().index);
        nodes_.resize(batch.front().index);
        return;
    }
    std::vector<Node> parsed;
    parsed.reserve(batch.size());
    std::unordered_set<View> names;
    for (const auto &edit : batch) {
        parsed.push_back(replacementNode(edit.after, edit.after.find_first_not_of("\r\n")));
        if (!names.insert(parsed.back().name).second)
            throw std::invalid_argument("A node named " + parsed.back().name + " already exists");
    }
    for (const auto &node : nodes_)
        if (names.count(node.name))
            throw std::invalid_argument("A node named " + node.name + " already exists");
    text_.reserve(batch.back().offset + batch.back().after.size());
    const auto count = nodes_.size() + batch.size();
    if (count > nodes_.capacity()) nodes_.reserve(std::max(count, nodes_.capacity() * 2));
    if (count > ranges_.capacity()) ranges_.reserve(std::max(count, ranges_.capacity() * 2));
    for (const auto &edit : batch) {
        const auto start = edit.after.find_first_not_of("\r\n");
        nodes_.push_back(std::move(parsed[edit.index - batch.front().index]));
        ranges_.push_back({edit.offset + start, edit.after.size() - start});
        text_.append(edit.after);
    }
}

void Document::apply(const Batch &batch, bool forward) {
    if (batch.size() == 1) return applyOne(batch.front(), forward);

    // Prepare the entire replacement before touching the document. Copy intervening
    // source bytes once rather than shifting the text and offsets per selected node.
    std::vector<Node> parsed;
    parsed.reserve(batch.size());
    std::string text;
    auto finalSize = text_.size();
    for (const auto &edit : batch)
        finalSize = finalSize - ranges_[edit.index].length + (forward ? edit.after : edit.before).size();
    text.reserve(finalSize);
    std::size_t copied = 0;
    std::unordered_set<View> renamed;
    for (const auto &edit : batch) {
        const auto &after = forward ? edit.after : edit.before;
        parsed.push_back(replacementNode(after, 0));
        const auto &name = parsed.back().name;
        if (forward && name != nodes_[edit.index].name && !renamed.insert(name).second)
            throw std::invalid_argument("A node named " + name + " already exists");
        const auto range = ranges_[edit.index];
        text.append(text_, copied, range.offset - copied);
        text.append(after);
        copied = range.offset + range.length;
    }
    if (!renamed.empty()) {
        for (const auto &node : nodes_)
            if (renamed.count(node.name))
                throw std::invalid_argument("A node named " + node.name + " already exists");
    }
    text.append(text_, copied);

    std::size_t j = 0, removed = 0, inserted = 0;
    for (auto i = batch.front().index; i < ranges_.size(); ++i) {
        auto &range = ranges_[i];
        range.offset = range.offset - removed + inserted;
        if (j < batch.size() && batch[j].index == i) {
            removed += range.length;
            range.length = (forward ? batch[j].after : batch[j].before).size();
            inserted += range.length;
            nodes_[i] = std::move(parsed[j++]);
        }
    }
    text_.swap(text);
}

void Document::commit(Edit edit) {
    Batch batch;
    batch.push_back(std::move(edit));
    commit(std::move(batch));
}

// Group comments precede scene nodes. Apply a set of header changes in one
// splice, even when deleting a node affects many overlapping groups.
void Document::applyGroups(const Batch &groups, bool forward) {
    const auto start = groups.front().offset;
    auto cursor = start;
    std::string replacement;
    for (const auto &edit : groups) {
        const auto &before = forward ? edit.before : edit.after;
        const auto &after = forward ? edit.after : edit.before;
        // On undo, the original offset belongs to the restored output.
        const auto gap = edit.offset - (forward ? cursor : start + replacement.size());
        replacement.append(text_, cursor, gap);
        replacement.append(after);
        cursor += gap + before.size();
    }
    const auto length = cursor - start;
    text_.replace(start, length, replacement);
    for (auto &range : ranges_) range.offset = range.offset - length + replacement.size();
    readGroups();
}

void Document::applyChange(const Change &change, bool forward) {
    // Node offsets refer to the original header, so restore it first on undo.
    if (!forward && !change.groups.empty()) applyGroups(change.groups, false);
    // Appended blocks use the original file length. Add them before changing
    // references and remove them only after restoring the previous references.
    if (forward && !change.appended.empty()) applyAppend(change.appended, true);
    if (!change.nodes.empty()) {
        try {
            apply(change.nodes, forward);
        } catch (...) {
            if (forward && !change.appended.empty()) applyAppend(change.appended, false);
            throw;
        }
        const auto &first = change.nodes.front();
        // Inserting or erasing the first node also moves the end of the
        // preamble, including the final newline in a comments-only file.
        if (first.index == 0 && (first.before.empty() || first.after.empty()) &&
            (!forward || change.groups.empty())) readGroups();
    }
    if (!forward && !change.appended.empty()) applyAppend(change.appended, false);
    if (!change.appended.empty() && change.appended.front().index == 0) readGroups();
    if (forward && !change.groups.empty()) applyGroups(change.groups, true);
}

void Document::commit(Batch batch, Batch groups, Batch appended) {
    if (cursor_ == history_.capacity()) history_.reserve(cursor_ ? cursor_ * 2 : 1);
    Change change{std::move(batch), std::move(groups), std::move(appended)};
    applyChange(change, true);
    history_.resize(cursor_);
    history_.push_back(std::move(change));
    ++cursor_;
}

bool Document::undo() {
    if (!canUndo()) return false;
    applyChange(history_[cursor_ - 1], false);
    --cursor_;
    return true;
}

bool Document::redo() {
    if (!canRedo()) return false;
    applyChange(history_[cursor_], true);
    ++cursor_;
    return true;
}

} // namespace studio
