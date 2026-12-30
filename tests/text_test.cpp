// spot5 - Host check for gfx/font + gfx/shaper: script runs, right-to-left
// order, truncation on a cluster boundary, the glyph atlas's bound.
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run from the repository root (HarfBuzz as `make deps` fetches it):
//   h=.deps/src/harfbuzz-11.2.1/src; f="-O2 -Isrc -isystem $h -DHB_NO_MT"
//   clang++ -std=c++17 $f -w -fno-exceptions -fno-rtti -c $h/harfbuzz.cc -o /tmp/hb.o
//   clang $f -w -c src/third_party/stb/truetype.c -o /tmp/stbtt.o
//   clang++ -std=c++20 $f tests/text_test.cpp src/gfx/font.cpp src/gfx/shaper.cpp \
//     /tmp/hb.o /tmp/stbtt.o -o /tmp/tt && /tmp/tt [a CJK font]
// The console's CJK faces are not on a PC: give any CJK font to check those too.
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "gfx/font.hpp"
#include "gfx/shaper.hpp"

using namespace hui::gfx;

namespace
{

Font font;
constexpr float kSize = 32.0f;

std::string slurp(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream data;
    data << file.rdbuf();
    return data.str();
}

std::vector<GlyphQuad> draw(const std::string &text)
{
    std::vector<GlyphQuad> quads;
    const float width = font.layout(text, 0.0f, 0.0f, kSize, Align::left, quads);
    assert(width == font.measure(text, kSize)); // one shaping for both
    return quads;
}

bool same_glyph(const GlyphQuad &a, const GlyphQuad &b)
{
    return a.u0 == b.u0 && a.v0 == b.v0;
}

// Where the glyph that `letter` draws alone stands in a drawn line.
float at(const std::vector<GlyphQuad> &line, const std::string &letter)
{
    const std::vector<GlyphQuad> one = draw(letter);
    assert(one.size() == 1);
    for (const GlyphQuad &quad : line)
        if (same_glyph(quad, one[0]))
            return quad.x0;
    assert(!"letter not drawn");
    return 0.0f;
}

void left_to_right_of(const std::string &text, std::initializer_list<const char *> letters)
{
    const std::vector<GlyphQuad> line = draw(text);
    float before = -1e9f;
    for (const char *letter : letters)
    {
        const float x = at(line, letter);
        assert(x > before);
        before = x;
    }
}

void no_question_marks(const std::string &text)
{
    const GlyphQuad question = draw("?")[0];
    const std::vector<GlyphQuad> line = draw(text);
    assert(!line.empty());
    for (const GlyphQuad &quad : line)
        assert(!same_glyph(quad, question));
}

void truncates(const std::string &text)
{
    const std::string mark = "\xE2\x80\xA6";
    const float full = font.measure(text, kSize);
    int cuts = 0;
    for (float width = 0.0f; width < full; width += 3.0f)
    {
        const std::string cut = font.fit(text, kSize, width);
        if (cut.empty())
            continue;
        assert(cut.ends_with(mark) && font.measure(cut, kSize) <= width);
        const std::string kept = cut.substr(0, cut.size() - mark.size());
        assert(text.starts_with(kept));
        if (kept.empty() || kept.size() >= text.size() || text[kept.size()] == ' ')
            continue;
        std::size_t index = 0, last = 0;
        while (index < kept.size())
        {
            last = index;
            next_codepoint(kept, &index);
        }
        std::size_t end = kept.size();
        const std::uint32_t next = next_codepoint(text, &end);
        assert(!Shaper::joins(next_codepoint(kept, &last), next));
        ++cuts;
    }
    assert(cuts > 0);
}

} // namespace

