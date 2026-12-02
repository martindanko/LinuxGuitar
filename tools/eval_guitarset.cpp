// Measures the practice judge on GuitarSet (real recordings with per-string note annotations).
//
// For each recording, the annotated notes become the "song" (notes starting within 60 ms on different strings form
// one chord), the audio is fed through the real Analyzer + Practice judge, and two runs are compared:
//   correct  - expected notes = what was played
//   altered  - the highest-pitched note of each event (by MIDI number) moved by a semitone, alternately up and down:
//              what a player hitting one wrong note looks like to the judge
//
// Reported separately, per category (part x single/chord, and per genre):
//   onset found      an attack was matched to the event inside its timing window (hit or wrong note)
//   pitch right      of the events with an onset, the share judged the right pitch
//   timing           |onset - annotated time| of the events with an onset: median, and the share within 45 / 100 ms
//   false accept     altered run: share of events still judged right (lower is better)
//   octave accept    the same with the note moved an octave instead of a semitone
// Limits: hammer-ons, pull-offs and slides are not marked in GuitarSet, so they count as plucked notes (and as missed
// when there is no attack); the 60 ms grouping can merge a fast arpeggio into one chord; GuitarSet is an acoustic
// guitar through a hexaphonic pickup, not an electric through an amp.
//
// Usage: eval_guitarset NOTES_DIR AUDIO_DIR [filter substring] [-j threads] [-v]
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "analysis/Analyzer.h"
#include "dsp/Wav.h"
#include "practice/Practice.h"

using namespace gs;
using namespace gs::dsp;

struct Note {
    double t, dur;
    int string, midi;
};

static std::vector<Note> readNotes(const std::string& path) {
    std::vector<Note> v;
    std::ifstream f(path);
    Note n;
    while (f >> n.t >> n.dur >> n.string >> n.midi) v.push_back(n);
    return v;
}

// Group notes into events: notes starting within 60 ms (a strum) on different strings form one chord
static std::vector<std::vector<Note>> groupEvents(const std::vector<Note>& notes) {
    std::vector<std::vector<Note>> ev;
    for (const Note& n : notes) {
        if (!ev.empty() && n.t - ev.back().front().t < 0.06) {
            bool sameString = false;
            for (const Note& o : ev.back()) sameString |= o.string == n.string;
            if (!sameString) {
                ev.back().push_back(n);
                continue;
            }
        }
        ev.push_back({n});
    }
    return ev;
}

static std::shared_ptr<SongTimeline> makeTimeline(const std::vector<std::vector<Note>>& events, int alter) {
    auto tl = std::make_shared<SongTimeline>();
    tl->song = std::make_shared<Song>();
    double end = 0;
    for (size_t i = 0; i < events.size(); ++i) {
        const auto& g = events[i];
        TimelineEvent e;
        e.time = g.front().t;
        e.dur = g.front().dur;
        e.firstNote = (int)tl->notes.size();
        e.noteCount = (int)g.size();
        e.judged = true;
        // The note to alter: the highest MIDI pitch in the event (not whichever was annotated last)
        size_t top = 0;
        for (size_t k = 1; k < g.size(); ++k)
            if (g[k].midi > g[top].midi) top = k;
        for (size_t k = 0; k < g.size(); ++k) {
            TimelineNote n;
            n.string = g[k].string;
            n.midi = g[k].midi;
            if (alter && k == top) n.midi += ((i % 2) ? 1 : -1) * alter;  // alter = 1: a semitone, 12: an octave
            n.dur = (float)g[k].dur;
            tl->notes.push_back(n);
            end = std::max(end, g[k].t + g[k].dur);
        }
        tl->events.push_back(e);
    }
    tl->barTimes = {0.0};
    tl->length = end + 1.0;
    tl->judgedCount = (int)tl->events.size();
    tl->endBeats = 0;
    return tl;
}

