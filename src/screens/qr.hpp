// spot5 - A link as a QR code, drawn from rectangles.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "gfx/draw_list.hpp"
#include "screens/style.hpp"
#include "third_party/qrcodegen/qrcodegen.h"

namespace screens
{

using namespace hui;

class Qr
{
  public:
    Qr() = default;
    explicit Qr(const std::string &link) { encode(link); }

    const std::string &link() const { return link_; }
    bool empty() const { return code_.empty(); }

    // At least 29 modules, so that short links side by side come out the same size.
    void encode(const std::string &link)
    {
        link_ = link;
        code_.assign(qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion), 0);
        std::vector<std::uint8_t> scratch(code_.size());
        if (link.empty() || !qrcodegen_encodeText(link.c_str(), scratch.data(), code_.data(), qrcodegen_Ecc_MEDIUM,
                                                  3, kMaxVersion, qrcodegen_Mask_AUTO, true))
            code_.clear();
    }

    // Black on white inside the square at (x, y), in whole pixels per module, white border included.
    void draw(gfx::DrawList &list, float x, float y, float room, int quiet = 4) const
    {
        if (code_.empty())
            return;
        const int size = qrcodegen_getSize(code_.data());
        const float module = std::floor(room / static_cast<float>(size + 2 * quiet));
        const float side = module * static_cast<float>(size + 2 * quiet);
        const float left = std::floor(x + (room - side) * 0.5f);
        const float top = std::floor(y + (room - side) * 0.5f);
        list.rounded_rect({left, top, side, side}, module * 1.5f, gfx::Color::rgb(0xffffff));
        for (int row = 0; row < size; ++row)
        {
            for (int from = 0; from < size; ++from)
            {
                int to = from; // neighbours in a row as one bar: no seams
                while (to < size && qrcodegen_getModule(code_.data(), to, row))
                    ++to;
                if (to == from)
                    continue;
                list.rounded_rect({left + module * static_cast<float>(quiet + from), top + module * static_cast<float>(quiet + row),
                                   module * static_cast<float>(to - from), module},
                                  0.0f, style::kNight);
                from = to;
            }
        }
    }

  private:
    static constexpr int kMaxVersion = 7; // 45 modules: still 5 px each in 270
    std::string link_;
    std::vector<std::uint8_t> code_; // empty: nothing to show
};

} // namespace screens
