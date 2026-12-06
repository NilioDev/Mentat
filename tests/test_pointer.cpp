// SPDX-License-Identifier: GPL-3.0-or-later
#include "test.hpp"

#include "mentat/engine/options.hpp"
#include "mentat/engine/screen_filter.hpp"
#include "mentat/engine/pad_buttons.hpp"
#include "mentat/engine/pointer_jump.hpp"

using namespace mentat;

namespace {

// Five lines of a list under each other, and an arrow to their right.
std::vector<ClipRect> panel() {
    return {
        {92, 155, 230, 163}, {92, 163, 230, 171}, {92, 171, 230, 179}, {92, 179, 230, 187}, {92, 187, 230, 195},
        {260, 160, 280, 175},
    };
}

} // namespace

MTT_TEST("pointer: down goes to the next line of a list") {
    const auto p = jumpTarget(panel(), 150, 159, 0, 1);
    MTT_CHECK(p && p->x == 160 && p->y == 166);
}

MTT_TEST("pointer: up from the first line finds nothing") {
    MTT_CHECK(!jumpTarget(panel(), 150, 159, 0, -1));
}

MTT_TEST("pointer: right goes to the arrow, left comes back to the list") {
    const auto p = jumpTarget(panel(), 150, 167, 1, 0);
    MTT_CHECK(p && p->x == 269 && p->y == 167);
    const auto q = jumpTarget(panel(), p->x, p->y, -1, 0);
    MTT_CHECK(q && q->x == 160 && q->y == 166);
}

MTT_TEST("pointer: from the scene, down reaches the nearest line") {
    const auto p = jumpTarget(panel(), 300, 40, 0, 1);
    MTT_CHECK(p && p->x == 269);
    MTT_CHECK(!jumpTarget(panel(), 300, 40, 0, 0));
}

MTT_TEST("gamepad: the buttons as Mentat comes, and as the player's file sets them") {
    PadButtons b;
    MTT_CHECK(b.action(0) == PadAction::Click && b.action(1) == PadAction::RightClick);
    MTT_CHECK(b.action(2) == PadAction::Click && b.action(3) == PadAction::RightClick);
    MTT_CHECK(b.action(4) == PadAction::None && b.action(11) == PadAction::Up && b.action(14) == PadAction::Right);
    MTT_CHECK(b.action(6) == PadAction::Menu && b.action(5) == PadAction::Key && b.action(99) == PadAction::Key);
    const int bad = b.read("# my pad\n"
                           "B = click\n"
                           "a = Right click   # swapped\n"
                           "Back = quit\r\n"
                           "left shoulder = jump left\n"
                           "start = fly\n"
                           "guide = options\n"
                           "nonsense\n"
                           "\n");
    MTT_CHECK(bad == 2);
    MTT_CHECK(b.action(1) == PadAction::Click && b.action(0) == PadAction::RightClick);
    MTT_CHECK(b.action(4) == PadAction::Quit && b.action(9) == PadAction::Left && b.action(6) == PadAction::Menu);
    MTT_CHECK(b.action(5) == PadAction::Menu);
    MTT_CHECK(PadButtons::buttonNamed("DP-Up") == 11 && PadButtons::buttonNamed("z") == -1);
}

MTT_TEST("options: music choice is read, written back and defaults to the AdLib Gold") {
    MTT_CHECK(Options{}.music == MusicChoice::AdLibGold);
    MTT_CHECK(Options::read("music = AdLib\n").music == MusicChoice::AdLib);
    MTT_CHECK(Options::read("# note\r\n  MUSIC=mt32 # Roland\r\n").music == MusicChoice::Mt32);
    MTT_CHECK(Options::read("music = loud\nvolume = 3\n").music == MusicChoice::AdLibGold);
    MTT_CHECK(Options::read("music = MegaCD\n").music == MusicChoice::MegaCd);
    for (const auto c : {MusicChoice::AdLib, MusicChoice::AdLibGold, MusicChoice::Mt32, MusicChoice::MegaCd}) {
        Options o;
        o.music = c;
        MTT_CHECK(Options::read(o.write()).music == c);
    }
    PadButtons buttons;
    MTT_CHECK(buttons.action(6) == PadAction::Menu); // Start
}

