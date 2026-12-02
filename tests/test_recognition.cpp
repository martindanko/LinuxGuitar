// Recognition regressions for the practice judge, on synthetic plucks (the app's reference synth):
//   - single notes played one or two octaves off must not pass (also when there is no pitch reading, and with weak
//     attacks), the right note must
//   - fast repeated notes of the same pitch: an event must not take the next event's attack when the first is missing,
//     at strict, default and relaxed tolerance
//   - detuned notes and noisy attacks
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "analysis/Analyzer.h"
#include "practice/PluckSynth.h"
#include "practice/Practice.h"

using namespace gs;

static int g_fail = 0;
#define CHECK(c, ...)                             \
    do {                                          \
        if (!(c)) {                               \
            std::printf("  [FAIL] " __VA_ARGS__); \
            std::printf("\n");                    \
            ++g_fail;                             \
        }                                         \
    } while (0)

static const double FS = 48000;

struct Ev {
    double t;
    std::vector<int> midis;
};
struct Play {
    double t;
    int midi;
    float vel = 0.8f;
    double cents = 0;  // detuning
};

static std::shared_ptr<SongTimeline> timeline(const std::vector<Ev>& evs) {
    auto tl = std::make_shared<SongTimeline>();
    tl->song = std::make_shared<Song>();
    for (const Ev& v : evs) {
        TimelineEvent e;
        e.time = v.t;
        e.dur = 0.1;
        e.firstNote = (int)tl->notes.size();
        e.noteCount = (int)v.midis.size();
        e.judged = true;
        for (size_t k = 0; k < v.midis.size(); ++k) {
            TimelineNote n;
            n.string = (int)k;
            n.midi = v.midis[k];
            tl->notes.push_back(n);
        }
        tl->events.push_back(e);
    }
    tl->barTimes = {0.0};
    tl->length = evs.back().t + 1.5;
    tl->judgedCount = (int)evs.size();
    tl->endBeats = 0;
    return tl;
}

// Synthesizes the plucks (with optional noise) and judges them against the events
static std::vector<EventResult> judgeAudio(const std::vector<Ev>& evs, const std::vector<float>& audio, float tolerance,
                                           float clarityMin);

static std::vector<EventResult> judge(const std::vector<Ev>& evs, const std::vector<Play>& plays, float tolerance = 1.f,
                                      float clarityMin = 0.8f, float noiseRms = 0.f) {
    PluckSynth syn;
    syn.prepare(FS);
    for (const Play& p : plays) {
        // Detuning: the synth plays whole MIDI notes, so a detuned note is resampled afterwards (below) when cents != 0
        syn.noteOn(-1, p.midi, p.vel, (int)(p.t * FS), (int)(0.6 * FS));
    }
    const double len = evs.back().t + 2.0;
    std::vector<float> audio((size_t)(len * FS), 0.f);
    {
        std::vector<float> L(256), R(256);
        for (size_t i = 0; i < audio.size(); i += 256) {
            std::fill(L.begin(), L.end(), 0.f);
            std::fill(R.begin(), R.end(), 0.f);
            syn.render(L.data(), R.data(), 256, 0.5f);
            for (size_t k = 0; k < 256 && i + k < audio.size(); ++k) audio[i + k] = L[k];
        }
    }
    double cents = plays.empty() ? 0 : plays[0].cents;
    if (cents != 0) {  // pitch the whole take by resampling (all plays share the detuning)
        const double r = std::pow(2.0, cents / 1200.0);
        std::vector<float> o(audio.size(), 0.f);
        for (size_t i = 0; i < o.size(); ++i) {
            const double src = i * r;
            const size_t k = (size_t)src;
            if (k + 1 >= audio.size()) break;
            const double f = src - k;
            o[i] = (float)(audio[k] * (1 - f) + audio[k + 1] * f);
        }
        audio.swap(o);
    }
    if (noiseRms > 0) {
        std::mt19937 rng(11);
        std::normal_distribution<float> N(0.f, noiseRms);
        for (float& v : audio) v += N(rng);
    }
    return judgeAudio(evs, audio, tolerance, clarityMin);
}

