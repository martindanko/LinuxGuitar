#pragma once
// Chord checking, string by string, shared by the practice judge (chords in songs) and the Chords tab. After a strum:
//   - every note the chord needs must show in the peak spectrum, judged on its "unique" harmonics: the ones no other
//     chord note shares (a string fretted a fret off moves all of them a semitone; a missing string leaves nothing)
//   - strings marked as not played must not ring (their open pitch's unique harmonics must not be among what the
//     strum added)
//   - no other note may sound (a peak at a pitch that isn't a chord note or one of their harmonics)
//   - the pitch classes overall must match (chroma)
// Limits: a note can't be told missing when all its harmonics are also another chord note's (it is an octave, twelfth
// or two octaves above that note), and a note can't be told extra when it is a harmonic of a chord note; the string a
// note was played on isn't known, only its pitch.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

#include "analysis/Analyzer.h"
#include "practice/Timeline.h"

namespace gs {

// The pitch-class similarity a chord needs
inline float clampTolerance(float t) { return std::isfinite(t) ? std::clamp(t, 0.6f, 1.6f) : 1.f; }  // the supported range
inline float chordMatchThreshold(float tolerance) { return 0.86f - 0.06f * clampTolerance(tolerance); }

// sal: salience after the strum (AnalysisFrame::kSalN bins from kSalLo); want[i]: bin i is one of the chord's notes.
// True if bin i stands out against its neighbours that aren't chord notes themselves.
inline bool chordNoteOk(const float* sal, const bool* want, int i, float ratio) {
    constexpr int N = AnalysisFrame::kSalN;
    float nb = 0.f;
    if (i > 0 && !want[i - 1]) nb = std::max(nb, sal[i - 1]);
    if (i + 1 < N && !want[i + 1]) nb = std::max(nb, sal[i + 1]);
    return sal[i] >= ratio * nb;
}

enum class StringCheck : uint8_t { Unused, Ok, Wrong, Rings };  // Rings: a string that should be silent sounded

struct ChordNotesResult {
    StringCheck str[6] = {};
    int heard[6] = {-1, -1, -1, -1, -1, -1};  // a wrong string: the strongest note near the one wanted
    int extra = -1;                           // MIDI of an unwanted note heard, -1 = none
    bool pass = false;                        // every string right, nothing ringing that shouldn't, no extra note
};

// The spectra a chord is judged on, averaged over the analysis windows after the strum (AnalysisFrame::peaks): after =
// everything sounding, added = what the strum added (after minus what rang before it, >= 0; the same as after when
// nothing rang before).
struct ChordSpectra {
    const float* pkAfter;
    const float* pkAdded;
};
// expected[st]: the MIDI note string st must sound, -1 = not played. openMidi[st]: the open pitch of a string that must
// stay silent, -1 = not checked (the practice judge doesn't know which strings a song's chord leaves out); may be null.
// prevMidi[st]: what string st played in the previous chord (-1 = nothing), which it may still be ringing; may be null.
// tolerance: the judging tolerance (0.6 strict .. 1.6 relaxed).
// What is judged on what: strings that must stay silent on everything sounding after the strum (a string left ringing
// from the previous chord is heard, so it counts, whether or not this strum touched it); the chord's notes on
// everything sounding; other notes on what the strum added (a note of the previous chord on a string that is played now
// stops when that string is fretted or struck again).
ChordNotesResult checkChordNotes(const ChordSpectra& sp, const int expected[6], const int openMidi[6], float tolerance,
                                 const int prevMidi[6] = nullptr);
// Whether a note can be judged among the others: it needs a harmonic (1st..8th) that none of the others explains. If
// not, checkChordNotes treats it as present (it can't tell it missing).
bool chordNoteJudgeable(int midi, const std::vector<int>& others);
// Whether a pitch is one the chord's notes make anyway (one of their harmonics 1..16); such a note can't be told extra
bool chordExplains(int midi, const std::vector<int>& notes);
// What a strum added: after minus before, >= 0 (before may be null). Below G3 a note that rang before may be filed a
// semitone off afterwards, so there the strongest of the three nearest semitones before is taken away.
void chordAddedSpectrum(const float* after, const float* before, float* added);

// Pitch-class similarity (0..1) of a chroma vector with the notes (and a little of their harmonics)
float chordChromaSim(const float* chroma, const std::vector<int>& midis);

// A chord shape. Strings 0 = high e .. 5 = low E (as everywhere in the app); fret -1 = not played
struct ChordShape {
    const char* name;
    int fret[6];
    int finger[6];  // 0 = none
    int barre;      // fret of the barre, 0 = none
};
const std::vector<ChordShape>& chordLibrary();  // open chords first, then barre chords

// A song's chords, for the Chords tab's "From song": every event with 3 or more played notes is a chord. The targets
// are the song's own MIDI pitches (its tuning and capo included), the frets are as the tab writes them (relative to
// the capo). The same frets and pitches count once; seq lists the changes in song order (a chord repeated counts
// once, and the last change wraps round to the first).
struct SongChord {
    std::string name;  // the event's chord name, empty if the song has none
    int fret[6];       // -1 = not played
    int midi[6];       // -1 = not played
};
struct SongChords {
    std::vector<SongChord> chords;
    std::vector<int> seq;
    int open[6] = {64, 59, 55, 50, 45, 40};  // each string's open pitch in the song (tuning + capo)
    int capo = 0;
};
SongChords songChords(const SongTimeline& tl);
int chordLibraryOpenCount();

struct ChordVerdict {
    uint64_t id = 0;   // increases with every strum judged
    int target = -1;   // the target id it was judged against (see ChordChecker::setTarget)
    bool pass = false;
    float match = 0;   // pitch-class similarity
    StringCheck str[6] = {};
    int heard[6] = {-1, -1, -1, -1, -1, -1};  // a wrong string: the strongest note near the one wanted
    int extra = -1;                           // an unwanted note that was heard (MIDI), -1 = none
    bool tooQuiet = false;                    // a strum was heard but too quietly to judge (pass is false, nothing else set)
    float levelDb = -120.f;                   // the strum's level (loudest hop), dBFS
};

// Listens for strums and judges each against the target chord. onFrame() runs on the analysis thread.
class ChordChecker {
public:
    // A strum is judged only when its loudest hop reaches this level and this far above the noise floor; quieter ones
    // get a verdict with tooQuiet set (see tests/test_chordcheck: levels and noise floors)
    static constexpr float kMinStrumDb = -60.f, kMinStrumSnrDb = 12.f;
    void configure(double fs, int chromaWindow) {
        std::lock_guard<std::mutex> lk(mu_);
        fs_ = fs;
        Nc_ = (uint64_t)chromaWindow;
    }
    // midi[st] = the note string st must sound, -1 = not played; open[st] = the open pitch of each string (a string
    // not played must stay silent). Returns the target id.
    int setTarget(const int midi[6], const int open[6]);
    void setTolerance(float t) { tol_.store(clampTolerance(t), std::memory_order_relaxed); }
    // Frames are only collected while active; turning it on starts from a clean history
    void setActive(bool on) {
        if (on && !active_.exchange(true, std::memory_order_relaxed)) reset();
        else if (!on) active_.store(false, std::memory_order_relaxed);
    }
    // Forget collected frames and any strum waiting to be judged (the frame clock restarts with the audio)
    void reset() {
        std::lock_guard<std::mutex> lk(mu_);
        frames_.clear();
        pending_ = 0;
    }
    void onFrame(const AnalysisFrame& f);
    ChordVerdict latest() const {
        std::lock_guard<std::mutex> lk(mu_);
        return verdict_;
    }

private:
    struct Fr {
        uint64_t hopEnd;
        float rmsDb, noiseDb;
        float chroma[12];
        float pk[AnalysisFrame::kPkN];
    };
    void judge(uint64_t onset, uint64_t cutoff);

    mutable std::mutex mu_;
    double fs_ = 48000;
    uint64_t Nc_ = 4096;
    std::atomic<float> tol_{1.f};
    std::atomic<bool> active_{false};
    int midi_[6] = {-1, -1, -1, -1, -1, -1};
    int open_[6] = {-1, -1, -1, -1, -1, -1};
    int prev_[6] = {-1, -1, -1, -1, -1, -1};  // the previous target (a string may still ring it)
    int targetId_ = 0;
    std::deque<Fr> frames_;
    uint64_t pending_ = 0;  // onset waiting for enough frames, 0 = none
    ChordVerdict verdict_;
};

}  // namespace gs