MTT_TEST("options: the screen look and pixel shape are read and written back") {
    MTT_CHECK(Options{}.look == ScreenLook::Sharp && !Options{}.tallPixels);
    MTT_CHECK(Options::read("screen = CRT\npixels = tall\n").look == ScreenLook::Crt);
    MTT_CHECK(Options::read("pixels = 4:3\n").tallPixels);
    MTT_CHECK(Options::read("screen = blurry\n").look == ScreenLook::Sharp);
    for (const auto l : {ScreenLook::Sharp, ScreenLook::Soft, ScreenLook::SmoothEdges, ScreenLook::Scanlines,
                         ScreenLook::Crt}) {
        for (const bool tall : {false, true}) {
            Options o;
            o.music = MusicChoice::Mt32;
            o.look = l;
            o.tallPixels = tall;
            const Options back = Options::read(o.write());
            MTT_CHECK(back.look == l && back.tallPixels == tall && back.music == MusicChoice::Mt32);
        }
    }
}

MTT_TEST("screen filter: sizes, crisp pixels, rounded edges and dark scanlines") {
    // A 4x4 picture: white on the diagonal and below it, black above.
    std::vector<std::uint32_t> in(16);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            in[static_cast<std::size_t>(y * 4 + x)] = x <= y ? 0xFFFFFFu : 0x000000u;
        }
    }
    ScreenFilter f;
    f.apply(ScreenLook::Sharp, in.data(), 4, 4, 3, 2);
    MTT_CHECK(f.width() == 12 && f.height() == 8);
    MTT_CHECK(f.pixels()[0] == 0xFFFFFFFFu && f.pixels()[3] == 0xFF000000u && f.pixels()[12] == 0xFFFFFFFFu);
    f.apply(ScreenLook::Soft, in.data(), 4, 4, 5, 5);
    MTT_CHECK(f.width() == 4 && f.height() == 4 && f.pixels()[1] == 0xFF000000u);

    // The stair step's corner is filled in: in the top-right quarter of the
    // white pixel at (1,1) neighbours above (black) and right (black) meet.
    f.apply(ScreenLook::SmoothEdges, in.data(), 4, 4, 1, 1);
    MTT_CHECK(f.width() == 16 && f.height() == 16);
    const auto at = [&](int x, int y) { return f.pixels()[static_cast<std::size_t>(y * f.width() + x)]; };
    MTT_CHECK(at(7, 4) == 0xFF000000u); // corner of the white pixel (1,1) taken by black
    MTT_CHECK(at(4, 7) == 0xFFFFFFFFu);
    MTT_CHECK(at(15, 15) == 0xFFFFFFFFu && at(15, 0) == 0xFF000000u);

    f.apply(ScreenLook::Scanlines, in.data(), 4, 4, 1, 1);
    MTT_CHECK(f.width() == 4 && f.height() == 8);
    MTT_CHECK(at(0, 0) == 0xFFFFFFFFu && (at(0, 1) & 0xFF) < 0x80);

    // The CRT's beam is brightest in the middle of a row, dark between rows;
    // its glow reaches a little way into the black beside a grey patch, and
    // no further.
    std::vector<std::uint32_t> patch(16 * 4, 0);
    for (int y = 0; y < 4; ++y) {
        patch[static_cast<std::size_t>(y * 16)] = patch[static_cast<std::size_t>(y * 16 + 1)] = 0x808080u;
    }
    f.apply(ScreenLook::Crt, patch.data(), 16, 4, 3, 5);
    MTT_CHECK(f.width() == 48 && f.height() == 20);
    const std::uint32_t middle = at(1, 7) >> 8 & 0xFF; // green, in the green stripe
    const std::uint32_t edge = at(1, 5) >> 8 & 0xFF;
    MTT_CHECK(middle > 128 && edge < middle);
    const std::uint32_t near = at(10, 7) >> 8 & 0xFF; // in the black, a game pixel away
    MTT_CHECK(near > 0 && near < middle / 2);
    MTT_CHECK((at(47, 7) & 0xFFFFFF) == 0);
    MTT_CHECK(ScreenFilter::factorDown(ScreenLook::Crt, 1) == 3 && ScreenFilter::factorAcross(ScreenLook::Soft, 6) == 1);
}