struct Tally {
    long n = 0, hit = 0, wrong = 0, miss = 0;
    long within45 = 0, within100 = 0;
    std::vector<float> absTiming;  // events with an onset
    long altN = 0, altHit = 0, octHit = 0;
    void add(const Tally& o) {
        n += o.n, hit += o.hit, wrong += o.wrong, miss += o.miss, within45 += o.within45, within100 += o.within100;
        absTiming.insert(absTiming.end(), o.absTiming.begin(), o.absTiming.end());
        altN += o.altN, altHit += o.altHit, octHit += o.octHit;
    }
};

static bool isHit(Judge j) { return j == Judge::Perfect || j == Judge::Good || j == Judge::Ok; }

static std::vector<EventResult> run(const std::vector<float>& audio, const std::vector<std::vector<Note>>& events, int alter) {
    const double fs = 48000;
    const int block = 256;
    Analyzer an;
    an.configure(fs);
    Practice pr(an);
    pr.prepare(fs, 0);
    an.setFrameCallback([&](const AnalysisFrame& f) { pr.onAnalysisFrame(f); });
    pr.setEndBeats(0);
    pr.loadTimeline(makeTimeline(events, alter));
    auto& pa = pr.audio();
    pa.countIn = false;
    pa.metronome = false;
    pa.reference = false;
    pa.waitMode = false;
    pa.speed = 1.f;
    pr.play();
    std::vector<float> in(block), L(block), R(block);
    uint64_t clock = 0;
    double extra = 0;
    for (;;) {
        for (int i = 0; i < block; ++i) in[i] = clock + i < audio.size() ? audio[clock + i] : 0.f;
        an.processOffline(in.data(), block);
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        pa.process(L.data(), R.data(), block, clock);
        clock += block;
        if (pa.state() == TransportState::Finished) extra += block / fs;
        if (extra > 1.0 || clock > audio.size() + 10 * fs) break;
    }
    std::vector<EventResult> res;
    PracticeStats st;
    pr.snapshot(res, st);
    return res;
}

static std::string category(const std::vector<Note>& ev, bool solo) {
    const size_t n = ev.size();
    return std::string(solo ? "solo " : "comp ") + (n == 1 ? "single" : n == 2 ? "2 notes" : n <= 4 ? "3-4 notes" : "5-6 notes");
}

static std::string genre(const std::string& base) {  // 00_BN1-129-Eb_comp -> BN
    const size_t u = base.find('_');
    std::string g = u == std::string::npos ? base : base.substr(u + 1);
    size_t k = 0;
    while (k < g.size() && std::isalpha((unsigned char)g[k])) ++k;
    return g.substr(0, k);
}

