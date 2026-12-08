#pragma once
// Lead-guitar helpers for the Fretboard view's Roles: the song's key and the notes of a chord, as pitch classes.
#include <string>

#include <vector>

#include "analysis/Analyzer.h"
#include "practice/Timeline.h"

namespace gs {

struct SongKey {
    int tonic = 9;      // pitch class, 0 = C
    bool minor = true;
    unsigned pentatonic() const;  // the key's pentatonic scale as a pitch-class mask (bit 0 = C)
};

// Role colors for the fretboard and pitch trail (IM_COL32 order: 0xAABBGGRR).
constexpr unsigned kLeadRoot = 0xFF30A0F0;   // orange: the key's tonic
constexpr unsigned kLeadChord = 0xFFB4C43C;  // teal: the current chord's notes
constexpr unsigned kLeadScale = 0xFFC7D4D9;  // ivory: the rest of the scale

// The song's own key: key: header if it has one; otherwise the key from how long each pitch class sounds
// (Krumhansl-Kessler profiles), with the bass weighted up and the first and last bass notes favoured as the tonic
SongKey findKey(const SongTimeline& tl);

// Pitch classes of a chord name ("Am7", "D/F#", "E5", "Bbmaj7") as a mask; 0 if it doesn't read as a chord
unsigned chordTones(const std::string& name);

// The chord sounding at event ev: the latest named chord at or before it, or the latest three or more notes played
// together. Pitch-class mask (0 = none); label gets the chord's name if it has one.
unsigned chordAt(const SongTimeline& tl, int ev, std::string* label = nullptr);

// Fingers for a run of single notes, one finger per fret: frets[i] (0 = open, -1 = not a single note). The hand
// starts where the first notes fit under four fingers and moves only when a note is out of reach. finger[i]: 0 open
// or none, 1 index .. 4 little finger; pos[i]: the fret under the index finger at that note.
void fingerRun(const std::vector<int>& frets, std::vector<int>& finger, std::vector<int>& pos);

// Fingers for a chord shape: fret[st] per string (0 = high e .. 5 = low E; 0 open, -1 not played). Lower frets get
// lower fingers, and on the same fret the thicker string comes first (G 320003 -> 2 1 0 0 0 3); three or more
// strings on the lowest fret are a barre with the index finger. finger[st]: 0 open / not played / can't be fingered.
void chordFingers(const int fret[6], int finger[6]);

// ---- Pitch trail: how a bend or a vibrato went, from the pitch the analyser heard over a note (frames f0..f1)

struct BendCheck {
    bool heard = false;   // enough clear pitch to judge
    float reached = 0;    // how far it went above the fretted note, in semitones (median of the top, not one spike)
};
BendCheck checkBend(const std::vector<PitchPoint>& pts, uint64_t f0, uint64_t f1, int midi);

struct VibratoCheck {
    bool heard = false;   // enough clear pitch to judge
    int swings = 0;       // half-cycles found (0-2: hardly any vibrato)
    float width = 0;      // average swing, peak to peak, in semitones (0.5 = a quarter tone)
    float rate = 0;       // cycles per second
    float evenness = 0;   // 1 = every swing the same size
};
VibratoCheck checkVibrato(const std::vector<PitchPoint>& pts, uint64_t f0, uint64_t f1, float midi, double sampleRate);

// A short, gentle sentence about it: "bend reached 80% \xc2\xb7 aim a little higher", "vibrato: even, \xc2\xbc tone"
// (English; the caller translates through tr() with these as format strings)
std::string describeBend(const BendCheck& b, float target = 2.f);
std::string describeVibrato(const VibratoCheck& v);

}  // namespace gs