// Judges given audio against the events
static std::vector<EventResult> judgeAudio(const std::vector<Ev>& evs, const std::vector<float>& audio, float tolerance,
                                           float clarityMin) {
    Analyzer an;
    an.configure(FS);
    Practice pr(an);
    pr.prepare(FS, 0);
    an.setFrameCallback([&](const AnalysisFrame& f) { pr.onAnalysisFrame(f); });
    pr.setEndBeats(0);
    pr.tolerance = tolerance;
    pr.pitchClarityMin = clarityMin;
    pr.loadTimeline(timeline(evs));
    auto& pa = pr.audio();
    pa.countIn = false;
    pa.metronome = false;
    pa.reference = false;
    pa.waitMode = false;
    pa.speed = 1.f;
    pr.play();
    std::vector<float> L(256), R(256);
    uint64_t clock = 0;
    double extra = 0;
    while (clock < audio.size() + 2 * FS) {
        std::vector<float> in(256, 0.f);
        for (int i = 0; i < 256; ++i)
            if (clock + i < audio.size()) in[i] = audio[clock + i];
        an.processOffline(in.data(), 256);
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        pa.process(L.data(), R.data(), 256, clock);
        clock += 256;
        if (pa.state() == TransportState::Finished) extra += 256 / FS;
        if (extra > 1.0) break;
    }
    std::vector<EventResult> res;
    PracticeStats st;
    pr.snapshot(res, st);
    return res;
}

static bool hit(Judge j) { return j == Judge::Perfect || j == Judge::Good || j == Judge::Ok; }

static void testOctaves() {
    std::printf("== Single notes an octave or two off ==\n");
    struct Mode {
        const char* name;
        float clarityMin, vel;
    } modes[] = {{"with pitch reading", 0.8f, 0.8f}, {"no pitch reading", 2.f, 0.8f}, {"weak attack, no pitch", 2.f, 0.15f}};
    for (const Mode& m : modes) {
        int right = 0, rightN = 0, wrongPass = 0, wrongN = 0;
        for (int target : {45, 50, 52, 55, 57, 59, 62, 64, 67, 69, 72}) {
            {
                auto r = judge({{0.5, {target}}}, {{0.5, target, m.vel}}, 1.f, m.clarityMin);
                ++rightN;
                if (hit(r[0].judge)) ++right;
                else std::printf("    %s: %d played right judged %s\n", m.name, target, judgeName(r[0].judge));
            }
            for (int off : {-24, -12, 12, 24}) {
                const int played = target + off;
                if (played < 40 || played > 88) continue;  // a guitar's range
                auto r = judge({{0.5, {target}}}, {{0.5, played, m.vel}}, 1.f, m.clarityMin);
                ++wrongN;
                if (hit(r[0].judge)) {
                    ++wrongPass;
                    std::printf("    %s: expected %d, played %d (%+d) passed\n", m.name, target, played, off);
                }
            }
        }
        std::printf("  %-24s right note passed %d/%d, octave off passed %d/%d\n", m.name, right, rightN, wrongPass, wrongN);
        CHECK(wrongPass == 0, "%s: %d notes an octave or two off were accepted", m.name, wrongPass);
        CHECK(right >= rightN - (m.vel < 0.5f ? 2 : 0), "%s: only %d/%d right notes passed", m.name, right, rightN);
    }
}

// A decaying tone made of given harmonics of f0 (amps[0] = fundamental)
static std::vector<float> tone(double f0, const std::vector<float>& amps, double at = 0.5, double len = 2.0) {
    std::vector<float> x((size_t)(len * FS), 0.f);
    for (size_t i = (size_t)(at * FS); i < x.size(); ++i) {
        const double t = i / FS - at;
        double v = 0;
        for (size_t h = 0; h < amps.size(); ++h) v += amps[h] * std::exp(-t * (1.5 + 0.4 * h)) * std::sin(2 * M_PI * f0 * (h + 1) * t);
        x[i] = (float)(0.15 * v * std::min(1.0, t / 0.002));
    }
    return x;
}

static double hz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

