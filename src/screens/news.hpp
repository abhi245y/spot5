// spot5 - What's new: a page with a picture for each feature, and the release notes.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Comes up once after an update (Settings::news_seen) and from Settings > About. Context::news
// says which of the two is shown; the screen sets it to closed when the user is done.

#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "screens/screen.hpp"

namespace screens
{

// assets/release-notes.md: "# version", "## heading", "- item".
struct NoteLine
{
    enum class Kind
    {
        version,
        heading,
        item,
    };
    Kind kind = Kind::item;
    std::string text;
    bool operator==(const NoteLine &) const = default;
};
inline std::vector<NoteLine> read_notes(std::string_view text)
{
    std::vector<NoteLine> lines;
    while (!text.empty())
    {
        std::string_view line = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(text.size(), line.size() + 1));
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        if (line.starts_with("## "))
            lines.push_back({NoteLine::Kind::heading, std::string(line.substr(3))});
        else if (line.starts_with("# "))
            lines.push_back({NoteLine::Kind::version, std::string(line.substr(2))});
        else if (line.starts_with("- "))
            lines.push_back({NoteLine::Kind::item, std::string(line.substr(2))});
    }
    return lines;
}

std::unique_ptr<Screen> make_news(Context &context);

} // namespace screens
