// spot5 - Pages fetched from Spotify, kept on the PS5 for each user.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/page_store.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

#include <dirent.h>
#include <sys/stat.h>

#include "service/reply_json.hpp"

namespace service
{

using nlohmann::json;

namespace
{

constexpr std::int64_t kMinute = 60 * 1000, kDay = 24 * 60 * kMinute;
constexpr std::int64_t kKeep = 180 * kDay;
constexpr std::int64_t kAlbumFresh = 30 * kDay; // an album's songs do not change as a playlist's do

struct Rule
{
    const char *name;
    std::int64_t fresh_ms; // asked again after this
    std::int64_t keep_ms;  // not used at all after this
};
constexpr Rule kRules[] = {
    // in the order of PageStore::Kind
    {"tracks", 10 * kMinute, kKeep},
    {"row", 30 * kDay, kKeep},
    {"artist", kDay, kKeep},
    {"lyrics", 90 * kDay, kKeep},
};

constexpr std::size_t kMaxRows = 20000;
constexpr std::size_t kMaxFiles = 2000;
constexpr std::uint64_t kMaxBytes = 64 << 20;
constexpr off_t kMaxFile = 24 << 20; // rows.json with kMaxRows is about 10 MB
constexpr int kTrimEvery = 50; // writes
constexpr std::int64_t kRowsEveryMs = 30 * 1000;
constexpr const char *kRowsFile = "rows.json";

const Rule &rule_of(PageStore::Kind kind)
{
    return kRules[static_cast<int>(kind)];
}

// FNV-1a, 64 bit: names files and the user's folder.
std::string hash_name(const std::string &text)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (char c : text)
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
    char name[24];
    std::snprintf(name, sizeof(name), "%016llx", static_cast<unsigned long long>(hash));
    return name;
}

std::string file_name(PageStore::Kind kind, const std::string &key)
{
    return hash_name(std::string(rule_of(kind).name) + " " + key) + ".json";
}

// Nothing when it is larger than this app ever writes.
std::string read(const std::string &path)
{
    struct stat info{};
    if (stat(path.c_str(), &info) != 0 || info.st_size > kMaxFile)
        return {};
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string dump(const json &value)
{
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::vector<std::string> names_in(const std::string &dir)
{
    std::vector<std::string> names;
    if (DIR *folder = opendir(dir.c_str()))
    {
        while (const dirent *entry = readdir(folder))
            if (entry->d_name[0] != '.')
                names.push_back(entry->d_name);
        closedir(folder);
    }
    return names;
}

void empty_folder(const std::string &dir)
{
    for (const std::string &name : names_in(dir))
        std::remove((dir + "/" + name).c_str());
}

// Reading counts as use: writing the first byte back moves the file's time.
void touch(const std::string &path)
{
    if (std::FILE *file = std::fopen(path.c_str(), "r+b"))
    {
        const int first = std::fgetc(file);
        if (first != EOF && std::fseek(file, 0, SEEK_SET) == 0)
            std::fputc(first, file);
        std::fclose(file);
    }
}

} // namespace

PageStore::PageStore(const std::string &root, const std::string &username, Clock clock)
    : dir_(root + "/" + hash_name(username)), clock_(std::move(clock))
{
    for (std::size_t slash = dir_.find('/', 1); slash != std::string::npos; slash = dir_.find('/', slash + 1))
        mkdir(dir_.substr(0, slash).c_str(), 0777); // 0777 so FTP can clear it
    mkdir(dir_.c_str(), 0777);
    load_rows();
    trim();
}

PageStore::~PageStore()
{
    if (rows_changed_ || rows_read_)
        write_rows();
}

std::string PageStore::file_of(Kind kind, const std::string &key) const
{
    return dir_ + "/" + file_name(kind, key);
}

std::optional<PageStore::Found> PageStore::get(Kind kind, const std::string &key)
{
    try
    {
        const Rule &rule = rule_of(kind);
        Found found;
        std::int64_t fetched = 0;
        Row *row = nullptr;
        std::string file;
        if (kind == Kind::row)
        {
            const auto at = rows_.find(key);
            if (at == rows_.end())
                return std::nullopt;
            row = &at->second;
            fetched = row->fetched;
            found.body = parse_reply(row->body);
        }
        else
        {
            file = file_of(kind, key);
            const json doc = parse_reply(read(file));
            if (!doc.is_object() || doc.at("v") != 1 || doc.at("kind") != rule.name || doc.at("key") != key ||
                !doc.at("fetched").is_number_integer())
                return std::nullopt;
            fetched = doc.at("fetched").get<std::int64_t>();
            found.body = doc.at("body");
        }
        if (!found.body.is_object())
            return std::nullopt;
        const std::int64_t now = clock_(), age = now - fetched;
        if (age >= rule.keep_ms)
            return std::nullopt;
        const bool album = kind == Kind::tracks && key.rfind("spotify:album:", 0) == 0;
        found.fresh = age >= 0 && age < (album ? kAlbumFresh : rule.fresh_ms); // from the future: a wrong clock
        found.age_ms = std::max<std::int64_t>(age, 0);
        if (row)
        {
            row->used = now;
            rows_read_ = true;
        }
        else
            touch(file);
        return found;
    }
    catch (const std::exception &)
    {
        return std::nullopt;
    }
}

void PageStore::put(Kind kind, const std::string &key, const json &body)
{
    try
    {
        const std::int64_t now = clock_();
        if (kind == Kind::row)
        {
            rows_[key] = {now, now, dump(body)};
            rows_changed_ = true;
            if (rows_.size() > kMaxRows)
                trim_rows();
            return;
        }
        const json doc = {{"v", 1}, {"kind", rule_of(kind).name}, {"key", key}, {"fetched", now}, {"body", body}};
        if (write(file_of(kind, key), dump(doc)) && ++writes_ >= kTrimEvery)
            trim();
    }
    catch (const std::exception &)
    {
    }
}

void PageStore::drop(Kind kind, const std::string &key)
{
    if (kind == Kind::row)
        rows_changed_ = rows_.erase(key) > 0 || rows_changed_;
    else
        std::remove(file_of(kind, key).c_str());
}

void PageStore::clear()
{
    rows_.clear();
    rows_changed_ = rows_read_ = false;
    empty_folder(dir_);
}

void PageStore::erase(const std::string &root, const std::string &username)
{
    empty_folder(root + "/" + hash_name(username));
}

void PageStore::forget_list(const std::string &root, const std::string &username, const std::string &key)
{
    std::remove((root + "/" + hash_name(username) + "/" + file_name(Kind::tracks, key)).c_str());
}

// To a temporary file first, so a cut leaves the old one.
bool PageStore::write(const std::string &path, const std::string &text)
{
    const std::string temporary = path + ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text;
    file.close(); // a full disk may only show here
    if (file && std::rename(temporary.c_str(), path.c_str()) == 0)
        return true;
    std::remove(temporary.c_str());
    if (!std::exchange(told_, true))
        std::printf("[STORE] note: could not write to %s\n", dir_.c_str());
    return false;
}

void PageStore::load_rows()
{
    const json doc = parse_reply(read(dir_ + "/" + kRowsFile));
    if (!doc.is_object() || !doc.contains("v") || doc["v"] != 1 || !doc.contains("rows") || !doc["rows"].is_object())
        return;
    for (const auto &[uri, entry] : doc["rows"].items())
    {
        if (rows_.size() >= kMaxRows || !entry.is_array() || entry.size() != 3 || !entry[0].is_number_integer() ||
            !entry[1].is_number_integer() || !entry[2].is_object())
            continue;
        rows_[uri] = {entry[0].get<std::int64_t>(), entry[1].get<std::int64_t>(), dump(entry[2])};
    }
}

// {"v":1,"rows":{uri:[fetched,used,body]}}, put together as text: the bodies are JSON already.
void PageStore::write_rows()
{
    std::string text = R"({"v":1,"rows":{)";
    for (const auto &[uri, row] : rows_)
    {
        if (text.back() != '{')
            text += ',';
        text += dump(uri) + ":[" + std::to_string(row.fetched) + "," + std::to_string(row.used) + "," + row.body + "]";
    }
    text += "}}";
    rows_written_ms_ = clock_();
    if (write(dir_ + "/" + kRowsFile, text))
        rows_changed_ = rows_read_ = false;
}

void PageStore::tick()
{
    const std::int64_t now = clock_();
    if (rows_changed_ && (now < rows_written_ms_ || now - rows_written_ms_ >= kRowsEveryMs))
        write_rows();
}

// The tenth that was not used for the longest goes: looking for it takes a walk through all.
void PageStore::trim_rows()
{
    std::vector<std::pair<std::int64_t, std::string>> used;
    used.reserve(rows_.size());
    for (const auto &[uri, row] : rows_)
        used.emplace_back(row.used, uri);
    const auto end = used.begin() + kMaxRows / 10;
    std::nth_element(used.begin(), end, used.end());
    for (auto at = used.begin(); at != end; ++at)
        rows_.erase(at->second);
}

// Page files over the limit go, the longest unused first. Half-written ones too.
void PageStore::trim()
{
    writes_ = 0;
    struct File
    {
        std::int64_t used;
        std::uint64_t size;
        std::string path;
    };
    std::vector<File> files;
    std::uint64_t total = 0;
    for (const std::string &name : names_in(dir_))
    {
        const std::string path = dir_ + "/" + name;
        struct stat info{};
        if (name.ends_with(".tmp"))
            std::remove(path.c_str());
        else if (name != kRowsFile && stat(path.c_str(), &info) == 0)
        {
            files.push_back({info.st_mtime, static_cast<std::uint64_t>(info.st_size), path});
            total += static_cast<std::uint64_t>(info.st_size);
        }
    }
    std::sort(files.begin(), files.end(), [](const File &a, const File &b) { return a.used < b.used; });
    std::size_t left = files.size();
    for (const File &file : files)
    {
        if (left <= kMaxFiles && total <= kMaxBytes)
            break;
        std::remove(file.path.c_str());
        --left;
        total -= file.size;
    }
}

namespace pages
{

namespace
{

json card_json(const screens::Card &card)
{
    return {{"uri", card.uri},         {"title", card.title}, {"subtitle", card.subtitle},
            {"description", card.description}, {"image", card.image}, {"image_large", card.image_large},
            {"wide", card.wide},       {"round", card.round}};
}

screens::Card card_of(const json &j)
{
    screens::Card card;
    j.at("uri").get_to(card.uri);
    j.at("title").get_to(card.title);
    j.at("subtitle").get_to(card.subtitle);
    j.at("description").get_to(card.description);
    j.at("image").get_to(card.image);
    j.at("image_large").get_to(card.image_large);
    j.at("wide").get_to(card.wide);
    j.at("round").get_to(card.round);
    return card;
}

json cards_json(const std::vector<screens::Card> &cards)
{
    json all = json::array();
    for (const screens::Card &card : cards)
        all.push_back(card_json(card));
    return all;
}

std::vector<screens::Card> cards_of(const json &j)
{
    std::vector<screens::Card> cards;
    for (const json &card : j)
        cards.push_back(card_of(card));
    return cards;
}

screens::TrackRow row_of(const json &j)
{
    screens::TrackRow row;
    j.at("uri").get_to(row.uri);
    j.at("title").get_to(row.title);
    j.at("artists").get_to(row.artists);
    j.at("album").get_to(row.album);
    j.at("ms").get_to(row.duration_ms);
    j.at("image").get_to(row.image);
    j.at("album_uri").get_to(row.album_uri);
    row.artist_cards = cards_of(j.at("artist_cards"));
    return row;
}

// `fill` throws on a missing member or a wrong type.
template <typename Fill> bool guarded(Fill fill)
{
    try
    {
        fill();
        return true;
    }
    catch (const json::exception &)
    {
        return false;
    }
}

} // namespace

json encode(const std::vector<std::string> &tracks)
{
    return {{"tracks", tracks}};
}

bool decode(const json &body, std::vector<std::string> &tracks)
{
    return guarded([&] { body.at("tracks").get_to(tracks); }) && !tracks.empty();
}

json encode(const screens::TrackRow &row)
{
    return {{"uri", row.uri},     {"title", row.title},         {"artists", row.artists},
            {"album", row.album}, {"ms", row.duration_ms},      {"image", row.image},
            {"album_uri", row.album_uri}, {"artist_cards", cards_json(row.artist_cards)}};
}

bool decode(const json &body, screens::TrackRow &row)
{
    return guarded([&] { row = row_of(body); });
}

json encode(const screens::ArtistPage &page)
{
    json top = json::array();
    for (const screens::TrackRow &row : page.top)
        top.push_back(encode(row));
    return {{"card", card_json(page.card)}, {"listeners", page.listeners},     {"biography", page.biography},
            {"top", top},                   {"albums", cards_json(page.albums)}, {"singles", cards_json(page.singles)}};
}

bool decode(const json &body, screens::ArtistPage &page)
{
    return guarded([&] {
        screens::ArtistPage read;
        read.card = card_of(body.at("card"));
        body.at("listeners").get_to(read.listeners);
        body.at("biography").get_to(read.biography);
        for (const json &row : body.at("top"))
            read.top.push_back(row_of(row));
        read.albums = cards_of(body.at("albums"));
        read.singles = cards_of(body.at("singles"));
        read.loading = false;
        page = std::move(read);
    });
}

json encode(const screens::Lyrics &lyrics)
{
    json lines = json::array();
    for (const screens::Lyrics::Line &line : lyrics.lines)
        lines.push_back({line.at_ms, line.text});
    return {{"synced", lyrics.synced}, {"source", lyrics.source}, {"lines", lines}};
}

bool decode(const json &body, screens::Lyrics &lyrics)
{
    return guarded([&] {
        screens::Lyrics read;
        body.at("synced").get_to(read.synced);
        body.at("source").get_to(read.source);
        for (const json &line : body.at("lines"))
            read.lines.push_back({line.at(0).get<std::uint32_t>(), line.at(1).get<std::string>()});
        read.loading = false;
        read.uri = lyrics.uri;
        lyrics = std::move(read);
    }) && !lyrics.lines.empty();
}

} // namespace pages

} // namespace service