// The period detector itself can land an octave off: a low note whose fundamental and odd harmonics are weak looks
// periodic at twice its frequency, so MPM reports the note an octave up. If that is the expected note, the direct
// pitch route must still notice the octave. Right notes with strong harmonics must pass.
static void testDirectPitchOctave() {
    std::printf("== Octave errors on the direct pitch route ==\n");
    // The note an octave below, made of mostly even harmonics: MPM tends to read it an octave up
    const std::vector<float> evenHeavy = {0.15f, 1.f, 0.12f, 0.6f, 0.05f, 0.3f, 0.02f, 0.15f};
    // Right notes, strong upper harmonics (bright pick, bridge pickup)
    const std::vector<float> bright = {0.4f, 1.f, 0.8f, 0.7f, 0.5f, 0.4f, 0.3f, 0.2f};
    int fooled = 0, passedWrong = 0, n = 0, rightOk = 0, rightN = 0;
    for (int target : {52, 55, 57, 59, 62, 64, 67, 69}) {
        {
            auto r = judgeAudio({{0.5, {target}}}, tone(hz(target - 12), evenHeavy), 1.f, 0.8f);
            ++n;
            const bool mpmSaysTarget = std::fabs(r[0].detectedMidi - target) <= 0.5f;
            fooled += mpmSaysTarget;
            if (hit(r[0].judge)) {
                ++passedWrong;
                std::printf("    expected %d, played %d (MPM read %.2f): passed\n", target, target - 12, r[0].detectedMidi);
            }
        }
        {
            auto r = judgeAudio({{0.5, {target}}}, tone(hz(target), bright), 1.f, 0.8f);
            ++rightN;
            if (hit(r[0].judge)) ++rightOk;
            else std::printf("    %d played right (bright) judged %s\n", target, judgeName(r[0].judge));
        }
    }
    std::printf("  octave below with weak odd harmonics: MPM read the expected note %d/%d times, accepted %d/%d\n", fooled, n,
                passedWrong, n);
    std::printf("  right notes with strong harmonics: %d/%d passed\n", rightOk, rightN);
    CHECK(fooled > 0, "the test tone never made MPM report the expected note (the test doesn't exercise the route)");
    CHECK(passedWrong == 0, "%d octave errors accepted on the direct pitch route", passedWrong);
    CHECK(rightOk == rightN, "%d/%d right notes with strong harmonics passed", rightOk, rightN);
}

// Same pitch repeated fast, the first attack missing: the first event must be missed and must not take the second
// event's attack (which would make the second one missed instead)
static void testRepeatedNotes() {
    std::printf("== Fast repeated notes, first one missing ==\n");
    for (double dt : {0.125, 0.1}) {
        for (float tol : {0.6f, 1.f, 1.6f}) {
            std::vector<Ev> evs;
            std::vector<Play> plays;
            for (int k = 0; k < 6; ++k) {
                evs.push_back({0.5 + k * dt, {57}});
                if (k > 0) plays.push_back({0.5 + k * dt, 57});
            }
            auto r = judge(evs, plays, tol);
            int hits = 0;
            for (int k = 1; k < 6; ++k) hits += hit(r[k].judge);
            std::printf("  every %.0f ms, tolerance %.1f: first %s, then %d/5 hit\n", dt * 1000, tol, judgeName(r[0].judge), hits);
            CHECK(!hit(r[0].judge), "every %.0f ms, tolerance %.1f: the missing first note was judged a hit", dt * 1000, tol);
            CHECK(hits == 5, "every %.0f ms, tolerance %.1f: %d/5 of the played notes hit", dt * 1000, tol, hits);
        }
    }
}

// Detuned (out-of-tune guitar) and noisy attacks
static void testDetuneAndNoise() {
    std::printf("== Detuned and noisy ==\n");
    for (double c : {-30.0, -15.0, 15.0, 30.0}) {
        int ok = 0;
        for (int target : {45, 55, 64}) ok += hit(judge({{0.5, {target}}}, {{0.5, target, 0.8f, c}})[0].judge);
        std::printf("  %+3.0f cents: %d/3 hit\n", c, ok);
        CHECK(ok == 3, "%+.0f cents out: %d/3 hit", c, ok);
    }
    // A semitone off is a wrong note
    {
        int pass = 0;
        for (int target : {45, 55, 64}) pass += hit(judge({{0.5, {target}}}, {{0.5, target, 0.8f, 100.0}})[0].judge);
        std::printf("  a semitone sharp: %d/3 passed\n", pass);
        CHECK(pass == 0, "a semitone sharp passed %d/3", pass);
    }
    for (float noise : {0.003f, 0.01f}) {
        int ok = 0, wrong = 0;
        for (int target : {45, 55, 64}) {
            ok += hit(judge({{0.5, {target}}}, {{0.5, target, 0.5f}}, 1.f, 0.8f, noise)[0].judge);
            wrong += hit(judge({{0.5, {target}}}, {{0.5, target + 12, 0.5f}}, 1.f, 0.8f, noise)[0].judge);
        }
        std::printf("  noise rms %.3f: right %d/3, an octave up passed %d/3\n", noise, ok, wrong);
        CHECK(ok == 3, "noise %.3f: %d/3 right notes hit", noise, ok);
        CHECK(wrong == 0, "noise %.3f: %d/3 octave errors passed", noise, wrong);
    }
}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "octave") testOctaves();
    if (only.empty() || only == "mpm") testDirectPitchOctave();
    if (only.empty() || only == "repeat") testRepeatedNotes();
    if (only.empty() || only == "detune") testDetuneAndNoise();
    std::printf(g_fail ? "\n%d check(s) FAILED\n" : "\nAll tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
