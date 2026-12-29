#include "Document.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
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
} // namespace

std::string Node::get(const std::string &key, const std::string &fallback) const {
    for (const auto &field : fields) if (field.key == key) return field.value;
    return fallback;
}

bool Node::active() const {
    return get("active") != "\"false\"";
}

Document Document::parse(const std::string &text) {
    std::size_t pos = 0;
    if (line(text, pos) != "#vxR scene" || line(text, pos) != "#format ascii 1.0")
        throw std::invalid_argument("Expected a vxR ASCII 1.0 scene");
    Document doc;
    doc.text_ = text;
    while (pos < text.size()) {
        const auto start = pos;
        if (comment(line(text, pos))) continue;
        pos = start;
        doc.nodes_.push_back(readNode(text, pos));
        doc.ranges_.push_back({start, pos - start});
    }
    return doc;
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

bool Document::setMany(std::size_t index,
                       const std::vector<std::pair<std::string, std::string>> &changes) {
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
    if (after == before) return false;
    commit({index, range.offset, std::move(before), std::move(after)});
    return true;
}

std::size_t Document::append(const std::string &block) {
    const auto nl = newline(text_);
    std::string after = text_.back() == '\n' ? nl : nl + nl;
    const auto begin = block.find_first_not_of("\r\n");
    if (begin == std::string::npos) throw std::invalid_argument("Expected a node block");
    after += block.substr(begin, block.find_last_not_of("\r\n") - begin + 1);
    after += nl;
    commit({nodes_.size(), text_.size(), {}, std::move(after)});
    return nodes_.size() - 1;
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
    commit({index, range.offset, text_.substr(range.offset, range.length), {}});
}

// Only the affected node is reparsed. Offsets within other nodes stay valid.
// Unedited parts of the file (including comments and line endings) stay verbatim.
void Document::apply(const Edit &edit, bool forward) {
    const auto &before = forward ? edit.before : edit.after;
    const auto &after = forward ? edit.after : edit.before;
    const auto index = edit.index;
    if (after.empty()) {
        nodes_.erase(nodes_.begin() + index);
        ranges_.erase(ranges_.begin() + index);
    } else {
        const auto start = after.find_first_not_of("\r\n");
        if (start == std::string::npos) throw std::invalid_argument("Expected a node block");
        auto pos = start;
        Node replacement = readNode(after, pos);
        if (pos != after.size()) throw std::invalid_argument("Expected exactly one node block");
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
        ranges_[index] = {edit.offset + start, pos - start};
    }
    text_.replace(edit.offset, before.size(), after);
    for (auto i = index + !after.empty(); i < ranges_.size(); ++i)
        ranges_[i].offset = ranges_[i].offset - before.size() + after.size();
}

void Document::commit(Edit edit) {
    apply(edit, true);
    history_.resize(cursor_);
    history_.push_back(std::move(edit));
    ++cursor_;
}

bool Document::undo() {
    if (!canUndo()) return false;
    apply(history_[cursor_ - 1], false);
    --cursor_;
    return true;
}

bool Document::redo() {
    if (!canRedo()) return false;
    apply(history_[cursor_], true);
    ++cursor_;
    return true;
}

} // namespace studio
