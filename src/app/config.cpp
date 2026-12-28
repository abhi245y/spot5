// spot5 - Where the app's files live, and its settings.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/config.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>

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

bool write_file(const std::string &path, const std::string &contents)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << contents;
    return static_cast<bool>(file);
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

screens::Settings load_settings(const std::string &path)
{
    screens::Settings settings;
    auto json = nlohmann::json::parse(read_file(path), nullptr, false);
    if (json.is_discarded() || !json.is_object())
        return settings;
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
    read("device_name", settings.device_name);
    read("reduced_motion", settings.reduced_motion);
    read("resolution", settings.resolution);
    read("timezone", settings.timezone);
    read("song_menu", settings.song_menu);
    settings.quality = std::clamp(settings.quality, 0, 2);
    settings.volume = std::clamp(settings.volume, 0, 10);
    if (settings.device_name.empty() || settings.device_name.size() > 64)
        settings.device_name = "PS5";
    settings.resolution = std::clamp(settings.resolution, 0, 2);
    if (settings.timezone.size() > 64)
        settings.timezone.clear(); // not a zone name: back to Automatic
    settings.song_menu = std::clamp(settings.song_menu, 0, 1);
    return settings;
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
                                 {"reduced_motion", settings.reduced_motion},
                                 {"resolution", settings.resolution},
                                 {"timezone", settings.timezone},
                                 {"song_menu", settings.song_menu}};
    const std::string temporary = paths::kSettings + ".tmp";
    return write_file(temporary, json.dump(2)) &&
           std::rename(temporary.c_str(), paths::kSettings.c_str()) == 0;
}

} // namespace app
