// SPDX-License-Identifier: GPL-3.0-or-later
//
// Makes the game's 320x200 picture larger for the window, in one of the
// looks a player can pick in Mentat's options: crisp pixels, soft pixels,
// rounded-off edges, scanlines or an old colour monitor with its glow. The result is a
// picture a whole number of times larger, which the window then scales
// smoothly to its size; that last step is small, so the look survives it.
#pragma once

#include "mentat/engine/options.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace mentat {

class ScreenFilter {
public:
    // How many times larger a look makes the picture, across and down,
    // when the window shows each game pixel about `across` by `down` of its
    // own pixels (both at least 1).
    static int factorAcross(ScreenLook look, int across);
    static int factorDown(ScreenLook look, int down);

    // Makes the picture from `source`, `width` by `height` colours as
    // 0x..RRGGBB (the top byte is ignored); the result is 0xFFRRGGBB.
    void apply(ScreenLook look, const std::uint32_t* source, int width, int height, int across, int down);

    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<std::uint32_t>& pixels() const { return pixels_; }

private:
    void larger(const std::uint32_t* source, int width, int height, int across, int down);
    void smoothEdges(const std::uint32_t* source, int width, int height);
    void scanlines(const std::uint32_t* source, int width, int height, int across, int down);
    void crt(const std::uint32_t* source, int width, int height, int across, int down);

    int width_ = 0;
    int height_ = 0;
    std::vector<std::uint32_t> pixels_;
    std::vector<std::uint32_t> half_; // the picture after the first doubling

    // The monitor's beam: how bright each row of a game pixel's rows is, by
    // the colour's own brightness (brighter beams are wider). Made again
    // when the number of rows changes. Two tables a row: in the mask's
    // stripe of the colour itself, and behind the other two stripes.
    int beamRows_ = 0;
    std::vector<std::array<std::uint8_t, 256>> beam_;
    // The CRT's glow, red, green and blue, a value for each game pixel.
    std::array<std::vector<int>, 3> glow_;
    std::vector<int> spreadRow_;
};

} // namespace mentat
