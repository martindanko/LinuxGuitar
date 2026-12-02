// Chord checking across the built-in chord library, on synthetic strums (the app's reference synth):
//   correct        every chord played right passes (default tolerance)
//   missing tone   each played string left out in turn
//   extra note     a note a semitone above the top note added
//   muted leakage  the strings marked "not played" strummed open
//   one fret off   each fretted note one fret sharp, and one fret flat
// A missing or wrong note is only counted as detectable when no other string sounds the note it should have played an
// octave, twelfth or two octaves lower (then the lower note's overtones fill its place; see ChordCheck.h). The
// practice judge uses the same check, so its verdicts on the same strums must agree with the Chords tab's.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "analysis/Analyzer.h"
#include "practice/ChordCheck.h"
#include "practice/PluckSynth.h"
#include "practice/Practice.h"
#include "song/Song.h"

using namespace gs;

static const int kOpen[6] = {64, 59, 55, 50, 45, 40};
static const double FS = 48000;
static int g_fail = 0;
#define CHECK(c, ...)                             \
    do {                                          \
        if (!(c)) {                               \
            std::printf("  [FAIL] " __VA_ARGS__); \
            std::printf("\n");                    \
            ++g_fail;                             \
        }                                         \
    } while (0)

// A down strum (low strings first, 12 ms apart) 0.3 s in. played[st]: the note on string st, -1 = silent; extra
// notes go to free voices.
static std::vector<float> strumAudio(const int played[6], const std::vector<int>& extra = {}) {
    PluckSynth syn;
    syn.prepare(FS);
    int d = 0;
    for (int st = 5; st >= 0; --st)
        if (played[st] >= 0) {
            syn.noteOn(st, played[st], 0.8f, (int)(0.3 * FS) + d, (int)(1.5 * FS));
            d += (int)(0.012 * FS);
        }
    for (int m : extra) syn.noteOn(-1, m, 0.8f, (int)(0.3 * FS) + d, (int)(1.5 * FS));
    std::vector<float> out((size_t)(1.2 * FS), 0.f), L(256), R(256);
    for (size_t i = 0; i < out.size(); i += 256) {
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        syn.render(L.data(), R.data(), 256, 0.5f);
        std::copy(L.begin(), L.end(), out.begin() + i);
    }
    return out;
}

static ChordVerdict check(const int target[6], const std::vector<float>& audio, float tol) {
    Analyzer an;
    an.configure(FS);
    ChordChecker cc;
    cc.configure(FS, an.chromaWindow());
    cc.setActive(true);
    cc.setTolerance(tol);
    cc.setTarget(target, kOpen);
    an.setFrameCallback([&](const AnalysisFrame& f) { cc.onFrame(f); });
    an.processOffline(audio.data(), audio.size());
    return cc.latest();
}

// The practice judge on the same audio: one chord event at the strum
static bool practiceHit(const int target[6], const std::vector<float>& audio, float tol) {
    Analyzer an;
    an.configure(FS);
    Practice pr(an);
    pr.prepare(FS, 0);
    an.setFrameCallback([&](const AnalysisFrame& f) { pr.onAnalysisFrame(f); });
    pr.setEndBeats(0);
    pr.tolerance = tol;
    auto tl = std::make_shared<SongTimeline>();
    tl->song = std::make_shared<Song>();
    TimelineEvent e;
    e.time = 0.3;
    e.dur = 0.5;
    e.judged = true;
    for (int st = 0; st < 6; ++st)
        if (target[st] >= 0) {
            TimelineNote n;
            n.string = st;
            n.midi = target[st];
            tl->notes.push_back(n);
        }
    e.noteCount = (int)tl->notes.size();
    tl->events.push_back(e);
    tl->barTimes = {0.0};
    tl->length = 1.0;
    tl->judgedCount = 1;
    pr.loadTimeline(tl);
    auto& pa = pr.audio();
    pa.countIn = false;
    pa.metronome = false;
    pa.reference = false;
    pr.play();
    std::vector<float> L(256), R(256), in(256);
    uint64_t clock = 0;
    for (int k = 0; k < (int)(3 * FS / 256); ++k) {
        for (int i = 0; i < 256; ++i) in[i] = clock + i < audio.size() ? audio[clock + i] : 0.f;
        an.processOffline(in.data(), 256);
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        pa.process(L.data(), R.data(), 256, clock);
        clock += 256;
    }
    std::vector<EventResult> res;
    PracticeStats st;
    pr.snapshot(res, st);
    const Judge j = res.empty() ? Judge::Pending : res[0].judge;
    return j == Judge::Perfect || j == Judge::Good || j == Judge::Ok;
}

