// SPDX-License-Identifier: GPL-3.0-or-later
#include "mentat/engine/screen_filter.hpp"

#include <algorithm>
#include <cmath>

namespace mentat {

namespace {

constexpr int kMaxFactor = 8;
// The CRT look costs the most a pixel; past this the window's smooth scaling
// makes it larger, which keeps a 4K screen within a frame's time.
constexpr int kMaxCrtFactor = 6;

constexpr std::uint32_t kOpaque = 0xFF000000u;

// How much of a colour the CRT's mask lets through in the stripes of the
// other two colours.
constexpr double kBehindMask = 200.0 / 256.0;

// A sum of two colour values, up to 255 each, held to 255.
constexpr auto kFull = [] {
    std::array<std::uint32_t, 512> full{};
    for (std::uint32_t v = 0; v < full.size(); ++v) {
        full[v] = v < 255 ? v : 255;
    }
    return full;
}();

// How strong the CRT's glow is, in 256ths of the colour that glows.
constexpr int kGlow = 120;

std::uint32_t red(std::uint32_t c) {
    return (c >> 16) & 0xFF;
}
std::uint32_t green(std::uint32_t c) {
    return (c >> 8) & 0xFF;
}
std::uint32_t blue(std::uint32_t c) {
    return c & 0xFF;
}

std::uint32_t rgb(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
    return kOpaque | (std::min(r, 255u) << 16) | (std::min(g, 255u) << 8) | std::min(b, 255u);
}

// Doubles a picture: each pixel becomes four, and a quarter takes a
// neighbour's colour where that neighbour and the one beside it meet in an
// edge running past the corner, so that stair steps become slopes. Flat
// areas and single dots stay as they were.
void doubled(const std::uint32_t* in, int w, int h, std::uint32_t* out) {
    const int ow = w * 2;
    for (int y = 0; y < h; ++y) {
        const std::uint32_t* row = in + static_cast<std::ptrdiff_t>(y) * w;
        const std::uint32_t* up = in + static_cast<std::ptrdiff_t>(std::max(y - 1, 0)) * w;
        const std::uint32_t* down = in + static_cast<std::ptrdiff_t>(std::min(y + 1, h - 1)) * w;
        std::uint32_t* top = out + static_cast<std::ptrdiff_t>(y) * 2 * ow;
        std::uint32_t* bottom = top + ow;
        for (int x = 0; x < w; ++x) {
            const std::uint32_t self = row[x] & 0xFFFFFFu;
            const std::uint32_t above = up[x] & 0xFFFFFFu;
            const std::uint32_t below = down[x] & 0xFFFFFFu;
            const std::uint32_t left = row[std::max(x - 1, 0)] & 0xFFFFFFu;
            const std::uint32_t right = row[std::min(x + 1, w - 1)] & 0xFFFFFFu;
            std::uint32_t tl = self;
            std::uint32_t tr = self;
            std::uint32_t bl = self;
            std::uint32_t br = self;
            if (above != below && left != right) {
                if (left == above) {
                    tl = left;
                }
                if (above == right) {
                    tr = right;
                }
                if (left == below) {
                    bl = left;
                }
                if (below == right) {
                    br = right;
                }
            }
            top[2 * x] = kOpaque | tl;
            top[2 * x + 1] = kOpaque | tr;
            bottom[2 * x] = kOpaque | bl;
            bottom[2 * x + 1] = kOpaque | br;
        }
    }
}

// Spreads a plane of values over its neighbours: each becomes the average of
// the `reach` values on either side of it and itself, along rows (`step` 1)
// or columns (`step` the row's length); past the edges the edge repeats.
void spread(std::vector<int>& plane, std::vector<int>& scratch, int w, int h, bool alongRows, int reach) {
    const int lines = alongRows ? h : w;
    const int length = alongRows ? w : h;
    const int step = alongRows ? 1 : w;
    const int span = 2 * reach + 1;
    scratch.resize(static_cast<std::size_t>(length));
    for (int l = 0; l < lines; ++l) {
        int* first = plane.data() + (alongRows ? static_cast<std::ptrdiff_t>(l) * w : l);
        const auto at = [&](int i) { return first[static_cast<std::ptrdiff_t>(std::clamp(i, 0, length - 1)) * step]; };
        int sum = 0;
        for (int i = -reach; i <= reach; ++i) {
            sum += at(i);
        }
        for (int i = 0; i < length; ++i) {
            scratch[static_cast<std::size_t>(i)] = sum / span;
            sum += at(i + reach + 1) - at(i - reach);
        }
        for (int i = 0; i < length; ++i) {
            first[static_cast<std::ptrdiff_t>(i) * step] = scratch[static_cast<std::size_t>(i)];
        }
    }
}

} // namespace

int ScreenFilter::factorAcross(ScreenLook look, int across) {
    across = std::clamp(across, 1, kMaxFactor);
    switch (look) {
    case ScreenLook::Soft: return 1;
    case ScreenLook::SmoothEdges: return 4;
    case ScreenLook::Crt: return std::clamp(across, 2, kMaxCrtFactor);
    case ScreenLook::Sharp:
    case ScreenLook::Scanlines: break;
    }
    return across;
}

int ScreenFilter::factorDown(ScreenLook look, int down) {
    down = std::clamp(down, 1, kMaxFactor);
    switch (look) {
    case ScreenLook::Soft: return 1;
    case ScreenLook::SmoothEdges: return 4;
    case ScreenLook::Scanlines: return std::max(down, 2);
    case ScreenLook::Crt: return std::clamp(down, 3, kMaxCrtFactor);
    case ScreenLook::Sharp: break;
    }
    return down;
}

void ScreenFilter::apply(ScreenLook look, const std::uint32_t* source, int width, int height, int across, int down) {
    if (source == nullptr || width <= 0 || height <= 0) {
        width_ = height_ = 0;
        pixels_.clear();
        return;
    }
    const int ax = factorAcross(look, across);
    const int ay = factorDown(look, down);
    width_ = width * ax;
    height_ = height * ay;
    pixels_.resize(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_));
    switch (look) {
    case ScreenLook::Sharp:
    case ScreenLook::Soft: larger(source, width, height, ax, ay); break;
    case ScreenLook::SmoothEdges: smoothEdges(source, width, height); break;
    case ScreenLook::Scanlines: scanlines(source, width, height, ax, ay); break;
    case ScreenLook::Crt: crt(source, width, height, ax, ay); break;
    }
}

