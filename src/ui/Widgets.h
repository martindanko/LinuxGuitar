#pragma once
// Custom widgets: knobs, level meters, power buttons, icon buttons, cents gauge, chord diagram, fretboard.
#include <imgui.h>

#include <string>

#include "fx/Effect.h"

namespace gs::ui {

enum Icon {
    IconPlay, IconPause, IconStop, IconLoop, IconPlus, IconMenu, IconFolder, IconRec, IconBack, IconWait, IconNote,
    // line icons (the nav and the polished toolbars)
    IconSliders, IconPractice, IconTuner, IconLooper, IconGear, IconStrum, IconFretboard, IconChords, IconScales, IconSearch,
    IconDownload, IconSpeaker, IconLanes, IconLayers, IconGlobe
};

// Generic knob. Drag up/down to adjust (Shift = fine), mouse wheel works, double-click resets. Returns true if changed.
bool Knob(const char* id, const char* label, float* v, float vmin, float vmax, float vdef, bool logScale, float radius,
          ImU32 color, const char* fmt = "%.1f", bool integer = false, const char* tooltip = nullptr);
// Effect parameter control (knob, toggle or combo depending on the parameter type); labels are translated here
bool ParamControl(Effect& fx, int i, float radius, ImU32 color, float width);
std::string formatParam(const ParamInfo& p, float v);

// Level meter (-60..+3 dBFS). The caller keeps peakHold.
void Meter(float db, ImVec2 size, float* peakHold, bool clip, bool vertical = false);
bool PowerButton(const char* id, bool on, float size, ImU32 color);
bool IconButton(const char* id, Icon icon, ImVec2 size, bool active = false, ImU32 activeColor = 0, const char* tooltip = nullptr);
void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 col);
// Pill-shaped toggle with a small sliding switch
bool ToggleChip(const char* label, bool* v, ImU32 onColor = 0, const char* tooltip = nullptr);
float ToggleChipWidth(const char* label);
// A segmented control: a sunken track with an amber highlight that glides to the chosen option. icons may be null
// (or hold -1 for no icon). Returns true when the choice changed.
bool Segmented(const char* id, const char* const* labels, int n, int* cur, const int* icons = nullptr, const char* tooltip = nullptr);
float SegmentedWidth(const char* const* labels, int n, const int* icons = nullptr);
// A raised card: a soft shadow, a slightly lighter surface and a hairline highlight along the top
void DrawCard(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding = 0, ImU32 fill = 0);
// Wraps what's drawn between them in a card behind it, the full width available (it reaches a little into the padding)
void BeginCard();
void EndCard();
// A small upper-case label for a section ("PITCH TRAIL")
void SectionLabel(const char* text);
// A card heading: an amber line icon, a bold title and an optional quiet note under it
void CardHeading(const char* title, Icon icon, const char* note = nullptr);
// Eases a value kept per widget id towards target (calm, about 0.15 s); returns the current value
float Ease(ImGuiID id, float target, float speed = 12.f);
void CentsGauge(float cents, bool valid, ImVec2 size, float greenZone = 5.f);
// Chord diagram (vertical, string 6 on the left). fretsLowToHigh[0] = string 6; -1 = muted, 0 = open
void ChordDiagram(ImDrawList* dl, ImVec2 pos, float w, float h, const int fretsLowToHigh[6], const char* name, ImU32 col);
// Horizontal fretboard with highlighted (string, fret) positions
struct FretMark {
    int string, fret;
    ImU32 col;
    const char* label;
};
void Fretboard(ImDrawList* dl, ImVec2 pos, ImVec2 size, int firstFret, int lastFret, const FretMark* marks, int n);  // high e on top
void HelpTip(const char* text);
// Slider for a 0..1 value, shown as 0-100%
bool PercentSlider(const char* label, float* v);
void SectionTitle(const char* text, ImU32 col = 0);
// Keep the next widget (width w) on the same line if it fits, otherwise wrap (toolbars wrap when scaled up)
void SameLineIfFits(float w);
float TextWidth(const char* s);

}  // namespace gs::ui