// Whether a note left out (or moved) can be told missing: no other sounding note lies an octave, twelfth or two
// octaves below it
static bool detectable(int missing, const int sounding[6]) {
    for (int st = 0; st < 6; ++st) {
        if (sounding[st] < 0) continue;
        const int d = missing - sounding[st];
        if (d == 0 || d == 12 || d == 19 || d == 24) return false;
    }
    return true;
}

struct Tally {
    int n = 0, caught = 0, detN = 0, detCaught = 0;
    void add(bool det, bool wasCaught) {
        ++n;
        caught += wasCaught;
        if (det) {
            ++detN;
            detCaught += wasCaught;
        }
    }
};

// "From song": the targets are the song's own pitches (custom tuning, capo), the frets as the tab writes them; a strum
// at those pitches passes, the same frets in the Tuner page's standard tuning don't match it
static void testSongChords() {
    std::printf("== Chords from a song (custom tuning, capo) ==\n");
    struct Case {
        const char* name;
        const char* gtab;
    } cases[] = {
        {"drop D", "bpm: 80\ntuning: D2 A2 D3 G3 B3 E4\n---\n[D]/2v [D]v | [G]/2v [G]v |\n"},
        {"capo 2", "bpm: 80\ncapo: 2\n---\n[G]/2v [G]v | [C]/2v [C]v | [D]/2v [D]v |\n"},
        {"open G, capo 3", "bpm: 80\ntuning: D2 G2 D3 G3 B3 D4\ncapo: 3\n---\n[Open:000000]/2v [Two:222222]v |\n"},
    };
    for (const Case& c : cases) {
        auto song = std::make_shared<Song>();
        std::string err;
        if (!parseGtab(c.gtab, *song, err)) {
            CHECK(false, "%s: parse failed: %s", c.name, err.c_str());
            continue;
        }
        auto tl = SongTimeline::build(song, 0);
        const SongChords sc = songChords(*tl);
        CHECK(!sc.chords.empty(), "%s: no chords found", c.name);
        CHECK(sc.capo == song->capo, "%s: capo %d, song has %d", c.name, sc.capo, song->capo);
        for (int st = 0; st < 6; ++st)
            CHECK(sc.open[st] == song->tuning[st] + song->capo, "%s: string %d open %d, expected %d", c.name, st + 1, sc.open[st],
                  song->tuning[st] + song->capo);
        int checked = 0;
        for (const SongChord& ch : sc.chords) {
            // Target pitches = the song's pitches for the drawn frets
            for (int st = 0; st < 6; ++st)
                if (ch.fret[st] >= 0)
                    CHECK(ch.midi[st] == song->midiOf(st, ch.fret[st]), "%s %s: string %d fret %d target %d, song plays %d", c.name,
                          ch.name.c_str(), st + 1, ch.fret[st], ch.midi[st], song->midiOf(st, ch.fret[st]));
            // A strum at the song's pitches passes against those targets
            const ChordVerdict v = check(ch.midi, strumAudio(ch.midi), 1.f);
            if (!v.pass) {
                std::printf("    %s %s: notes", c.name, ch.name.c_str());
                for (int st = 5; st >= 0; --st) std::printf(" %d", ch.midi[st]);
                std::printf(" -> match %.2f extra %d strings", v.match, v.extra);
                for (int st = 5; st >= 0; --st) std::printf(" %d", (int)v.str[st]);
                std::printf("\n");
            }
            CHECK(v.pass, "%s %s: the song's own chord was rejected", c.name, ch.name.c_str());
            // ... and the same frets read in standard tuning without capo are different pitches (what the old code
            // used as targets)
            int stdM[6];
            bool differs = false;
            for (int st = 0; st < 6; ++st) {
                stdM[st] = ch.fret[st] < 0 ? -1 : kOpen[st] + ch.fret[st];
                differs |= stdM[st] != ch.midi[st];
            }
            if (differs) CHECK(!check(stdM, strumAudio(ch.midi), 1.f).pass, "%s %s: standard-tuning targets also passed", c.name, ch.name.c_str());
            ++checked;
        }
        std::printf("  %-16s %zu chords, %zu changes, targets match the song's pitches (%d checked)\n", c.name, sc.chords.size(),
                    sc.seq.size(), checked);
    }
}

