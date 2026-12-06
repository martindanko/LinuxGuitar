// Offline export tests: every built-in lesson is exported to Guitar Pro 5, MIDI and ASCII tab, read back with the
// app's own importers, and compared note for note (onset, string/fret or pitch). Plus a two-track export, triplets,
// a note tied across a bar line, and techniques that Guitar Pro keeps.
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

#include "song/Song.h"

using namespace gs;

static int g_fail = 0;
#define CHECK(cond, ...)              \
    do {                              \
        if (!(cond)) {                \
            std::printf("  FAIL: ");  \
            std::printf(__VA_ARGS__); \
            std::printf("\n");        \
            ++g_fail;                 \
        }                             \
    } while (0)

static std::string tmpFile(const char* ext) { return "/tmp/gs_test_export_" + std::to_string(getpid()) + ext; }

static bool reimport(const std::string& bytes, const char* ext, Song& out, std::vector<TrackInfo>* tracks = nullptr, int track = -1) {
    const std::string p = tmpFile(ext);
    std::ofstream(p, std::ios::binary) << bytes;
    std::string err;
    const bool ok = loadSongFile(p, out, err, track, tracks);
    if (!ok) std::printf("  reimport %s: %s\n", ext, err.c_str());
    std::remove(p.c_str());
    return ok;
}

// The struck notes of a song: (onset in 1/48 beats, string, fret, midi); tie continuations left out
using Hit = std::tuple<long, int, int, int>;
static std::vector<Hit> hits(const Song& s) {
    std::vector<Hit> h;
    for (const SongEvent& e : s.events)
        for (const SongNote& n : e.notes)
            if (!(n.flags & NF_TieFromPrev)) h.emplace_back(std::lround(e.beat * 48), n.string, n.fret, n.midi);
    std::sort(h.begin(), h.end());
    return h;
}

static std::vector<std::pair<long, int>> pitches(const Song& s, int grid) {  // (onset rounded to 48/grid, midi)
    std::vector<std::pair<long, int>> p;
    for (const auto& h : hits(s)) p.emplace_back((long)std::lround((double)std::get<0>(h) / grid), std::get<3>(h));
    std::sort(p.begin(), p.end());
    return p;
}

static void testLesson(const std::string& path) {
    Song s;
    std::string err;
    if (!loadSongFile(path, s, err)) {
        CHECK(false, "%s: %s", path.c_str(), err.c_str());
        return;
    }
    const std::string name = path.substr(path.find_last_of('/') + 1);
    std::vector<ExportTrack> t{{"Guitar", s, 25}};

    Song g;
    if (reimport(writeGp5(t), ".gp5", g)) {
        CHECK(hits(g) == hits(s), "%s: Guitar Pro 5 notes differ (%zu vs %zu)", name.c_str(), hits(g).size(), hits(s).size());
        CHECK(std::fabs(g.tempo[0].bpm - s.tempo[0].bpm) < 0.6, "%s: GP tempo %g vs %g", name.c_str(), g.tempo[0].bpm, s.tempo[0].bpm);
        CHECK(std::fabs(g.lengthBeats - s.lengthBeats) < 0.01, "%s: GP length %g vs %g", name.c_str(), g.lengthBeats, s.lengthBeats);
        CHECK(g.capo == s.capo && std::equal(g.tuning, g.tuning + 6, s.tuning), "%s: GP tuning/capo differ", name.c_str());
    }
    Song m;
    if (reimport(writeMidi(t), ".mid", m)) CHECK(pitches(m, 1) == pitches(s, 1), "%s: MIDI notes differ", name.c_str());
    Song a;
    std::string text = writeAsciiTab(t);
    if (parseAsciiTab(text, a, err)) {
        // the tab keeps sixteenth-note positions; triplets land on the nearest sixteenth
        auto pa = pitches(a, 12), ps = pitches(s, 12);
        CHECK(pa.size() == ps.size(), "%s: tab has %zu notes, song %zu", name.c_str(), pa.size(), ps.size());
        size_t same = 0;
        for (size_t i = 0; i < std::min(pa.size(), ps.size()); ++i) same += pa[i].second == ps[i].second;
        CHECK(same == ps.size(), "%s: tab pitches differ (%zu of %zu match)", name.c_str(), same, ps.size());
    } else {
        CHECK(false, "%s: tab doesn't parse back: %s", name.c_str(), err.c_str());
    }
}

static void testTwoTracksAndRhythm() {
    std::printf("two tracks, triplets, a tie over the bar line, techniques\n");
    Song s;
    std::string err;
    const char* text =
        "title: Export test\nbpm: 90\ntime: 4/4\n---\n"
        "3.5/8t 3.7/8t 2.5/8t 1.5/4 2.8/4 2.10/4h |"  // eighth triplets, then a hammer-on from fret 8 to 10
        "1.12/2~ 1.12/2 |"                             // tied into the next half
        "2.10/4 3.9/2. |";
    CHECK(parseGtab(text, s, err), "gtab: %s", err.c_str());
    s.events[4].notes[0].flags |= NF_Bend;
    Song bass = s;
    std::vector<ExportTrack> t{{"Lead", s, 29}, {"Rhythm", bass, 25}};
    std::vector<TrackInfo> infos;
    Song g;
    if (reimport(writeGp5(t), ".gp5", g, &infos)) {
        CHECK(infos.size() == 2 && infos[0].name == "Lead" && infos[1].name == "Rhythm", "GP track names lost");
        CHECK(hits(g) == hits(s), "GP notes differ with triplets / ties (%zu vs %zu)", hits(g).size(), hits(s).size());
        bool bend = false, legato = false;
        for (const SongEvent& e : g.events)
            for (const SongNote& n : e.notes) {
                bend = bend || (n.flags & NF_Bend);
                legato = legato || (n.flags & (NF_Hammer | NF_Pull));
            }
        CHECK(bend, "the bend was lost");
        CHECK(legato, "the hammer-on was lost");
        Song second;
        if (reimport(writeGp5(t), ".gp5", second, nullptr, 1)) CHECK(hits(second) == hits(bass), "second track differs");
    }
    std::vector<TrackInfo> mi;
    Song m;
    if (reimport(writeMidi(t), ".mid", m, &mi)) CHECK(mi.size() >= 2, "MIDI should have two tracks, got %zu", mi.size());
    const std::string tab = writeAsciiTab(t);
    CHECK(tab.find("== Lead ==") != std::string::npos && tab.find("== Rhythm ==") != std::string::npos, "tab track headings missing");
}

int main() {
    std::vector<std::string> files;
    if (DIR* d = opendir(GS_ASSET_DIR "/songs")) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 5 && n.substr(n.size() - 5) == ".gtab") files.push_back(std::string(GS_ASSET_DIR "/songs/") + n);
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end());
    CHECK(!files.empty(), "no lessons found");
    std::printf("%zu lessons: Guitar Pro 5, MIDI and tab round trips\n", files.size());
    for (const std::string& f : files) testLesson(f);
    testTwoTracksAndRhythm();
    if (g_fail) {
        std::printf("%d check(s) FAILED\n", g_fail);
        return 1;
    }
    std::printf("all export checks passed\n");
    return 0;
}
