#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pm {

struct HtmlNode {
    std::string tag; // lowercase tag name, empty for text node
    std::string text;
    std::map<std::string, std::string> attrs;
    std::vector<std::shared_ptr<HtmlNode>> children;

    std::string attr(const std::string& name) const;
    std::string inner_text() const;
    std::vector<std::shared_ptr<HtmlNode>> select(const std::string& css) const;
};

// Parses HTML string into a lightweight DOM tree
std::shared_ptr<HtmlNode> parse_html(const std::string& html);

} // namespace pm