void ScreenFilter::larger(const std::uint32_t* source, int width, int height, int across, int down) {
    for (int y = 0; y < height; ++y) {
        std::uint32_t* out = pixels_.data() + static_cast<std::ptrdiff_t>(y) * down * width_;
        const std::uint32_t* in = source + static_cast<std::ptrdiff_t>(y) * width;
        for (int x = 0; x < width; ++x) {
            std::fill_n(out + static_cast<std::ptrdiff_t>(x) * across, across, kOpaque | in[x]);
        }
        for (int r = 1; r < down; ++r) {
            std::copy_n(out, width_, out + static_cast<std::ptrdiff_t>(r) * width_);
        }
    }
}

void ScreenFilter::smoothEdges(const std::uint32_t* source, int width, int height) {
    half_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    doubled(source, width, height, half_.data());
    doubled(half_.data(), width * 2, height * 2, pixels_.data());
}

void ScreenFilter::scanlines(const std::uint32_t* source, int width, int height, int across, int down) {
    larger(source, width, height, across, down);
    // The last third of each game pixel's rows (at least one) is the dark
    // line between the beam's passes.
    const int dark = std::max(1, down / 3);
    for (int y = 0; y < height; ++y) {
        for (int r = down - dark; r < down; ++r) {
            std::uint32_t* row = pixels_.data() + (static_cast<std::ptrdiff_t>(y) * down + r) * width_;
            for (int x = 0; x < width_; ++x) {
                const std::uint32_t c = row[x];
                row[x] = rgb(red(c) * 3 / 8, green(c) * 3 / 8, blue(c) * 3 / 8);
            }
        }
    }
}

