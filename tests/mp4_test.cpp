// spot5 - The MP4 reader, on a clip made for this test (72x128, 24 pictures, some out of order).
// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include "service/h264_size.hpp"
#include "service/mp4.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace service;

namespace
{

// Reads all of it, as the player does. False when the file is refused somewhere.
bool play(const std::string &file, std::vector<std::uint8_t> *stream = nullptr)
{
    mp4::Clip clip;
    if (!mp4::read(file, clip))
        return false;
    assert(clip.pictures.size() == clip.times.size() && clip.pictures.size() <= mp4::kMostPictures);
    std::vector<std::uint8_t> picture;
    for (std::size_t i = 0; i < clip.pictures.size(); ++i)
    {
        if (!mp4::annex_b(file, clip, i, picture))
            return false;
        if (stream)
            stream->insert(stream->end(), picture.begin(), picture.end());
    }
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    std::ifstream in("tests/clip.mp4", std::ios::binary);
    const std::string file{std::istreambuf_iterator<char>(in), {}};
    assert(file.size() > 1000);

    mp4::Clip clip;
    assert(mp4::read(file, clip));
    assert(clip.pictures.size() == 24 && std::fabs(clip.length - 1.0f) < 0.001f);
    for (std::size_t i = 0; i < 24; ++i)
        assert(std::fabs(clip.times[i] - static_cast<float>(i) / 24.0f) < 0.001f);
    const auto size = h264_size(clip.headers.data(), clip.headers.size());
    assert(size && size->w == 72 && size->h == 128 && size->coded_w == 80);
    std::vector<std::uint8_t> stream;
    assert(play(file, &stream));
    assert(stream[4] == 0x67); // the sequence header comes first
    if (argc > 1)              // to compare with another reader
        std::ofstream(argv[1], std::ios::binary).write(reinterpret_cast<const char *>(stream.data()), static_cast<std::streamsize>(stream.size()));

    // Broken files must never read past their end (the sanitizers watch) or run on for long.
    assert(!play("") && !play(std::string(64, '\0')) && !play(std::string(64, '\xff')));
    for (std::size_t n = 0; n < file.size(); ++n)
        assert(!play(file.substr(0, n)));
    std::string bad = file;
    std::size_t refused = 0;
    for (std::size_t i = 0; i < file.size(); ++i)
    {
        for (const char value : {'\0', '\x7f', '\xff'})
        {
            bad[i] = value;
            refused += !play(bad);
        }
        bad[i] = file[i];
    }
    assert(refused > 100);
    std::printf("mp4_test: ok (%zu broken files refused)\n", refused);
}
