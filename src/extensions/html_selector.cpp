#include "extensions/html_selector.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace pm {

namespace {
std::string to_lower(const std::string& s) {
    std::string r = s;
    for (size_t i = 0; i < r.size(); ++i) {
        r[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(r[i])));
    }
    return r;
}

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string decode_entities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i + 1);
            if (semi != std::string::npos && semi - i <= 10) {
                std::string ent = s.substr(i + 1, semi - i - 1);
                if (ent == "amp") { out.push_back('&'); i = semi; continue; }
                if (ent == "lt") { out.push_back('<'); i = semi; continue; }
                if (ent == "gt") { out.push_back('>'); i = semi; continue; }
                if (ent == "quot") { out.push_back('"'); i = semi; continue; }
                if (ent == "apos" || ent == "#39") { out.push_back('\''); i = semi; continue; }
                if (ent == "nbsp") { out.push_back(' '); i = semi; continue; }
                if (ent.size() > 1 && ent[0] == '#') {
                    int code = 0;
                    if (ent[1] == 'x' || ent[1] == 'X') {
                        code = static_cast<int>(std::strtol(ent.c_str() + 2, nullptr, 16));
                    } else {
                        code = std::atoi(ent.c_str() + 1);
                    }
                    if (code > 0 && code < 128) {
                        out.push_back(static_cast<char>(code));
                        i = semi;
                        continue;
                    }
                }
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

bool is_void_tag(const std::string& tag) {
    return tag == "area" || tag == "base" || tag == "br" || tag == "col" ||
           tag == "embed" || tag == "hr" || tag == "img" || tag == "input" ||
           tag == "link" || tag == "meta" || tag == "param" || tag == "source" ||
           tag == "track" || tag == "wbr";
}

struct SimpleSelector {
    std::string tag;
    std::string id;
    std::vector<std::string> classes;
    std::vector<std::pair<std::string, std::string>> attrs; // val empty -> presence check
    bool direct_child = false;
};

bool has_class(const HtmlNode& node, const std::string& cls) {
    std::string c = node.attr("class");
    if (c.empty()) return false;
    size_t i = 0;
    while (i < c.size()) {
        while (i < c.size() && std::isspace(static_cast<unsigned char>(c[i]))) ++i;
        size_t j = i;
        while (j < c.size() && !std::isspace(static_cast<unsigned char>(c[j]))) ++j;
        if (j > i && c.substr(i, j - i) == cls) return true;
        i = j;
    }
    return false;
}

bool matches_simple(const HtmlNode& node, const SimpleSelector& sel) {
    if (node.tag.empty()) return false;
    if (!sel.tag.empty() && sel.tag != "*" && node.tag != sel.tag) return false;
    if (!sel.id.empty() && node.attr("id") != sel.id) return false;
    for (size_t i = 0; i < sel.classes.size(); ++i) {
        if (!has_class(node, sel.classes[i])) return false;
    }
    for (size_t i = 0; i < sel.attrs.size(); ++i) {
        auto it = node.attrs.find(sel.attrs[i].first);
        if (it == node.attrs.end()) return false;
        if (!sel.attrs[i].second.empty() && it->second != sel.attrs[i].second) return false;
    }
    return true;
}

SimpleSelector parse_simple_selector(const std::string& tok) {
    SimpleSelector sel;
    size_t i = 0;
    while (i < tok.size()) {
        char c = tok[i];
        if (c == '#') {
            ++i;
            size_t j = i;
            while (j < tok.size() && tok[j] != '.' && tok[j] != '#' && tok[j] != '[') ++j;
            sel.id = tok.substr(i, j - i);
            i = j;
        } else if (c == '.') {
            ++i;
            size_t j = i;
            while (j < tok.size() && tok[j] != '.' && tok[j] != '#' && tok[j] != '[') ++j;
            sel.classes.push_back(tok.substr(i, j - i));
            i = j;
        } else if (c == '[') {
            size_t close = tok.find(']', i + 1);
            if (close == std::string::npos) break;
            std::string inner = trim(tok.substr(i + 1, close - i - 1));
            size_t eq = inner.find('=');
            if (eq == std::string::npos) {
                sel.attrs.push_back(std::make_pair(to_lower(trim(inner)), std::string()));
            } else {
                std::string k = to_lower(trim(inner.substr(0, eq)));
                std::string v = trim(inner.substr(eq + 1));
                if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') ||
                                      (v.front() == '\'' && v.back() == '\''))) {
                    v = v.substr(1, v.size() - 2);
                }
                sel.attrs.push_back(std::make_pair(k, v));
            }
            i = close + 1;
        } else {
            size_t j = i;
            while (j < tok.size() && tok[j] != '.' && tok[j] != '#' && tok[j] != '[') ++j;
            sel.tag = to_lower(tok.substr(i, j - i));
            i = j;
        }
    }
    return sel;
}