// A chord change where a string the new chord leaves out still rings from the previous chord: the Chords tab judges
// what is heard after the strum, so that string fails ("rings: mute it"), whether or not the new strum touched it.
// Damped (it stopped before the change), the same change passes.
static void testTransitions() {
    std::printf("== Changes with a string left ringing ==\n");
    const auto& lib = chordLibrary();
    auto find = [&](const char* n) {
        for (const ChordShape& c : lib)
            if (std::string(c.name) == n) return &c;
        return &lib[0];
    };
    struct Pair {
        const char* from;
        const char* to;
    } pairs[] = {{"C", "D"}, {"G", "D"}, {"A", "D"}, {"C", "Dm"}, {"G", "Dm"}, {"E", "C"}};
    for (const Pair& pr : pairs) {
        const ChordShape &a = *find(pr.from), &b = *find(pr.to);
        int ma[6], mb[6];
        for (int st = 0; st < 6; ++st) {
            ma[st] = a.fret[st] < 0 ? -1 : kOpen[st] + a.fret[st];
            mb[st] = b.fret[st] < 0 ? -1 : kOpen[st] + b.fret[st];
        }
        int ringing = -1;  // the string the second chord leaves out that the first played
        for (int st = 5; st >= 0 && ringing < 0; --st)
            if (mb[st] < 0 && ma[st] >= 0) ringing = st;
        if (ringing < 0) continue;
        for (bool damped : {false, true}) {
            const double gapAt = 0.8;  // the change comes half a second after the first strum
            PluckSynth syn;
            syn.prepare(FS);
            int d = 0;
            for (int st = 5; st >= 0; --st)
                if (ma[st] >= 0) {
                    // the strings the second chord plays are fretted / struck again; the left-out one rings on unless damped
                    const double len = st == ringing && !damped ? 3.0 : 0.45;
                    syn.noteOn(st, ma[st], 0.8f, (int)(0.3 * FS) + d, (int)(len * FS));
                    d += (int)(0.012 * FS);
                }
            d = 0;
            for (int st = 5; st >= 0; --st)
                if (mb[st] >= 0) {
                    syn.noteOn(st, mb[st], 0.8f, (int)(gapAt * FS) + d, (int)(1.5 * FS));
                    d += (int)(0.012 * FS);
                }
            std::vector<float> audio((size_t)(2.4 * FS), 0.f), L(256), R(256);
            for (size_t i = 0; i < audio.size(); i += 256) {
                std::fill(L.begin(), L.end(), 0.f);
                std::fill(R.begin(), R.end(), 0.f);
                syn.render(L.data(), R.data(), 256, 0.5f);
                std::copy(L.begin(), L.end(), audio.begin() + i);
            }
            Analyzer an;
            an.configure(FS);
            ChordChecker cc;
            cc.configure(FS, an.chromaWindow());
            cc.setActive(true);
            cc.setTarget(ma, kOpen);
            const int targetB = cc.setTarget(mb, kOpen);  // the change: the checker now remembers what each string played
            an.setFrameCallback([&](const AnalysisFrame& f) { cc.onFrame(f); });
            an.processOffline(audio.data(), audio.size());
            const ChordVerdict v = cc.latest();
            std::printf("  %-2s -> %-2s string %d %s: %s (string %d marked %s)\n", pr.from, pr.to, ringing + 1,
                        damped ? "damped " : "ringing", v.pass ? "passed" : "failed", ringing + 1,
                        v.str[ringing] == StringCheck::Rings ? "rings" : "ok");
            CHECK(v.target == targetB, "%s -> %s: no verdict for the second chord", pr.from, pr.to);
            if (damped) CHECK(v.pass, "%s -> %s with string %d damped: rejected", pr.from, pr.to, ringing + 1);
            else
                CHECK(!v.pass && v.str[ringing] == StringCheck::Rings, "%s -> %s with string %d ringing on: not reported", pr.from,
                      pr.to, ringing + 1);
        }
    }
}

