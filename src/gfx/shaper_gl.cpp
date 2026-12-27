// spot5 - The shaper's glyph atlas as a texture; apart so that host tests can
// build the shaper without OpenGL.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gfx/gl_batch.hpp"
#include "gfx/shaper.hpp"

namespace hui::gfx
{

void Shaper::attach(GlBatch &batch)
{
    texture_ = batch.create_font_texture(kAtlasSide, kAtlasSide, atlas_.data());
}

void Shaper::upload(GlBatch &batch)
{
    if (texture_ != 0 && dirty_bottom_ > dirty_top_)
    {
        batch.update_font_texture(texture_, dirty_top_, dirty_bottom_ - dirty_top_, kAtlasSide,
                                  &atlas_[static_cast<std::size_t>(dirty_top_ * kAtlasSide)]);
        dirty_top_ = dirty_bottom_ = 0;
    }
    end_frame();
}

} // namespace hui::gfx