std::vector<SimpleSelector> parse_selector_chain(const std::string& css) {
    std::vector<SimpleSelector> chain;
    size_t i = 0;
    bool next_direct = false;
    while (i < css.size()) {
        while (i < css.size() && std::isspace(static_cast<unsigned char>(css[i]))) ++i;
        if (i >= css.size()) break;
        if (css[i] == '>') {
            next_direct = true;
            ++i;
            continue;
        }
        size_t j = i;
        bool in_bracket = false;
        while (j < css.size()) {
            if (css[j] == '[') in_bracket = true;
            else if (css[j] == ']') in_bracket = false;
            else if (!in_bracket && (std::isspace(static_cast<unsigned char>(css[j])) || css[j] == '>')) break;
            ++j;
        }
        std::string tok = css.substr(i, j - i);
        if (!tok.empty()) {
            SimpleSelector sel = parse_simple_selector(tok);
            sel.direct_child = next_direct;
            chain.push_back(sel);
            next_direct = false;
        }
        i = j;
    }
    return chain;
}

void collect_matching_recursive(const std::shared_ptr<HtmlNode>& node,
                                const SimpleSelector& sel,
                                bool direct_only,
                                std::vector<std::shared_ptr<HtmlNode>>& out) {
    for (size_t i = 0; i < node->children.size(); ++i) {
        const std::shared_ptr<HtmlNode>& ch = node->children[i];
        if (!ch->tag.empty()) {
            if (matches_simple(*ch, sel)) {
                out.push_back(ch);
            }
            if (!direct_only) {
                collect_matching_recursive(ch, sel, false, out);
            }
        }
    }
}

} // namespace

std::string HtmlNode::attr(const std::string& name) const {
    auto it = attrs.find(to_lower(name));
    if (it != attrs.end()) return it->second;
    return "";
}

std::string HtmlNode::inner_text() const {
    if (tag.empty()) return text;
    std::string out;
    for (size_t i = 0; i < children.size(); ++i) {
        std::string sub = children[i]->inner_text();
        if (!sub.empty()) {
            out += sub;
        }
    }
    return trim(out);
}

std::vector<std::shared_ptr<HtmlNode>> HtmlNode::select(const std::string& css) const {
    std::vector<SimpleSelector> chain = parse_selector_chain(css);
    if (chain.empty()) return std::vector<std::shared_ptr<HtmlNode>>();

    // Start from current node children
    std::vector<std::shared_ptr<HtmlNode>> current;
    auto self_dummy = std::make_shared<HtmlNode>(*this);
    current.push_back(self_dummy);

    for (size_t s = 0; s < chain.size(); ++s) {
        std::vector<std::shared_ptr<HtmlNode>> next;
        for (size_t n = 0; n < current.size(); ++n) {
            collect_matching_recursive(current[n], chain[s], chain[s].direct_child, next);
        }
        // Deduplicate preserving order
        std::vector<std::shared_ptr<HtmlNode>> uniq;
        for (size_t i = 0; i < next.size(); ++i) {
            bool dup = false;
            for (size_t j = 0; j < uniq.size(); ++j) {
                if (uniq[j].get() == next[i].get()) { dup = true; break; }
            }
            if (!dup) uniq.push_back(next[i]);
        }
        current.swap(uniq);
        if (current.empty()) break;
    }
    return current;
}

