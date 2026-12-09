#pragma once
// A strip of guitar tab drawn with ImGui: six string lines in their colours, fret numbers in coloured chips, bar lines
// and bar numbers. Shared by the Scales tab's Run and the Practice page's Fretboard view.
#include <imgui.h>

#include <string>
#include <utility>
#include <vector>

namespace gs::ui {

struct TabChip {
    int string = 0, fret = 0;  // string 0 = high e
    ImU32 col = 0;
    bool dead = false;  // drawn as x
};
struct TabColumn {  // the notes played together
    int bar = 0;
    float at = 0;  // where in the bar, 0..1
    std::vector<TabChip> notes;
};
struct TabStripView {
    int firstBar = 0, bars = 4;
    int cur = -1;                             // the column being played (outlined); earlier ones faded. -1: none
    float playhead = -1;                      // a line at bar + fraction (time-based playing); < 0: none
    bool numbers = true;                      // false: plain grey chips (playing from memory)
    std::vector<std::pair<int, int>> groups;  // column ranges with a bracket over them
    int totalBars = 0, curBar = 0;            // the whole length, and the bar being played (for a page)
};
// A whole page of tab, four bars to a row, scrolling down (an ImGui child of `size`). v gives cur, playhead, numbers,
// groups, totalBars and curBar; the bar being played is lit and kept in view as it changes. barNames (one per bar,
// may be null) are written under the bar numbers. Returns the bar clicked, or -1.
struct TabPage {
    int lastBar = -1;
};
int drawTabPage(const char* id, ImVec2 size, const std::vector<TabColumn>& cols, const TabStripView& v, TabPage& pg,
                const std::vector<std::string>* barNames = nullptr);
// Draws bars firstBar .. firstBar+bars-1 of the tab in p0..p1
void drawTabStrip(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const std::vector<TabColumn>& cols, const TabStripView& v);

}  // namespace gs::ui