int main(int argc, char **argv)
{
    assert(font.load(slurp("assets/fonts/inter-regular.huifont")));

    Shaper shaper;
    shaper.per_frame = 1 << 20;
    font.set_shaper(&shaper);
    // No faces, or files that are not fonts: '?' as before, no crash.
    assert(!shaper.add_face("") && !shaper.add_face("not a font, only words"));
    assert(shaper.face_for(0x5d0) == -1);
    assert(draw("אב").size() == 2 && same_glyph(draw("אב")[0], draw("?")[0]));

    for (const char *name : kShippedFaces)
        assert(shaper.add_face(slurp(std::string("assets/fonts/") + name)));

    // Runs: each script goes to the face that has it, Latin stays baked.
    assert(shaper.face_for(0x0939) >= 0 && shaper.face_for(0x0ba4) >= 0);
    assert(shaper.face_for(0x0939) != shaper.face_for(0x0ba4));
    no_question_marks("abc हिन्दी ਪੰਜਾਬੀ ગુજરાતી தமிழ் తెలుగు ಕನ್ನಡ বাংলা മലയാളം العربية עברית");
    no_question_marks("ਨਹੀਂ ਜੀਨਾ ਤੇਰੇ ਬਾਝੋਂ");
    assert(font.measure("ab हिन्दी", kSize) == font.measure("ab ", kSize) + font.measure("हिन्दी", kSize));

    // Right to left, by where each letter lands.
    left_to_right_of("אבג", {"ג", "ב", "א"});
    left_to_right_of("AB (אב)", {"A", "B", "(", "ב", "א", ")"});
    left_to_right_of("אב (Live)", {"(", "L", ")", "ב", "א"}); // brackets face the other way
    left_to_right_of("אב 1964", {"1", "9", "6", "4", "ב", "א"});
    left_to_right_of("AB \u200fאב\u200f", {"A", "B", "ב", "א"});
    no_question_marks("Enta Omri (إنت عمري)");
    // Arabic joins: inside a word a letter takes another shape than alone.
    const GlyphQuad alone = draw("ع")[0];
    for (const GlyphQuad &quad : draw("عمري"))
        assert(!same_glyph(quad, alone));
    // A wrapped right-to-left paragraph stays right to left on every line.
    const std::vector<std::string> lines = font.wrap("שלום hello", kSize, font.measure("hello", kSize) + 1.0f);
    assert(lines.size() == 2 && lines[1] == "\u200fhello");

    truncates("क्षत्रिय हिन्दी संगीत की दुनिया");
    truncates("ਨਹੀਂ ਜੀਨਾ ਤੇਰੇ ਬਾਝੋਂ");
    truncates("ગુજરાતી સંગીત");
    truncates("தமிழ்ப் பாடல்கள்");
    truncates("שִׁיר לַשָּׁלוֹם (Live)");
    truncates("Enta Omri (إنت عمري) - 1964");

    if (argc > 1)
    {
        assert(shaper.add_face(slurp(argv[1])));
        const std::string japanese = "夜に駆ける（カタカナ・ひらがな）";
        no_question_marks(japanese);
        no_question_marks("中文歌曲 한국어 노래");
        truncates(japanese);
        // More glyphs than the atlas holds, in one frame: the ones that do not
        // fit are left out (never drawn over earlier ones), then come back.
        shaper.end_frame();
        std::string many;
        for (std::uint32_t c = 0x4e00; c < 0x4e00 + 2000; ++c)
            many += {static_cast<char>(0xe0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3f)),
                     static_cast<char>(0x80 | (c & 0x3f))};
        const std::vector<GlyphQuad> frame = draw(many);
        assert(frame.size() > 500 && frame.size() < 2000);
        for (std::size_t i = 0; i < frame.size(); ++i)
            for (std::size_t j = 0; j < i; ++j)
                assert(frame[i].u1 <= frame[j].u0 || frame[j].u1 <= frame[i].u0 || frame[i].v1 <= frame[j].v0 ||
                       frame[j].v1 <= frame[i].v0);
        const std::string last = many.substr(many.size() - 3);
        assert(draw(last).empty());
        shaper.end_frame();
        assert(draw(last).size() == 1);
        std::printf("CJK: %zu glyphs fit the atlas\n", frame.size());
    }

    std::puts("text_test: ok");
}
