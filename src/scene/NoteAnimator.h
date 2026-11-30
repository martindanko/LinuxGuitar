#pragma once
// Turns the notes coming up into what the 3D scene draws: tiles that come toward the player across the neck, in the
// fretboard's plane (from past the treble edge, over the strings, to their own string), sustain tails, open-string
// bars, finger rings on the fretboard, soft glows, lane and beat lines, strings that light up, and anchors for the fret
// numbers. Pure CPU and driven by time, not frame counts. Independent of the song model: callers describe each note
// with a few numbers (times in seconds of real time, so slowed-down practice keeps the same pace on screen).
#include <algorithm>
#include <vector>

#include "scene/GuitarGeometry.h"

namespace gs::scene {

enum class NoteState { Pending, Hit, Miss, Wrong };

struct NoteEvent {
    int string = 0;       // 0 = high e .. 5 = low E
    int fret = 0;         // 0 = open string
    float timeUntil = 0;  // seconds until it is due (negative once due)
    float duration = 0;   // seconds it rings (0 = short)
    NoteState state = NoteState::Pending;
    bool next = false;     // the next note to play: outlined
    bool waiting = false;  // wait mode is holding for it
    bool dead = false;     // muted ("x")
    int midi = -1;         // its pitch, for the note name (-1: none)
};

struct BeatMark {
    float timeUntil = 0;
    bool bar = false;  // first beat of a bar
};

struct NoteStyle {
    float travelSpeed = 11.f;            // cm per second toward the player
    float spawnDistance = 28.f;          // cm past the fretboard's treble edge where notes appear
    float ringLead = 1.4f;               // seconds before a note its finger ring shows
    float viewZ0 = 0.5f, viewZ1 = 20.f;  // the stretch of neck in view: open-string bars and lines span it
    glm::vec3 stringColor[6] = {};       // linear RGB, high e .. low E
    glm::vec3 hitColor{0.18f, 0.67f, 0.12f}, missColor{0.09f, 0.10f, 0.12f}, wrongColor{0.84f, 0.09f, 0.07f};
    glm::vec3 waitColor{0.40f, 0.19f, 0.87f}, beatColor{0.90f, 0.33f, 0.03f}, laneColor{0.35f, 0.40f, 0.50f};
    float clock = 0;                     // a running clock (seconds) for pulsing
    // Where the guitar sits relative to the highway (notes travel in highway coordinates and land on the strings), and
    // where the highway sits in the scene (for the glow sprites, which are drawn in scene coordinates)
    glm::mat4 guitarToHighway{1.f}, highwayToWorld{1.f};
    float beatPulse = 0;                 // 1 on a beat, fading to 0 before the next (0 when stopped)
    bool barBeat = false;                // the last beat started a bar
};

struct NoteLabel {
    glm::vec3 centre{0.f};  // middle of the tile's front face, where the fret number goes
    glm::vec3 face[4];      // the front face's corners (for an outline)
    float height = 0;       // tile height (cm), to size the text
    float alpha = 1;
    int fret = 0;
    int midi = -1;
    bool dead = false;
    bool outline = false;
};

struct NoteFrame {
    std::vector<Instance> boxes;  // tiles, tails and open-string bars (rounded boxes)
    std::vector<Instance> rings;  // finger rings on the fretboard (flat rings)
    std::vector<Instance> lines;  // lane and beat lines, lit columns (flat quads)
    std::vector<Instance> glows;  // glow sprites (centre = translation, size = model[0][0])
    std::vector<NoteLabel> labels;
    float stringGlow[6] = {0, 0, 0, 0, 0, 0};
    glm::vec3 stringColor[6] = {};
};

class NoteAnimator {
public:
    static constexpr float kTileHeight = 0.46f, kTileDepth = 0.26f, kHighwayY = -0.12f;

    void build(const GuitarSpec& g, const NoteStyle& style, const std::vector<NoteEvent>& notes, const std::vector<BeatMark>& beats,
               NoteFrame& out) const;
    // Seconds a note takes from where it appears to its string
    static float lookahead(const NoteStyle& s) { return s.spawnDistance / s.travelSpeed; }
    // Centre of a fretted note's tile at a time until due (it rests on its string once due)
    static glm::vec3 tileCentre(const GuitarSpec& g, const NoteStyle& s, int string, int fret, float timeUntil);
    static float tileWidth(const GuitarSpec& g, int fret);  // along the neck
    // Where along the neck an open string's "0" tile sits: at the nut when the nut is in view, else at the left end of
    // the view (open strings are played at the nut), clear of the fretted notes
    static float openTileZ(const NoteStyle& s) { return openBarZ(s) - 1.2f; }  // the "0" lane, just left of the nut bar
    // The nut bar: the real nut when it is in view, else 2.5 cm inside the view's left end (the 0 lane sits left of it)
    static float openBarZ(const NoteStyle& s) {
        const float t = std::clamp((s.viewZ0 - 1.f) / 1.5f, 0.f, 1.f);  // slides off the nut as the view moves up the neck
        return t * (s.viewZ0 + 2.5f);
    }
};

}  // namespace gs::scene