// Strums at different levels and noise floors (input gain): every strum the analyzer hears gets a verdict; one loud
// enough is judged right (correct passes, a fret off fails), a quieter one is reported as too quiet, never judged wrong
static void testLevels() {
    std::printf("== Strum level and noise floor ==\n");
    const auto& lib = chordLibrary();
    const char* names[] = {"C", "G", "Am", "E"};
    for (float noiseDb : {-85.f, -70.f, -55.f}) {
        for (float levelDb : {-20.f, -35.f, -45.f, -48.f, -50.f, -52.f, -58.f, -66.f}) {
            int heard = 0, quiet = 0, rightOk = 0, wrongCaught = 0, judged = 0, n = 0;
            for (const char* nm : names) {
                const ChordShape* c = &lib[0];
                for (const ChordShape& x : lib)
                    if (std::string(x.name) == nm) c = &x;
                int m[6], w[6];
                for (int st = 0; st < 6; ++st) m[st] = c->fret[st] < 0 ? -1 : kOpen[st] + c->fret[st];
                std::copy(m, m + 6, w);
                for (int st = 0; st < 6; ++st)
                    if (c->fret[st] > 0) {
                        ++w[st];
                        break;
                    }
                for (int wrong = 0; wrong < 2; ++wrong) {
                    std::vector<float> a = strumAudio(wrong ? w : m);
                    // scale so the loudest 256-sample hop is at levelDb, then add the noise floor
                    double pk = 0;
                    for (size_t i = 0; i + 256 <= a.size(); i += 256) {
                        double e = 0;
                        for (size_t k = 0; k < 256; ++k) e += a[i + k] * a[i + k];
                        pk = std::max(pk, std::sqrt(e / 256));
                    }
                    const float g = (float)(std::pow(10.0, levelDb / 20.0) / std::max(pk, 1e-9));
                    std::mt19937 rng(5);
                    std::normal_distribution<float> N(0.f, (float)std::pow(10.0, noiseDb / 20.0));
                    for (float& v : a) v = v * g + N(rng);
                    const ChordVerdict v = check(m, a, 1.f);
                    ++n;
                    if (!v.id) continue;
                    ++heard;
                    if (v.tooQuiet) {
                        ++quiet;
                        continue;
                    }
                    ++judged;
                    if (!wrong && v.pass) ++rightOk;
                    if (wrong && !v.pass) ++wrongCaught;
                }
            }
            const int judgedRight = judged ? rightOk + wrongCaught : 0;
            std::printf("  noise %3.0f dB, strum %3.0f dBFS: heard %d/%d, too quiet %d, judged %d (right %d/%d)\n", noiseDb, levelDb,
                        heard, n, quiet, judged, judgedRight, judged);
            CHECK(judgedRight == judged, "noise %.0f, strum %.0f dBFS: %d of %d judged strums judged wrongly", noiseDb, levelDb,
                  judged - judgedRight, judged);
            if (levelDb >= -45.f) CHECK(judged == n, "noise %.0f, strum %.0f dBFS: only %d/%d judged", noiseDb, levelDb, judged, n);
        }
    }
}

