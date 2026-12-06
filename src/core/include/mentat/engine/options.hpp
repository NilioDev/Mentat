// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mentat's own options (not the original's mixer panel): which arrangement
// of the music plays, and how the picture is drawn in the window. They are kept in a small text file beside the saved
// games, one "name = value" a line.
#pragma once

#include <string>
#include <string_view>

namespace mentat {

enum class MusicChoice {
    AdLib,     // the .HSQ music on the Sound Blaster player
    AdLibGold, // the .AGD music on the AdLib Gold player
    Mt32,      // the .M32 music on a Roland MT-32
    MegaCd,    // the Mega CD version's own music
};

// How the 320x200 picture is made larger for the window (see
// screen_filter.hpp).
enum class ScreenLook {
    Sharp,       // square, crisp pixels, evenly sized at any window size
    Soft,        // the pixels blended into each other
    SmoothEdges, // stair steps on slopes and curves rounded off
    Scanlines,   // dark lines between the rows, as on an old monitor
    Crt,         // scanlines, the monitor's colour mask and a soft glow
};

struct Options {
    MusicChoice music = MusicChoice::AdLibGold;
    ScreenLook look = ScreenLook::Sharp;
    // Taller pixels, so the picture fills a 4:3 screen as on the monitors
    // the game was made for; off gives square pixels (16:10).
    bool tallPixels = false;

    // Reads the file's text; what it does not understand keeps its default.
    static Options read(std::string_view text);
    std::string write() const;
};

// The word for a choice in the file ("adlib", "adlib-gold", "mt32", "megacd").
std::string_view musicWord(MusicChoice choice);
// The word for a look in the file ("sharp", "soft", "smooth-edges",
// "scanlines", "crt").
std::string_view lookWord(ScreenLook look);

} // namespace mentat