std::shared_ptr<HtmlNode> parse_html(const std::string& html) {
    auto root = std::make_shared<HtmlNode>();
    root->tag = "__root__";
    std::vector<std::shared_ptr<HtmlNode>> stack;
    stack.push_back(root);

    size_t i = 0;
    size_t n = html.size();
    while (i < n) {
        if (html[i] == '<') {
            // Comment
            if (i + 4 <= n && html.compare(i, 4, "<!--") == 0) {
                size_t end = html.find("-->", i + 4);
                i = (end == std::string::npos) ? n : (end + 3);
                continue;
            }
            // DOCTYPE / declaration
            if (i + 2 <= n && (html[i + 1] == '!' || html[i + 1] == '?')) {
                size_t end = html.find('>', i + 2);
                i = (end == std::string::npos) ? n : (end + 1);
                continue;
            }
            // Closing tag
            if (i + 2 <= n && html[i + 1] == '/') {
                size_t end = html.find('>', i + 2);
                if (end == std::string::npos) break;
                std::string tname = to_lower(trim(html.substr(i + 2, end - i - 2)));
                for (int k = static_cast<int>(stack.size()) - 1; k >= 1; --k) {
                    if (stack[static_cast<size_t>(k)]->tag == tname) {
                        stack.resize(static_cast<size_t>(k));
                        break;
                    }
                }
                i = end + 1;
                continue;
            }
            // Opening tag
            size_t j = i + 1;
            while (j < n && std::isspace(static_cast<unsigned char>(html[j]))) ++j;
            size_t tstart = j;
            while (j < n && !std::isspace(static_cast<unsigned char>(html[j])) &&
                   html[j] != '>' && html[j] != '/') ++j;
            std::string tname = to_lower(html.substr(tstart, j - tstart));
            if (tname.empty()) {
                ++i;
                continue;
            }
            auto node = std::make_shared<HtmlNode>();
            node->tag = tname;
            bool self_close = false;

            while (j < n) {
                while (j < n && std::isspace(static_cast<unsigned char>(html[j]))) ++j;
                if (j >= n) break;
                if (html[j] == '>') { ++j; break; }
                if (html[j] == '/') {
                    self_close = true;
                    ++j;
                    continue;
                }
                // Attribute name
                size_t astart = j;
                while (j < n && !std::isspace(static_cast<unsigned char>(html[j])) &&
                       html[j] != '=' && html[j] != '>' && html[j] != '/') ++j;
                std::string aname = to_lower(html.substr(astart, j - astart));
                while (j < n && std::isspace(static_cast<unsigned char>(html[j]))) ++j;
                std::string aval;
                if (j < n && html[j] == '=') {
                    ++j;
                    while (j < n && std::isspace(static_cast<unsigned char>(html[j]))) ++j;
                    if (j < n && (html[j] == '"' || html[j] == '\'')) {
                        char q = html[j++];
                        size_t vstart = j;
                        while (j < n && html[j] != q) ++j;
                        aval = decode_entities(html.substr(vstart, j - vstart));
                        if (j < n) ++j;
                    } else {
                        size_t vstart = j;
                        while (j < n && !std::isspace(static_cast<unsigned char>(html[j])) &&
                               html[j] != '>') ++j;
                        aval = decode_entities(html.substr(vstart, j - vstart));
                    }
                }
                if (!aname.empty()) node->attrs[aname] = aval;
            }

            stack.back()->children.push_back(node);
            if (tname == "script" || tname == "style") {
                std::string close_tag = "</" + tname;
                std::string low_tail = to_lower(html.substr(j, std::min<size_t>(n - j, 65536)));
                size_t pos = low_tail.find(close_tag);
                if (pos != std::string::npos) {
                    size_t gt = html.find('>', j + pos);
                    i = (gt == std::string::npos) ? n : (gt + 1);
                } else {
                    i = n;
                }
                continue;
            }
            if (!self_close && !is_void_tag(tname)) {
                stack.push_back(node);
            }
            i = j;
        } else {
            size_t next = html.find('<', i);
            std::string txt = html.substr(i, (next == std::string::npos) ? (n - i) : (next - i));
            std::string dec = decode_entities(txt);
            if (!trim(dec).empty()) {
                auto tnode = std::make_shared<HtmlNode>();
                tnode->text = dec;
                stack.back()->children.push_back(tnode);
            }
            i = (next == std::string::npos) ? n : next;
        }
    }
    return root;
}

} // namespace pm
