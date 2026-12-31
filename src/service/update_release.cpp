// spot5 - What GitHub offers, and what the updater's two halves tell each other.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/update_release.hpp"

#include <array>
#include <cstdio>
#include <optional>

#include "nlohmann/json.hpp"

namespace update
{

namespace
{

// Three numbers with dots between, nothing else: releases here have no suffixes.
std::optional<std::array<long, 3>> parse(std::string_view v)
{
    std::array<long, 3> numbers{};
    std::size_t at = 0;
    for (int i = 0; i < 3; ++i)
    {
        std::size_t digits = 0;
        for (; at < v.size() && v[at] >= '0' && v[at] <= '9' && digits < 7; ++at, ++digits)
            numbers[static_cast<std::size_t>(i)] = numbers[static_cast<std::size_t>(i)] * 10 + (v[at] - '0');
        if (digits == 0 || (i < 2 && (at >= v.size() || v[at++] != '.')))
            return std::nullopt;
    }
    if (at != v.size())
        return std::nullopt;
    return numbers;
}

std::string string_of(const nlohmann::json &from, const char *key)
{
    const auto found = from.find(key);
    return found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

} // namespace

bool version_ok(std::string_view v)
{
    return parse(v).has_value();
}

int version_cmp(std::string_view a, std::string_view b)
{
    const auto x = parse(a), y = parse(b);
    if (!x || !y || *x == *y)
        return 0;
    return *x > *y ? 1 : -1;
}

std::string version_of_content(const std::string &content_version)
{
    int major = 0, minor = 0, patch = 0;
    if (std::sscanf(content_version.c_str(), "%2d.%3d.%3d", &major, &minor, &patch) != 3)
        return {};
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

bool github_url(const std::string &url, std::string &host, std::string &path)
{
    constexpr std::string_view kScheme = "https://";
    if (url.size() > 4096 || url.rfind(kScheme, 0) != 0)
        return false;
    for (const char c : url) // nothing that could end the request line or a header
        if (static_cast<unsigned char>(c) <= ' ' || c == 0x7f)
            return false;
    const std::size_t slash = url.find('/', kScheme.size());
    if (slash == std::string::npos)
        return false;
    host = url.substr(kScheme.size(), slash - kScheme.size());
    path = url.substr(slash);
    return host == "api.github.com" || host == "github.com" || host == "objects.githubusercontent.com" ||
           host == "release-assets.githubusercontent.com";
}

std::vector<std::string> plain_notes(std::string_view markdown)
{
    constexpr std::size_t kLines = 6, kLength = 120;
    std::vector<std::string> notes;
    for (std::size_t start = 0; start < markdown.size() && notes.size() < kLines;)
    {
        std::size_t end = markdown.find('\n', start);
        if (end == std::string_view::npos)
            end = markdown.size();
        std::string_view line = markdown.substr(start, end - start);
        start = end + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        // Headings say "What's new" again; rules and code fences say nothing.
        if (line.empty() || line.front() == '#' || line.rfind("```", 0) == 0 || line.rfind("---", 0) == 0 ||
            line.rfind("<!--", 0) == 0)
            continue;
        while (!line.empty() && (line.front() == '-' || line.front() == '*' || line.front() == '+' ||
                                 line.front() == '>' || line.front() == ' '))
            line.remove_prefix(1);
        std::string plain;
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            const char c = line[i];
            if (line.substr(i).rfind("http://", 0) == 0 || line.substr(i).rfind("https://", 0) == 0)
            {
                while (i + 1 < line.size() && line[i + 1] != ' ' && line[i + 1] != ')')
                    ++i;
                continue;
            }
            if (c == '*' || c == '`' || c == '[' || c == '!' || (c == '_' && i + 1 < line.size() && line[i + 1] == '_'))
                continue;
            if (c == '_' && i > 0 && line[i - 1] == '_')
                continue;
            if (c == ']') // a link's address goes, its words stay
            {
                if (i + 1 < line.size() && line[i + 1] == '(')
                {
                    const std::size_t close = line.find(')', i + 2);
                    i = close == std::string_view::npos ? line.size() : close;
                }
                continue;
            }
            plain += static_cast<unsigned char>(c) < ' ' ? ' ' : c;
        }
        // Empty brackets are what is left of a bare link.
        for (std::size_t at; (at = plain.find("()")) != std::string::npos;)
            plain.erase(at, 2);
        while (!plain.empty() && plain.back() == ' ')
            plain.pop_back();
        std::size_t characters = 0, cut = 0;
        while (cut < plain.size() && characters < kLength)
        {
            ++cut;
            while (cut < plain.size() && (static_cast<unsigned char>(plain[cut]) & 0xC0) == 0x80)
                ++cut;
            ++characters;
        }
        plain.resize(cut);
        if (!plain.empty())
            notes.push_back(std::move(plain));
    }
    return notes;
}

bool newest_release(const std::string &json, const std::string &installed, Release &out)
{
    out = {};
    const auto list = nlohmann::json::parse(json, nullptr, false);
    if (!list.is_array())
        return false;
    for (const auto &item : list)
    {
        if (!item.is_object() || item.value("draft", nlohmann::json(true)) != false ||
            item.value("prerelease", nlohmann::json(true)) != false)
            continue;
        const std::string tag = string_of(item, "tag_name");
        if (tag.size() < 2 || tag[0] != 'v' || version_cmp(tag.substr(1), installed) <= 0 ||
            (!out.version.empty() && version_cmp(tag.substr(1), out.version) <= 0))
            continue;
        Release release;
        release.version = tag.substr(1);
        const auto assets = item.find("assets");
        if (assets == item.end() || !assets->is_array())
            continue;
        for (const auto &asset : *assets)
        {
            if (!asset.is_object())
                continue;
            const std::string name = string_of(asset, "name"), url = string_of(asset, "browser_download_url");
            std::string host, path;
            if (!github_url(url, host, path))
                continue;
            if (name == kManifest)
                release.manifest_url = url;
            else if (name == kSignature)
                release.signature_url = url;
            else if (name == kZip)
            {
                release.zip_url = url;
                const auto size = asset.find("size");
                release.size = size != asset.end() && size->is_number_unsigned() ? size->get<std::uint64_t>() : 0;
            }
        }
        if (release.manifest_url.empty() || release.signature_url.empty() || release.zip_url.empty())
            continue;
        release.notes = plain_notes(string_of(item, "body"));
        out = std::move(release);
    }
    return true;
}

} // namespace update