// The too-quiet path directly: an onset whose strum stays below the checker's level gets a "too quiet" verdict (not
// nothing, and not a wrong verdict); a loud one is judged
static void testTooQuietVerdict() {
    std::printf("== Too quiet to judge ==\n");
    for (float level : {-66.f, -40.f}) {
        ChordChecker cc;
        cc.configure(FS, 4096);
        cc.setActive(true);
        const int m[6] = {64, 60, 55, 52, 48, -1};
        cc.setTarget(m, kOpen);
        for (int k = 0; k < 120; ++k) {
            AnalysisFrame f;
            f.hopEnd = (uint64_t)(k + 1) * 256;
            f.noiseDb = -90.f;
            f.rmsDb = k >= 20 ? level : -90.f;
            f.onset = k == 20;
            f.onsetFrame = 20 * 256;
            cc.onFrame(f);
        }
        const ChordVerdict v = cc.latest();
        std::printf("  strum at %.0f dBFS: %s\n", level, !v.id ? "no verdict" : v.tooQuiet ? "too quiet" : "judged");
        CHECK(v.id > 0, "strum at %.0f dBFS: no verdict", level);
        CHECK(v.tooQuiet == (level < ChordChecker::kMinStrumDb), "strum at %.0f dBFS: too quiet %d", level, (int)v.tooQuiet);
        CHECK(!v.tooQuiet || !v.pass, "a too-quiet strum passed");
    }
}