void ScreenFilter::crt(const std::uint32_t* source, int width, int height, int across, int down) {
    if (beamRows_ != down) {
        // A beam row at distance d from the middle of the game pixel's rows
        // (d from -1/2 to 1/2) shines exp(-d^2 / (2 s^2)), its width s
        // growing with the colour's brightness; the whole is made a little
        // brighter, for what the dark lines and the mask take away.
        beamRows_ = down;
        beam_.assign(static_cast<std::size_t>(down) * 2, {});
        for (int r = 0; r < down; ++r) {
            const double d = (r + 0.5) / down - 0.5;
            for (int v = 0; v < 256; ++v) {
                const double s = 0.20 + 0.18 * v / 255.0;
                const double shine = std::exp(-(d * d) / (2 * s * s)) * 1.7;
                const double lit = std::min(255.0, std::round(v * shine));
                beam_[static_cast<std::size_t>(r) * 2][static_cast<std::size_t>(v)] = static_cast<std::uint8_t>(lit);
                // Behind the mask's stripe of another colour.
                beam_[static_cast<std::size_t>(r) * 2 + 1][static_cast<std::size_t>(v)] =
                    static_cast<std::uint8_t>(std::round(lit * kBehindMask));
            }
        }
    }
    // Across, the beam blends a game pixel into the next near their border,
    // and the monitor's mask of red, green and blue stripes dims the other
    // two colours in each stripe (when there is room for the stripes).
    std::vector<int> from(static_cast<std::size_t>(width_));
    std::vector<int> blend(static_cast<std::size_t>(width_)); // of the next one, in 256ths
    for (int x = 0; x < width_; ++x) {
        const double at = (x + 0.5) / across - 0.5;
        const int i = std::clamp(static_cast<int>(std::floor(at)), 0, width - 1);
        double t = std::clamp(at - std::floor(at), 0.0, 1.0);
        t = std::clamp((t - 0.5) * 1.8 + 0.5, 0.0, 1.0); // a narrow blend
        from[static_cast<std::size_t>(x)] = i;
        blend[static_cast<std::size_t>(x)] = at < 0 ? 0 : static_cast<int>(std::lround(t * 256));
    }
    const bool mask = across >= 3;

    // The glow: light from the bright parts that spreads a few game pixels
    // around them in the monitor's glass, over the dark lines and the mask.
    // Brightness counts squared, so that bright colours glow and dim ones
    // hardly do; spreading twice over 3 pixels each way makes it fall off
    // softly. It is kept in 256ths.
    const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (int c = 0; c < 3; ++c) {
        auto& plane = glow_[static_cast<std::size_t>(c)];
        plane.resize(size);
        const int shift = 16 - 8 * c;
        for (std::size_t i = 0; i < size; ++i) {
            const int v = static_cast<int>((source[i] >> shift) & 0xFF);
            plane[i] = v * v / 255 * kGlow;
        }
        for (int pass = 0; pass < 2; ++pass) {
            spread(plane, spreadRow_, width, height, true, 3);
            spread(plane, spreadRow_, width, height, false, 3);
        }
    }
    std::vector<int> glowFrom(static_cast<std::size_t>(width_));
    std::vector<int> glowBlend(static_cast<std::size_t>(width_));
    for (int x = 0; x < width_; ++x) {
        const double at = std::max(0.0, (x + 0.5) / across - 0.5);
        glowFrom[static_cast<std::size_t>(x)] = std::min(static_cast<int>(at), width - 1);
        glowBlend[static_cast<std::size_t>(x)] = static_cast<int>((at - std::floor(at)) * 256);
    }
    std::vector<std::uint8_t> glowOut(static_cast<std::size_t>(width_) * 3);

    std::vector<std::uint8_t> line(static_cast<std::size_t>(width_) * 3);
    for (int y = 0; y < height; ++y) {
        const std::uint32_t* in = source + static_cast<std::ptrdiff_t>(y) * width;
        for (int x = 0; x < width_; ++x) {
            const int i = from[static_cast<std::size_t>(x)];
            const std::uint32_t a = in[i];
            const std::uint32_t b = in[std::min(i + 1, width - 1)];
            const auto t = static_cast<std::uint32_t>(blend[static_cast<std::size_t>(x)]);
            std::uint8_t* px = &line[static_cast<std::size_t>(x) * 3];
            px[0] = static_cast<std::uint8_t>((red(a) * (256 - t) + red(b) * t) >> 8);
            px[1] = static_cast<std::uint8_t>((green(a) * (256 - t) + green(b) * t) >> 8);
            px[2] = static_cast<std::uint8_t>((blue(a) * (256 - t) + blue(b) * t) >> 8);
        }
        // The glow along this row, blended between game pixels; the same for
        // all of the row's beam rows.
        const int* gr = glow_[0].data() + static_cast<std::ptrdiff_t>(y) * width;
        const int* gg = glow_[1].data() + static_cast<std::ptrdiff_t>(y) * width;
        const int* gb = glow_[2].data() + static_cast<std::ptrdiff_t>(y) * width;
        for (int x = 0; x < width_; ++x) {
            const int i = glowFrom[static_cast<std::size_t>(x)];
            const int n = i + 1 < width ? i + 1 : i;
            const int t = glowBlend[static_cast<std::size_t>(x)];
            std::uint8_t* g = &glowOut[static_cast<std::size_t>(x) * 3];
            g[0] = static_cast<std::uint8_t>(std::min(255, (gr[i] * (256 - t) + gr[n] * t) >> 16));
            g[1] = static_cast<std::uint8_t>(std::min(255, (gg[i] * (256 - t) + gg[n] * t) >> 16));
            g[2] = static_cast<std::uint8_t>(std::min(255, (gb[i] * (256 - t) + gb[n] * t) >> 16));
        }
        for (int r = 0; r < down; ++r) {
            const auto& lit = beam_[static_cast<std::size_t>(r) * 2];
            const auto& dim = mask ? beam_[static_cast<std::size_t>(r) * 2 + 1] : lit;
            std::uint32_t* out = pixels_.data() + (static_cast<std::ptrdiff_t>(y) * down + r) * width_;
            const std::uint8_t* px = line.data();
            const std::uint8_t* glow = glowOut.data();
            // Three pixels at a time: in the red, green and blue stripe.
            const auto pixel = [&](const std::array<std::uint8_t, 256>& r0, const std::array<std::uint8_t, 256>& g0,
                                   const std::array<std::uint8_t, 256>& b0, std::size_t at) {
                return kOpaque | kFull[std::size_t{r0[px[at]]} + glow[at]] << 16 |
                       kFull[std::size_t{g0[px[at + 1]]} + glow[at + 1]] << 8 |
                       kFull[std::size_t{b0[px[at + 2]]} + glow[at + 2]];
            };
            int x = 0;
            for (; x + 3 <= width_; x += 3, px += 9, glow += 9) {
                out[x] = pixel(lit, dim, dim, 0);
                out[x + 1] = pixel(dim, lit, dim, 3);
                out[x + 2] = pixel(dim, dim, lit, 6);
            }
            for (int stripe = 0; x < width_; ++x, ++stripe, px += 3, glow += 3) {
                out[x] = pixel(stripe == 0 ? lit : dim, stripe == 1 ? lit : dim, dim, 0);
            }
        }
    }
}

} // namespace mentat
