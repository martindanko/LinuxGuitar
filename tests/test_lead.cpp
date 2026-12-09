// Lead helpers: the key of each built-in lesson, and chord names read as pitch classes
#include <cmath>
#include <cstdio>
#include <memory>

#include "practice/Lead.h"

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

static unsigned pcs(std::initializer_list<int> l) {
    unsigned m = 0;
    for (int v : l) m |= 1u << v;
    return m;
}

int main() {
    struct K { const char* file; int tonic; bool minor; };
    const K keys[] = {{"05_em_pentatonic", 4, true}, {"04_c_major_scale", 0, false}, {"13_canon_progression", 0, false},
                      {"18_blues_shuffle", 9, false}, {"16_greensleeves", 9, true}, {"12_chords_g_c_d", 7, false},
                      {"08_ode_to_joy", -1, false}, {"20_bends_vibrato", 9, true}};
    for (const K& k : keys) {
        auto s = std::make_shared<Song>();
        std::string err;
        if (!loadSongFile(std::string(GS_ASSET_DIR "/songs/") + k.file + ".gtab", *s, err)) {
            CHECK(false, "%s: %s", k.file, err.c_str());
            continue;
        }
        const SongKey f = findKey(*SongTimeline::build(s));
        std::printf("  %-22s tonic %d %s\n", k.file, f.tonic, f.minor ? "minor" : "major");
        if (k.tonic >= 0) CHECK(f.tonic == k.tonic && f.minor == k.minor, "%s: wrong key", k.file);
    }
    CHECK(chordTones("Am") == pcs({9, 0, 4}), "Am");
    CHECK(chordTones("G7") == pcs({7, 11, 2, 5}), "G7");
    CHECK(chordTones("Cmaj7") == pcs({0, 4, 7, 11}), "Cmaj7");
    CHECK(chordTones("D/F#") == pcs({2, 6, 9}), "D/F#");
    CHECK(chordTones("E5") == pcs({4, 11}), "E5");
    CHECK(chordTones("Bbm7b5") == pcs({10, 1, 4, 8}), "Bbm7b5");
    CHECK(chordTones("Dsus4") == pcs({2, 7, 9}), "Dsus4");
    CHECK(chordTones("x") == 0, "not a chord");
    // — add chords (no 7th)
    CHECK(chordTones("Cadd9") == pcs({0, 4, 7, 2}), "Cadd9: no 7th");
    CHECK(chordTones("Cadd11") == pcs({0, 4, 7, 5}), "Cadd11: no 7th, has 11th");
    CHECK(chordTones("C6") == pcs({0, 4, 7, 9}), "C6: no 7th");
    CHECK(chordTones("C69") == pcs({0, 4, 7, 9, 2}), "C69: no 7th");
    // — explicit key: header disagrees with the notes; the header wins
    {
        // C - G - C chords (string 0 = high e): without the header this is plainly C major
        auto s = std::make_shared<Song>();
        s->tempo.push_back({0, 120});
        const std::vector<SongNote> C = {{4, 3}, {3, 2}, {2, 0}, {1, 1}};  // C E G C
        const std::vector<SongNote> G = {{5, 3}, {4, 2}, {3, 0}, {2, 0}};  // G B D G
        s->events.push_back(SongEvent{0, 2, C, {}, {}});
        s->events.push_back(SongEvent{2, 2, G, {}, {}});
        s->events.push_back(SongEvent{4, 4, C, {}, {}});
        s->finalize();
        const SongKey plain = findKey(*SongTimeline::build(s));
        CHECK(plain.tonic == 0 && !plain.minor, "C-G-C without a key line: got tonic %d %s", plain.tonic, plain.minor ? "minor" : "major");
        s->key = "Am";
        const SongKey f = findKey(*SongTimeline::build(s));
        CHECK(f.tonic == 9 && f.minor, "explicit key header Am overrides note statistics (got tonic %d %s)", f.tonic, f.minor ? "minor" : "major");
    }
    // A synthetic pitch curve, one point per 256 frames at 48 kHz (as the analyser hops)
    auto curve = [](double secs, auto f) {
        std::vector<PitchPoint> v;
        for (uint64_t fr = 0; fr < (uint64_t)(secs * 48000); fr += 256) v.push_back({fr, (float)f(fr / 48000.0), 0.95f, -20.f, false});
        return v;
    };
    const uint64_t one = 48000;
    {  // a bend from G (67) that stops at 80% of a whole step
        auto pts = curve(1.0, [](double t) { return 67 + 1.6 * std::min(1.0, t / 0.2); });
        BendCheck b = checkBend(pts, 0, one, 67);
        CHECK(b.heard && std::fabs(b.reached - 1.6f) < 0.1f, "bend reached %.2f, expected 1.6", b.reached);
        CHECK(describeBend(b) == "bend reached 80% \xc2\xb7 aim a little higher", "bend text: %s", describeBend(b).c_str());
        auto full = curve(1.0, [](double t) { return 67 + 2.0 * std::min(1.0, t / 0.2); });
        CHECK(describeBend(checkBend(full, 0, one, 67)) == "bend on pitch", "a full bend should be on pitch");
        CHECK(!checkBend({}, 0, one, 67).heard, "nothing heard");
    }
    {  // vibrato: 5.5 Hz, a quarter tone (0.5 semitone) peak to peak, on a slowly drifting A
        auto pts = curve(1.5, [](double t) { return 69 + 0.05 * t + 0.25 * std::sin(2 * M_PI * 5.5 * t); });
        VibratoCheck v = checkVibrato(pts, 0, one * 3 / 2, 69, 48000);
        CHECK(v.heard && v.swings >= 8, "vibrato swings %d", v.swings);
        CHECK(std::fabs(v.width - 0.5f) < 0.1f, "vibrato width %.2f, expected 0.5", v.width);
        CHECK(std::fabs(v.rate - 5.5f) < 0.6f, "vibrato rate %.2f, expected 5.5", v.rate);
        CHECK(v.evenness > 0.8f, "vibrato evenness %.2f", v.evenness);
        CHECK(describeVibrato(v) == "vibrato: even, \xc2\xbc tone", "vibrato text: %s", describeVibrato(v).c_str());
        auto still = curve(1.5, [](double) { return 69.0; });
        CHECK(checkVibrato(still, 0, one * 3 / 2, 69, 48000).swings < 3, "a held note isn't vibrato");
        auto uneven = curve(1.5, [](double t) { return 69 + (0.05 + 0.5 * std::fmod(t * 3, 1.0)) * std::sin(2 * M_PI * 5 * t); });
        auto uResults = checkVibrato(uneven, 0, one * 3 / 2, 69, 48000);
        CHECK(describeVibrato(uResults).find("uneven") != std::string::npos, "growing vibrato should be uneven");
        CHECK(uResults.evenness < 0.7f, "uneven vibrato evenness should be < 0.7 (got %.2f)", uResults.evenness);
        // Regression: even results must have evenness >= 0.7, so a substring check "even" on describeVibrato
        // would catch "uneven" too — the UI must use the struct fields, not the text.
        CHECK(describeVibrato(v).find("even") != std::string::npos, "steady vibrato text says even");
    }
    {  // fingers: A minor pentatonic box at 5 stays in place; a note out of reach moves the hand
        std::vector<int> f, p;
        fingerRun({5, 8, 5, 7, 5, 7}, f, p);
        CHECK((f == std::vector<int>{1, 4, 1, 3, 1, 3}) && p[5] == 5, "box at 5 fingered %d %d %d %d %d %d", f[0], f[1], f[2], f[3], f[4], f[5]);
        fingerRun({5, 7, 0, 10, 8}, f, p);
        CHECK(f[2] == 0 && p[3] == 7 && f[3] == 4 && f[4] == 2, "shift up: fingers %d %d %d, pos %d", f[2], f[3], f[4], p[3]);
        fingerRun({3, 2, 0}, f, p);
        CHECK(f[0] == 2 && f[1] == 1 && f[2] == 0, "first position: %d %d", f[0], f[1]);
    }
    {  // chord fingers, string 0 = high e
        auto fing = [](std::initializer_list<int> lowToHigh) {
            int f[6], g[6], k = 5;
            for (int v : lowToHigh) f[k--] = v;
            chordFingers(f, g);
            std::string s;
            for (int st = 5; st >= 0; --st) s += char('0' + g[st]);
            return s;
        };
        CHECK(fing({3, 2, 0, 0, 0, 3}) == "210003", "G: %s", fing({3, 2, 0, 0, 0, 3}).c_str());
        CHECK(fing({-1, 3, 2, 0, 1, 0}) == "032010", "C: %s", fing({-1, 3, 2, 0, 1, 0}).c_str());
        CHECK(fing({-1, -1, 0, 2, 3, 2}) == "000132", "D: %s", fing({-1, -1, 0, 2, 3, 2}).c_str());
        CHECK(fing({-1, 0, 2, 2, 1, 0}) == "002310", "Am: %s", fing({-1, 0, 2, 2, 1, 0}).c_str());
        CHECK(fing({1, 3, 3, 2, 1, 1}) == "134211", "F barre: %s", fing({1, 3, 3, 2, 1, 1}).c_str());
    }
    {  // scale boxes: every note in the scale, rising in pitch, on the neck
        const int open[6] = {64, 59, 55, 50, 45, 40};
        auto pitch = [&](const std::pair<int, int>& p) { return open[p.first] + p.second; };
        const auto a1 = scaleBox(9, ScaleType::MinorPent, 0);
        std::string got;
        for (auto& p : a1) got += std::string(1, "eBGDAE"[p.first]) + std::to_string(p.second) + " ";
        CHECK(got == "E5 E8 A5 A7 D5 D7 G5 G7 B5 B8 e5 e8 ", "A minor pentatonic box 1: %s", got.c_str());
        for (int t = 0; t < kScaleTypes; ++t)
            for (int tonic = 0; tonic < 12; ++tonic)
                for (int bx = 0; bx < scaleBoxCount((ScaleType)t); ++bx) {
                    const auto b = scaleBox(tonic, (ScaleType)t, bx);
                    const unsigned m = scaleMask(tonic, (ScaleType)t);
                    bool ok = !b.empty();
                    for (size_t i = 0; i < b.size(); ++i) {
                        ok = ok && b[i].second >= 0 && b[i].second <= 22 && (m >> (pitch(b[i]) % 12) & 1u);
                        if (i) ok = ok && pitch(b[i]) > pitch(b[i - 1]);
                    }
                    CHECK(ok, "%s %s box %d is off the scale, off the neck or not rising", pitchClassLabel(tonic), scaleTypeName((ScaleType)t), bx + 1);
                }
        int hi = 0;
        for (auto& p : scaleBox(9, ScaleType::MinorPent, 4)) hi = std::max(hi, p.second);
        CHECK(hi <= 8, "A minor pentatonic box 5 should sit low on the neck (highest fret %d)", hi);
        bool blue = false;
        for (auto& p : scaleBox(9, ScaleType::Blues, 0)) blue = blue || pitch(p) % 12 == 3;
        CHECK(blue, "the A blues box has no Eb");
        // CAGED shapes of major and minor: every scale note between the box's ends, rising, in a hand's reach
        for (int t : {(int)ScaleType::Major, (int)ScaleType::Minor})
            for (int tonic = 0; tonic < 12; ++tonic)
                for (int k = 0; k < 5; ++k) {
                    const auto b = scaleShape(tonic, (ScaleType)t, ScaleShape{ShapeSys::Caged, k});
                    const unsigned m = scaleMask(tonic, (ScaleType)t);
                    int lo = 99, hi = -1, steps = 0;
                    bool ok = b.size() >= 15;
                    for (size_t i = 0; i < b.size(); ++i) {
                        lo = std::min(lo, b[i].second), hi = std::max(hi, b[i].second);
                        ok = ok && b[i].second >= 0 && (m >> (pitch(b[i]) % 12) & 1u);
                        if (i) ok = ok && pitch(b[i]) > pitch(b[i - 1]), steps += pitch(b[i]) - pitch(b[i - 1]) > 2;
                    }
                    CHECK(ok && steps == 0 && hi - lo <= 5, "%s %s CAGED shape %d: %zu notes, frets %d-%d, %d gaps", pitchClassLabel(tonic),
                          scaleTypeName((ScaleType)t), k + 1, b.size(), lo, hi, steps);
                }
        CHECK(shapeCount(ScaleType::MinorPent, ShapeSys::Nps) == 0 && shapeCount(ScaleType::Major, ShapeSys::Nps) == 7, "3-NPS counts");
        const auto r = scaleShape(9, ScaleType::MinorPent, ScaleShape{ShapeSys::Range, 0, 5, 4});
        got.clear();
        for (auto& p : r) got += std::string(1, "eBGDAE"[p.first]) + std::to_string(p.second) + " ";
        CHECK(got == "E5 E8 A5 A7 D5 D7 G5 G7 B5 B8 e5 e8 ", "A minor pentatonic frets 5-8: %s", got.c_str());
    }
    {  // drills parse; call and response: calls are played, not judged, and each answer repeats its call
        Song d;
        std::string err;
        CHECK(parseGtab(scaleDrillGtab(9, ScaleType::MinorPent, ScaleShape{}, 0, 70), d, err), "scale drill: %s", err.c_str());
        CHECK(d.events.size() == 23, "up and down box 1: %zu notes, expected 23", d.events.size());
        CHECK(parseGtab(scaleDrillGtab(4, ScaleType::Major, ScaleShape{ShapeSys::Nps, 2}, 1, 90), d, err), "scale drill in threes: %s", err.c_str());
        auto cr = std::make_shared<Song>();
        CHECK(parseGtab(callResponseGtab(9, ScaleType::MinorPent, ScaleShape{}, 8, 70, 7), *cr, err), "call and response: %s", err.c_str());
        auto tl = SongTimeline::build(cr);
        int calls = 0;
        std::vector<int> call, answer;
        for (const TimelineEvent& e : tl->events) {
            const int m = tl->notes[e.firstNote].midi;
            if (e.listen) {
                if (!answer.empty() || call.empty()) {
                    CHECK(call == answer, "an answer doesn't repeat its call");
                    call.clear(), answer.clear();
                }
                ++calls, call.push_back(m);
                CHECK(!e.judged, "a call is judged");
            } else {
                answer.push_back(m);
                CHECK(e.judged, "an answer isn't judged");
            }
        }
        CHECK(call == answer, "the last answer doesn't repeat its call");
        CHECK(tl->hasListen && calls == tl->judgedCount && calls >= 8 * 3, "calls %d, judged %d", calls, tl->judgedCount);
        auto again = std::make_shared<Song>();
        parseGtab(callResponseGtab(9, ScaleType::MinorPent, ScaleShape{}, 8, 70, 8), *again, err);
        CHECK(writeGtab(*again) != writeGtab(*cr), "another seed should give other licks");
    }
    if (g_fail) {
        std::printf("%d check(s) FAILED\n", g_fail);
        return 1;
    }
    std::printf("all lead checks passed\n");
    return 0;
}
