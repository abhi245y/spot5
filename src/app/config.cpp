// spot5 - Where the app's files live, and its settings.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/config.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

#include <sys/stat.h>

#include "nlohmann/json.hpp"

namespace app
{

std::string read_file(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

namespace
{
constexpr const char *kKept[] = {"/cspot-creds.json", "/settings.json", "/searches.json", "/config.json"};
constexpr const char *kSettings = "/settings.json"; // kKept[1]: the only one the app writes by itself
constexpr const char *kRestoring = "/restoring"; // among the copies: the names of those not back yet
std::set<std::string> g_not_back; // the ones whose last try failed: their copies stay as they are

// Written beside and renamed over: a cut never leaves half a login.
bool copy_over(const std::string &path, const std::string &contents)
{
    std::ofstream file(path + ".tmp", std::ios::binary | std::ios::trunc);
    file << contents;
    file.close();
    return file && std::rename((path + ".tmp").c_str(), path.c_str()) == 0;
}

bool mark_not_back(const std::string &copies, const std::set<std::string> &names)
{
    std::string text;
    for (const std::string &name : names)
        text += name + "\n";
    return text.empty() ? std::remove((copies + kRestoring).c_str()) == 0 : copy_over(copies + kRestoring, text);
}
} // namespace

bool write_file(const std::string &path, const std::string &contents)
{
    if (path == paths::kCredentials || path == paths::kSearches)
    {
        if (!copy_over(path, contents))
            return false;
        keep_copies();
        return true;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << contents;
    file.close(); // a full disk may only show here
    return static_cast<bool>(file);
}

void keep_copies(const std::string &from, const std::string &to)
{
    static std::mutex lock; // the login is saved on another thread than the settings
    std::scoped_lock guard(lock);
    mkdir(to.c_str(), 0700);
    for (const std::string name : kKept)
    {
        const std::string now = read_file(from + name), kept = read_file(to + name);
        if (g_not_back.contains(name))
        {
            if (now.empty() || name == kSettings) // settings: only the defaults, saved since
                continue;
            g_not_back.erase(name); // the user made a new one, a new login say: that counts
            mark_not_back(to, g_not_back);
        }
        if (now.empty() && !kept.empty())
            std::remove((to + name).c_str());
        else if (now != kept && !copy_over(to + name, now))
            std::printf("[APP] note: no copy of %s\n", name.c_str() + 1);
    }
}

void restore_copies(const std::string &from, const std::string &to)
{
    const bool fresh = read_file(to + kKept[0]).empty() && read_file(to + kSettings).empty();
    const std::string left = "\n" + read_file(from + kRestoring);
    g_not_back.clear();
    for (const std::string name : kKept)
        if ((fresh || left.find("\n" + name + "\n") != std::string::npos) && !read_file(from + name).empty() &&
            (name == kSettings || read_file(to + name).empty()))
            g_not_back.insert(name);
    if (g_not_back.empty() && left.size() == 1)
        return;
    // Without the mark it goes on: a cut now is far less likely than a login that is not put back.
    mark_not_back(from, g_not_back);
    for (const std::string name : std::set<std::string>(g_not_back))
    {
        const bool back = copy_over(to + name, read_file(from + name));
        if (back)
            g_not_back.erase(name);
        std::printf("[APP] %s %s\n", back ? "put back" : "could not put back", name.c_str() + 1);
    }
    mark_not_back(from, g_not_back);
}

bool load_config(Config &config, std::string &error)
{
    std::string text = read_file(paths::kConfig);
    if (text.empty())
        return true; // no file: the defaults
    auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object() ||
        (json.contains("client_id") && (!json["client_id"].is_string() || json["client_id"].get<std::string>().empty())))
    {
        error = paths::kConfig + " is invalid (\"client_id\" must be a non-empty string)";
        return false;
    }
    config.client_id = json.value("client_id", config.client_id);
    return true;
}

screens::Settings load_settings(const std::string &path, const std::string &default_device_name)
{
    // mDNS service instance labels are capped at 63 UTF-8 bytes (RFC 1035 / mdnssvc).
    auto cap_device_name = [](std::string value) {
        if (value.size() > 63)
        {
            std::size_t cut = 63;
            while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80)
                --cut;
            value.resize(cut);
        }
        return value;
    };
    const std::string capped_default = cap_device_name(default_device_name);
    const std::string fallback_name = !capped_default.empty() ? capped_default : "PS5";
    screens::Settings settings;
    settings.device_name = fallback_name;
    auto json = nlohmann::json::parse(read_file(path), nullptr, false);
    if (json.is_discarded() || !json.is_object())
    {
        settings.news_seen = screens::kNews; // the first start: nothing is new to this user
        return settings;
    }
    // A member of the wrong type keeps its default.
    const auto read = [&json](const char *key, auto &value) {
        using Value = std::remove_reference_t<decltype(value)>;
        const auto found = json.find(key);
        if (found == json.end())
            return;
        if constexpr (std::is_same_v<Value, bool>)
            value = found->is_boolean() ? found->template get<bool>() : value;
        else if constexpr (std::is_same_v<Value, int>)
            value = found->is_number_integer() ? static_cast<int>(std::clamp<std::int64_t>(found->template get<std::int64_t>(), -1, 99)) : value;
        else
            value = found->is_string() ? found->template get<std::string>() : value;
    };
    read("quality", settings.quality);
    read("volume", settings.volume);
    read("phone_volume", settings.phone_volume);
    read("background", settings.background);
    read("card", settings.card);
    read("lyrics", settings.lyrics);
    read("canvas", settings.canvas);
    read("share", settings.share);
    read("repeat", settings.repeat);
    std::string saved_name;
    read("device_name", saved_name);
    const bool has_custom_flag = json.contains("device_name_custom") && json["device_name_custom"].is_boolean();
    if (has_custom_flag)
        settings.device_name_custom = json["device_name_custom"].get<bool>();
    else if (!saved_name.empty() && saved_name.size() <= 63 && saved_name != "PS5")
        settings.device_name_custom = true; // legacy settings.json with a user-chosen name
    if (settings.device_name_custom && !saved_name.empty() && saved_name.size() <= 63)
        settings.device_name = std::move(saved_name);
    else
    {
        settings.device_name = fallback_name;
        settings.device_name_custom = false;
    }
    read("reduced_motion", settings.reduced_motion);
    read("resolution", settings.resolution);
    read("timezone", settings.timezone);
    read("song_menu", settings.song_menu);
    settings.quality = std::clamp(settings.quality, 0, 3);
    settings.volume = std::clamp(settings.volume, 0, 10);
    settings.resolution = std::clamp(settings.resolution, 0, 2);
    if (settings.timezone.size() > 64)
        settings.timezone.clear(); // not a zone name: back to Automatic
    settings.song_menu = std::clamp(settings.song_menu, 0, 1);
    read("updates", settings.updates);
    read("starts", settings.starts);
    read("minutes", settings.minutes);
    read("star_asked", settings.star_asked);
    read("update_skipped", settings.update_skipped);
    read("news_seen", settings.news_seen);
    settings.updates = std::clamp(settings.updates, 0, 2);
    settings.starts = std::clamp(settings.starts, 0, 99);
    settings.minutes = std::clamp(settings.minutes, 0, 30);
    if (settings.update_skipped.size() > 32)
        settings.update_skipped.clear();
    return settings;
}

int clamp_quality(int quality, bool lossless_capable)
{
    return std::clamp(quality, 0, lossless_capable ? 3 : 2);
}

bool save_settings(const screens::Settings &settings)
{
    const nlohmann::json json = {{"quality", settings.quality},
                                 {"volume", settings.volume},
                                 {"phone_volume", settings.phone_volume},
                                 {"background", settings.background},
                                 {"card", settings.card},
                                 {"lyrics", settings.lyrics},
                                 {"canvas", settings.canvas},
                                 {"share", settings.share},
                                 {"repeat", settings.repeat},
                                 {"device_name", settings.device_name},
                                 {"device_name_custom", settings.device_name_custom},
                                 {"reduced_motion", settings.reduced_motion},
                                 {"resolution", settings.resolution},
                                 {"timezone", settings.timezone},
                                 {"song_menu", settings.song_menu},
                                 {"updates", settings.updates},
                                 {"starts", settings.starts},
                                 {"minutes", settings.minutes},
                                 {"star_asked", settings.star_asked},
                                 {"update_skipped", settings.update_skipped},
                                 {"news_seen", settings.news_seen}};
    const std::string temporary = paths::kSettings + ".tmp";
    const bool saved = write_file(temporary, json.dump(2)) && std::rename(temporary.c_str(), paths::kSettings.c_str()) == 0;
    keep_copies();
    return saved;
}

} // namespace app