int main() {
    testTooQuietVerdict();
    if (getenv("GS_ONLY_LEVELS")) {
        testLevels();
        return g_fail ? 1 : 0;
    }
    testSongChords();
    testLevels();
    testTransitions();
    const auto& lib = chordLibrary();
    for (float tol : {1.0f, 0.6f, 1.6f}) {
        std::printf("== tolerance %.1f ==\n", tol);
        int correctPass = 0;
        Tally missing, extra, below, above, leak, sharp, flat;
        int agree = 0, agreeN = 0;
        for (const ChordShape& c : lib) {
            int m[6];
            for (int st = 0; st < 6; ++st) m[st] = c.fret[st] < 0 ? -1 : kOpen[st] + c.fret[st];
            // correct
            {
                auto a = strumAudio(m);
                const ChordVerdict v = check(m, a, tol);
                if (v.id && v.pass) ++correctPass;
                else if (tol == 1.0f) {
                    std::printf("    %s played right: rejected (match %.2f, extra %d) strings", c.name, v.match, v.extra);
                    for (int st = 0; st < 6; ++st) std::printf(" %d", (int)v.str[st]);
                    std::printf("\n");
                }
                if (tol == 1.0f) {
                    ++agreeN;
                    agree += (practiceHit(m, a, tol) == (v.id && v.pass));
                }
            }
            // a tone missing
            for (int st = 0; st < 6; ++st) {
                if (m[st] < 0) continue;
                int p[6];
                std::copy(m, m + 6, p);
                p[st] = -1;
                const ChordVerdict v = check(m, strumAudio(p), tol);
                missing.add(detectable(m[st], p), !v.pass);
            }
            // an extra note: a semitone above the top note
            {
                const int top = *std::max_element(m, m + 6);
                extra.add(true, !check(m, strumAudio(m, {top + 1}), tol).pass);
            }
            // an extra fretted note well outside the chord's span: 5-9 semitones below its lowest note and above its
            // top note (the first such pitch the chord's own harmonics don't make)
            {
                std::vector<int> notes;
                for (int st = 0; st < 6; ++st)
                    if (m[st] >= 0) notes.push_back(m[st]);
                const int low = *std::min_element(notes.begin(), notes.end()), top = *std::max_element(notes.begin(), notes.end());
                for (int d = 5; d <= 9; ++d)
                    if (low - d >= 40 && !chordExplains(low - d, notes)) {
                        const ChordVerdict v = check(m, strumAudio(m, {low - d}), tol);
                        below.add(true, !v.pass);
                        if (tol == 1.0f && v.pass) std::printf("    %s with an extra %d (below) passed\n", c.name, low - d);
                        break;
                    }
                for (int d = 5; d <= 9; ++d)
                    if (top + d <= 88 && !chordExplains(top + d, notes)) {
                        const ChordVerdict v = check(m, strumAudio(m, {top + d}), tol);
                        above.add(true, !v.pass);
                        if (tol == 1.0f && v.pass) std::printf("    %s with an extra %d (above) passed\n", c.name, top + d);
                        break;
                    }
            }
            // the strings marked "not played" strummed open
            {
                int p[6];
                std::copy(m, m + 6, p);
                bool any = false, det = false;
                for (int st = 0; st < 6; ++st)
                    if (m[st] < 0) {
                        p[st] = kOpen[st];
                        any = true;
                    }
                if (any) {
                    for (int st = 0; st < 6; ++st)
                        if (m[st] < 0 && detectable(kOpen[st], m)) det = true;
                    // detectable: the open pitch isn't itself one of the chord's notes (or an octave / twelfth below one)
                    for (int st = 0; st < 6; ++st)
                        if (m[st] < 0) {
                            bool inChord = false;
                            for (int k = 0; k < 6; ++k) inChord |= m[k] == kOpen[st];
                            det = det || !inChord;
                        }
                    const ChordVerdict v = check(m, strumAudio(p), tol);
                    leak.add(det, !v.pass);
                    if (tol == 1.0f && det && v.pass) std::printf("    %s with the muted strings ringing passed\n", c.name);
                }
            }
            // each fretted note a fret sharp / flat (not barre notes: the barre finger moves them all)
            for (int st = 0; st < 6; ++st) {
                if (c.fret[st] <= 0 || c.fret[st] == c.barre) continue;
                for (int dir : {1, -1}) {
                    int p[6];
                    std::copy(m, m + 6, p);
                    p[st] += dir;
                    int rest[6];
                    std::copy(p, p + 6, rest);
                    rest[st] = -1;
                    // The wrong note is caught either because the right one is missing or because the new one is extra
                    const bool det = detectable(m[st], rest) || detectable(p[st], m);
                    const ChordVerdict v = check(m, strumAudio(p), tol);
                    (dir > 0 ? sharp : flat).add(det, !v.pass);
                    if (tol == 1.0f && det && v.pass)
                        std::printf("    %s with string %d a fret %s passed\n", c.name, st + 1, dir > 0 ? "sharp" : "flat");
                }
            }
        }
        auto row = [](const char* what, const Tally& t) {
            std::printf("  %-26s caught %2d/%2d  (detectable %2d/%2d)\n", what, t.caught, t.n, t.detCaught, t.detN);
        };
        std::printf("  %-26s %d/%zu\n", "played right, passed", correctPass, lib.size());
        row("a tone missing", missing);
        row("an extra note", extra);
        row("extra, below the chord", below);
        row("extra, above the chord", above);
        row("muted strings ringing", leak);
        row("a note a fret sharp", sharp);
        row("a note a fret flat", flat);
        if (tol == 1.0f) {
            std::printf("  practice judge agrees with the Chords tab on %d/%d\n", agree, agreeN);
            CHECK(correctPass == (int)lib.size(), "%d/%zu chords played right passed", correctPass, lib.size());
            CHECK(agree == agreeN, "practice judge and Chords tab disagree on %d chords", agreeN - agree);
        } else if (tol > 1.f) {
            CHECK(correctPass == (int)lib.size(), "relaxed: %d/%zu chords played right passed", correctPass, lib.size());
        }
        // Detectable errors must be caught (strict and default); relaxed lets more through by design
        if (tol <= 1.f) {
            auto need = [&](const char* what, const Tally& t, float rate) {
                CHECK(t.detN == 0 || t.detCaught >= rate * t.detN, "tolerance %.1f, %s: caught %d/%d detectable", tol, what,
                      t.detCaught, t.detN);
            };
            need("a tone missing", missing, 0.9f);
            need("an extra note", extra, 0.9f);
            need("extra, below the chord", below, 0.9f);
            need("extra, above the chord", above, 0.9f);
            need("muted strings ringing", leak, 0.9f);
            need("a fret sharp", sharp, 0.9f);
            need("a fret flat", flat, 0.9f);
        }
    }
    std::printf(g_fail ? "\n%d check(s) FAILED\n" : "\nAll tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
