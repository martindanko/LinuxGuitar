#pragma once
// A front-on guitar fretboard drawn with ImGui: rosewood with grain and binding, real fret spacing, shaded nickel
// frets, a bone nut, pearl inlays, plain and wound strings tinted in their colours. High e on top. Shared by the
// Practice page's Fretboard view and the Fretboard tab.
#include <imgui.h>

namespace gs::ui {

struct Board {
    float bx0 = 0, bx1 = 0;  // the nut (or the left edge of the window) .. the right end of the board
    float by0 = 0, by1 = 0;  // the top (high e) and bottom (low E) strings
    float sh = 0;            // string spacing
    float openW = 0;         // room left of the nut for open-string marks
    int first = 1, last = 12;  // frets in view
    float taper = 0;           // how much wider the string spread is at the right end than at the nut (0.08 = 8%)
    float wireX(int n) const;  // fret wire n (first-1 .. last), spaced as on a real guitar
    float fretX(int f) const;  // the middle of fret f (0: left of the nut)
    float spread(float x) const;          // the string spacing scale at x (1 at the left end)
    float strY(int st) const;             // string st (0 = high e) at the left end
    float strY(int st, float x) const;    // ... at x, following the taper
};

// A board filling x0..x1 (string names start at x0) with its strings spread over y0..y1 (the wood reaches a quarter of a
// string spacing past them)
Board makeBoard(float x0, float x1, float y0, float y1, int first, int last);
// Draws it. dim[st] 0..1 dims a string; hot[f] (frets 0..31) highlights a fret number; numbers go under the board.
void drawBoard(ImDrawList* dl, const Board& b, const float dim[6], const bool hot[32], float labelX);

}  // namespace gs::ui