static void line(const char* label, const Tally& c) {
    if (!c.n) return;
    std::vector<float> t = c.absTiming;
    float med = 0;
    if (!t.empty()) {
        std::nth_element(t.begin(), t.begin() + t.size() / 2, t.end());
        med = t[t.size() / 2];
    }
    const long on = c.hit + c.wrong;
    std::printf("  %-18s %7ld   %6.1f%%   %6.1f%%   %6.1f ms  %6.1f%%  %6.1f%%   %6.1f%%   %6.1f%%   %6.1f%%\n", label, c.n,
                100.0 * on / c.n, on ? 100.0 * c.hit / on : 0.0, med, on ? 100.0 * c.within45 / on : 0.0,
                on ? 100.0 * c.within100 / on : 0.0, 100.0 * c.hit / c.n, c.altN ? 100.0 * c.altHit / c.altN : 0.0,
                c.altN ? 100.0 * c.octHit / c.altN : 0.0);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s NOTES_DIR AUDIO_DIR [filter] [-j threads] [-v]\n", argv[0]);
        return 2;
    }
    const std::string notesDir = argv[1], audioDir = argv[2];
    std::string filter;
    bool verbose = false;
    int jobs = (int)std::max(1u, std::thread::hardware_concurrency());
    for (int i = 3; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-v")) verbose = true;
        else if (!std::strcmp(argv[i], "-j") && i + 1 < argc) jobs = std::max(1, atoi(argv[++i]));
        else filter = argv[i];
    }
    std::vector<std::string> names;
    if (DIR* d = opendir(notesDir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.size() > 4 && n.substr(n.size() - 4) == ".txt" && n.find(filter) != std::string::npos) names.push_back(n);
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    std::map<std::string, Tally> byCat, byGenre;
    Tally all;
    std::mutex mu;
    std::atomic<size_t> next{0};
    std::atomic<int> done{0}, failed{0};
    auto worker = [&] {
        for (;;) {
            const size_t idx = next.fetch_add(1);
            if (idx >= names.size()) return;
            const std::string& n = names[idx];
            const std::string base = n.substr(0, n.size() - 4);
            WavData w;
            std::string err;
            if (!readWav(audioDir + "/" + base + "_mix.wav", w, err)) {
                std::lock_guard<std::mutex> lk(mu);
                std::fprintf(stderr, "%s: %s\n", base.c_str(), err.c_str());
                ++failed;
                continue;
            }
            const std::vector<float> audio = w.sampleRate == 48000 ? w.mono : resample(w.mono, w.sampleRate, 48000);
            const auto events = groupEvents(readNotes(notesDir + "/" + n));
            const bool solo = base.find("_solo") != std::string::npos;
            const auto rc = run(audio, events, 0), ra = run(audio, events, 1), ro = run(audio, events, 12);
            std::map<std::string, Tally> cat;
            Tally g;
            for (size_t i = 0; i < events.size() && i < rc.size() && i < ra.size(); ++i) {
                Tally& t = cat[category(events[i], solo)];
                Tally one;
                one.n = 1;
                const Judge j = rc[i].judge;
                if (isHit(j)) one.hit = 1;
                else if (j == Judge::WrongPitch) one.wrong = 1;
                else one.miss = 1;
                if ((isHit(j) || j == Judge::WrongPitch) && rc[i].onsetFrame) {
                    const float a = std::fabs(rc[i].timingMs);
                    one.absTiming.push_back(a);
                    one.within45 = a <= 45.f;
                    one.within100 = a <= 100.f;
                }
                one.altN = 1;
                one.altHit = isHit(ra[i].judge);
                one.octHit = i < ro.size() && isHit(ro[i].judge);
                t.add(one);
                g.add(one);
                if (verbose && !isHit(j)) {
                    std::lock_guard<std::mutex> lk(mu);
                    std::printf("    %s t=%.2f expected", base.c_str(), events[i].front().t);
                    for (const Note& x : events[i]) std::printf(" %d", x.midi);
                    std::printf(" -> %s det %.2f chord %.2f\n", judgeName(j), rc[i].detectedMidi, rc[i].chordScore);
                }
            }
            std::lock_guard<std::mutex> lk(mu);
            for (auto& [k, t] : cat) byCat[k].add(t);
            byGenre[genre(base) + (solo ? " solo" : " comp")].add(g);
            all.add(g);
            std::fprintf(stderr, "\r%d/%zu          ", ++done, names.size());
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < jobs; ++i) th.emplace_back(worker);
    for (auto& t : th) t.join();
    std::fprintf(stderr, "\n");
    std::printf("GuitarSet, %d recordings (mono pickup mix)%s%s\n\n", done.load(), filter.empty() ? "" : ", filter ", filter.c_str());
    std::printf("  %-18s %7s   %7s   %7s   %9s  %7s  %7s   %7s   %7s   %7s\n", "", "events", "onset", "pitch", "timing", "<=45ms",
                "<=100ms", "hit", "false", "octave");
    std::printf("  %-18s %7s   %7s   %7s   %9s  %7s  %7s   %7s   %7s   %7s\n", "", "", "found", "right*", "median*", "*", "*",
                "overall", "accept", "accept");
    for (auto& [k, t] : byCat) line(k.c_str(), t);
    std::printf("\n");
    for (auto& [k, t] : byGenre) line(k.c_str(), t);
    std::printf("\n");
    line("all", all);
    std::printf("\n  * of the events with an onset found. hit overall = onset found and pitch right.\n"
                "  false accept: the highest note of each event moved a semitone; share still judged right.\n"
                "  octave accept: the same, moved an octave (up and down alternately).\n");
    if (failed) std::printf("  %d recording(s) could not be read\n", failed.load());
    return 0;
}
