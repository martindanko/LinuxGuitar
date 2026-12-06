#include "practice/ChordCheck.h"

#include <cmath>
#include <functional>
#include <cstdio>
#include <cstring>

namespace gs {

float chordChromaSim(const float* chroma, const std::vector<int>& midis) {
    float t[12] = {};
    for (int m : midis) {
        t[m % 12] += 1.f;
        t[(m + 7) % 12] += 0.35f;  // 3rd harmonic
        t[(m + 4) % 12] += 0.15f;  // 5th harmonic
    }
    float n = 0, sim = 0;
    for (int i = 0; i < 12; ++i) n += t[i] * t[i];
    n = std::sqrt(n);
    if (n <= 0) return 0.f;
    for (int i = 0; i < 12; ++i) sim += t[i] / n * chroma[i];
    return sim;
}

namespace {

// Tunables (see checkChordNotes), relative to the median chord note's unique harmonics at the default tolerance.
// Chosen with tests/test_chordcheck (the built-in chords: correct, missing, extra, muted and one-fret-off strums) and
// checked on GuitarSet with tools/eval_guitarset.
struct ChordTuning {
    float presentRel = 0.1f;  // a chord note needs at least this much
    float extraRel = 0.25f;   // another note with this much fails the chord
    float leakRel = 0.25f;    // a string that must stay silent: its strongest low harmonic with this much fails the chord
};
const ChordTuning& tuning() {
    static const ChordTuning t;
    return t;
}

float median(std::vector<float> v) {
    if (v.empty()) return 0.f;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Written low E .. high e as on a chord chart ("x32010"); stored with string 0 = high e
ChordShape shape(const char* name, const char* frets, const char* fingers, int barre = 0) {
    ChordShape c{name, {}, {}, barre};
    for (int k = 0; k < 6; ++k) {
        const int st = 5 - k;
        c.fret[st] = frets[k] == 'x' ? -1 : frets[k] - '0';
        c.finger[st] = fingers[k] >= '1' && fingers[k] <= '4' ? fingers[k] - '0' : 0;
    }
    return c;
}

}  // namespace

const std::vector<ChordShape>& chordLibrary() {
    static const std::vector<ChordShape> lib = {
        // open
        shape("C", "x32010", "-32-1-"), shape("D", "xx0232", "---132"), shape("E", "022100", "-231--"),
        shape("G", "320003", "21---3"), shape("A", "x02220", "--123-"), shape("Am", "x02210", "--231-"),
        shape("Em", "022000", "-23---"), shape("Dm", "xx0231", "---231"), shape("E7", "020100", "-2-1--"),
        shape("A7", "x02020", "--2-3-"), shape("D7", "xx0212", "---213"),
        // barre
        shape("F", "133211", "134211", 1), shape("Bm", "x24432", "-13421", 2), shape("F#m", "244222", "134111", 2),
        shape("B", "x24442", "-13331", 2), shape("Bb", "x13331", "-13331", 1), shape("Gm", "355333", "134111", 3),
        shape("G (barre)", "355433", "134211", 3), shape("C (barre)", "x35553", "-13331", 3),
        shape("Cm", "x35543", "-13421", 3), shape("A (barre)", "577655", "134211", 5),
        shape("Am (barre)", "577555", "134111", 5),
    };
    return lib;
}

int chordLibraryOpenCount() { return 11; }

SongChords songChords(const SongTimeline& tl) {
    SongChords out;
    if (tl.song) {
        out.capo = tl.song->capo;
        for (int st = 0; st < 6; ++st) out.open[st] = tl.song->tuning[st] + tl.song->capo;
    }
    for (const TimelineEvent& e : tl.events) {
        SongChord sc;
        std::fill(sc.fret, sc.fret + 6, -1);
        std::fill(sc.midi, sc.midi + 6, -1);
        int n = 0;
        for (int k = 0; k < e.noteCount; ++k) {
            const TimelineNote& tn = tl.notes[e.firstNote + k];
            if (!tn.playable() || tn.string < 0 || tn.string > 5) continue;
            sc.fret[tn.string] = tn.fret;
            sc.midi[tn.string] = tn.midi;
            ++n;
        }
        if (n < 3) continue;
        int idx = -1;
        for (size_t i = 0; i < out.chords.size() && idx < 0; ++i)
            if (std::equal(sc.fret, sc.fret + 6, out.chords[i].fret) && std::equal(sc.midi, sc.midi + 6, out.chords[i].midi))
                idx = (int)i;
        if (idx < 0) {
            sc.name = e.chordName;
            if (sc.name.empty()) {
                std::vector<int> m;
                for (int st = 0; st < 6; ++st)
                    if (sc.midi[st] >= 0) m.push_back(sc.midi[st]);
                sc.name = nameChord(m);
            }
            idx = (int)out.chords.size();
            out.chords.push_back(sc);
        }
        if (out.seq.empty() || out.seq.back() != idx) out.seq.push_back(idx);
    }
    if (out.seq.size() > 1 && out.seq.front() == out.seq.back()) out.seq.pop_back();
    return out;
}

namespace {

// Harmonics 1..8 in semitones (the 7th is ~31 cents flat)
constexpr int kHarm[8] = {0, 12, 19, 24, 28, 31, 34, 36};
// Below G3 (196 Hz) two semitones are closer together than one FFT bin (11.7 Hz), so a peak there may be filed a
// semitone off: a note's own harmonic down there is also looked for a semitone either side
constexpr int kResolvedMidi = 55;
// Harmonics 1..16, for explaining peaks: anything here may light up when a chord note sounds (11, 13 and 14 sit
// between semitones, so both sides count)
constexpr int kHarmWide[] = {0, 12, 19, 24, 28, 31, 33, 34, 36, 38, 40, 41, 42, 43, 44, 45, 46, 47, 48};

bool explainedByNotes(int midi, const std::vector<int>& notes, int except) {
    for (int m : notes) {
        if (m == except) continue;
        for (int o : kHarmWide)
            if (midi == m + o) return true;
    }
    return false;
}

}  // namespace

bool chordExplains(int midi, const std::vector<int>& notes) { return explainedByNotes(midi, notes, -1); }

bool chordNoteJudgeable(int midi, const std::vector<int>& others) {
    for (int o : kHarm)
        if (!explainedByNotes(midi + o, others, -1)) return true;
    return false;
}

void chordAddedSpectrum(const float* after, const float* before, float* added) {
    constexpr int lo = AnalysisFrame::kPkLo, N = AnalysisFrame::kPkN;
    for (int i = 0; i < N; ++i) {
        float b = before ? before[i] : 0.f;
        if (before && i + lo < kResolvedMidi) {  // a note that rang before may be filed a semitone off now
            if (i > 0) b = std::max(b, before[i - 1]);
            if (i + 1 < N) b = std::max(b, before[i + 1]);
        }
        added[i] = std::max(0.f, after[i] - b);
    }
}

ChordNotesResult checkChordNotes(const ChordSpectra& sp, const int expected[6], const int openMidi[6], float tolerance,
                                 const int prevMidi[6]) {
    constexpr int lo = AnalysisFrame::kPkLo, N = AnalysisFrame::kPkN;
    const ChordTuning& T = tuning();
    tolerance = clampTolerance(tolerance);
    ChordNotesResult r;
    auto at = [&](const float* s, int midi) { return midi - lo >= 0 && midi - lo < N ? s[midi - lo] : 0.f; };
    // A note's own harmonic: below G3 it may have been filed a semitone off
    auto atOwn = [&](const float* s, int midi) {
        float v = at(s, midi);
        if (midi < kResolvedMidi) v = std::max({v, at(s, midi - 1), at(s, midi + 1)});
        return v;
    };
    std::vector<int> wanted;
    for (int st = 0; st < 6; ++st)
        if (expected[st] >= 0) wanted.push_back(expected[st]);
    if (wanted.empty()) return r;
    auto isWanted = [&](int m) { return std::find(wanted.begin(), wanted.end(), m) != wanted.end(); };
    auto explainedBy = [&](int midi, int except) { return explainedByNotes(midi, wanted, except); };
    // A chord note's evidence: the mean of its harmonics that no other chord note shares (-1: it has none, so it
    // can't be told apart; see chordNoteJudgeable)
    auto noteEvidence = [&](const float* s, int m) {
        float e = 0.f;
        int n = 0;
        for (int o : kHarm)
            if (!explainedBy(m + o, m)) {
                e += atOwn(s, m + o);
                ++n;
            }
        return n ? e / (float)n : -1.f;
    };
    // Another note's evidence: the mean of its harmonics that the chord doesn't explain
    auto otherEvidence = [&](const float* s, int x) {
        float e = 0.f;
        int n = 0;
        for (int o : kHarm)
            if (!explainedBy(x + o, -1)) {
                e += at(s, x + o);
                ++n;
            }
        return n ? e / (float)n : 0.f;
    };
    // The level everything is measured against: the median chord note's evidence
    auto reference = [&](const float* s) {
        std::vector<float> v;
        for (int m : wanted) {
            const float e = noteEvidence(s, m);
            if (e >= 0.f) v.push_back(e);
        }
        return median(v);
    };
    // Extras are measured against everything sounding (not just what the strum added: strumming the same chord again
    // adds little to notes that were still ringing, and that would make any stray peak look big)
    const float refAfter = reference(sp.pkAfter);
    const float present = T.presentRel * std::clamp(1.6f - 0.6f * tolerance, 0.6f, 1.4f);   // strict asks for more
    const float leakLevel = T.leakRel * std::clamp(0.4f + 0.6f * tolerance, 0.6f, 1.4f);
    const float extraLevel = T.extraRel * std::clamp(0.4f + 0.6f * tolerance, 0.6f, 1.4f);  // relaxed lets more through
    bool ok = true;
    for (int st = 0; st < 6; ++st) {
        const int m = expected[st];
        if (m < 0) continue;
        const float e = noteEvidence(sp.pkAfter, m);
        if (e < 0.f || (e > 0.f && e >= present * refAfter)) {
            r.str[st] = StringCheck::Ok;
            continue;
        }
        r.str[st] = StringCheck::Wrong;
        ok = false;
        int best = -1;  // what was heard instead: the strongest peak within two semitones that isn't a chord note
        float bv = 0.f;
        for (int k = -2; k <= 2; ++k)
            if ((k == 0 || !isWanted(m + k)) && at(sp.pkAfter, m + k) > bv) {
                bv = at(sp.pkAfter, m + k);
                best = m + k;
            }
        r.heard[st] = best;
    }
    // Strings that must stay silent, judged on everything sounding: neither their open pitch nor what they played in
    // the previous chord may ring (a peak at it, with its own harmonics)
    for (int st = 0; st < 6; ++st) {
        if (expected[st] >= 0 || !openMidi || openMidi[st] < 0) continue;
        for (int u : {openMidi[st], prevMidi ? prevMidi[st] : -1}) {
            if (u < 0 || isWanted(u) || explainedBy(u, -1)) continue;
            // The strongest of its first four harmonics that the chord doesn't make: a string left ringing has decayed
            // under the fresh strum, and its weak upper harmonics would hide it in a mean
            // (below G3 a peak a semitone off counts too, unless the chord makes that semitone itself)
            auto atLeak = [&](int x) {
                float v = at(sp.pkAfter, x);
                if (x < kResolvedMidi)
                    for (int y : {x - 1, x + 1})
                        if (!explainedBy(y, -1)) v = std::max(v, at(sp.pkAfter, y));
                return v;
            };
            float e = 0.f;
            for (int k = 0; k < 4; ++k)
                if (!explainedBy(u + kHarm[k], -1)) e = std::max(e, atLeak(u + kHarm[k]));
            if (atLeak(u) > 0.f && refAfter > 0.f && e >= leakLevel * refAfter) {
                r.str[st] = StringCheck::Rings;
                r.heard[st] = u;
                ok = false;
                break;
            }
        }
    }
    // Any other note: a peak the chord doesn't explain, with its own harmonics, from the guitar's lowest note (E2) up to
    // an octave above the chord's top note. Higher up it can't be judged: the low strings' upper partials (9th and
    // above) run slightly sharp and land on semitones no harmonic explains, so they would read as notes. Silent strings
    // were checked above.
    const int xLo = 40, xHi = std::min(88, *std::max_element(wanted.begin(), wanted.end()) + 12);
    float bestExtra = 0.f;
    for (int x = xLo; x <= xHi; ++x) {
        if (explainedBy(x, -1) || at(sp.pkAdded, x) <= 0.f) continue;
        // Below G3 a chord note's own peak may be filed a semitone off (see kResolvedMidi)
        if (x < kResolvedMidi && (explainedBy(x - 1, -1) || explainedBy(x + 1, -1))) continue;
        bool silent = false;
        for (int st = 0; st < 6 && openMidi; ++st) silent |= expected[st] < 0 && openMidi[st] == x;
        if (silent) continue;
        const float e = otherEvidence(sp.pkAdded, x);
        if (refAfter > 0.f && e >= extraLevel * refAfter && e > bestExtra) {
            bestExtra = e;
            r.extra = x;
        }
    }
    if (r.extra >= 0) ok = false;
    r.pass = ok;
    return r;
}

int ChordChecker::setTarget(const int midi[6], const int open[6]) {
    std::lock_guard<std::mutex> lk(mu_);
    std::memcpy(prev_, midi_, sizeof prev_);
    std::memcpy(midi_, midi, sizeof midi_);
    std::memcpy(open_, open, sizeof open_);
    pending_ = 0;  // a strum that started before the change doesn't count for the new chord
    return ++targetId_;
}

void ChordChecker::onFrame(const AnalysisFrame& f) {
    if (!active_.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(mu_);
    if (!frames_.empty() && f.hopEnd < frames_.back().hopEnd) {  // the clock went back (audio restarted): start over
        frames_.clear();
        pending_ = 0;
    }
    Fr fr;
    fr.hopEnd = f.hopEnd;
    fr.rmsDb = f.rmsDb;
    fr.noiseDb = f.noiseDb;
    std::memcpy(fr.chroma, f.chroma, sizeof fr.chroma);
    std::memcpy(fr.pk, f.peaks, sizeof fr.pk);
    frames_.push_back(fr);
    const uint64_t keep = (uint64_t)(1.5 * fs_);
    while (!frames_.empty() && frames_.front().hopEnd + keep < f.hopEnd) frames_.pop_front();

    const uint64_t post = (uint64_t)(0.12 * fs_);
    if (f.onset) {
        // Onsets within a strum (one per string) belong to the same chord
        if (pending_ && f.onsetFrame < pending_ + (uint64_t)(0.1 * fs_)) return;
        if (pending_) judge(pending_, f.onsetFrame);  // a new strum came before the window filled: judge what there is
        // Every strum the analyzer hears gets a verdict; one too quiet to judge gets a "too quiet" verdict (judge())
        pending_ = f.onsetFrame;
        return;
    }
    if (pending_ && f.hopEnd >= pending_ + Nc_ + post) {
        judge(pending_, UINT64_MAX);
        pending_ = 0;
    }
}

// Same windows as the practice judge: analysis windows wholly after the strum, up to 120 ms; for fast changes the
// partly overlapping ones
void ChordChecker::judge(uint64_t onset, uint64_t cutoff) {
    constexpr int N = AnalysisFrame::kPkN;
    float sal[N] = {}, ch[12] = {};
    int n = 0;
    const uint64_t post = (uint64_t)(0.12 * fs_);
    const uint64_t cut = cutoff == UINT64_MAX ? UINT64_MAX : cutoff + (uint64_t)(0.01 * fs_);
    for (const Fr& p : frames_)
        if (p.hopEnd >= onset + Nc_ && p.hopEnd <= onset + Nc_ + post && p.hopEnd <= cut) {
            for (int i = 0; i < N; ++i) sal[i] += p.pk[i];
            for (int k = 0; k < 12; ++k) ch[k] += p.chroma[k];
            ++n;
        }
    if (n == 0) {
        const uint64_t hi = std::min(onset + (uint64_t)(0.2 * fs_), cutoff == UINT64_MAX ? UINT64_MAX : cutoff + Nc_ / 2);
        for (const Fr& p : frames_)
            if (p.hopEnd >= onset + (uint64_t)(0.045 * fs_) && p.hopEnd <= hi) {
                for (int i = 0; i < N; ++i) sal[i] += p.pk[i];
                for (int k = 0; k < 12; ++k) ch[k] += p.chroma[k];
                ++n;
            }
    }
    if (n == 0) return;
    // Loudness of the strum: the loudest hop in the windows judged, against the noise floor
    float level = -120.f, noise = -120.f;
    for (const Fr& p : frames_)
        if (p.hopEnd >= onset && p.hopEnd <= onset + Nc_ + post && p.hopEnd <= cut) {
            level = std::max(level, p.rmsDb);
            noise = p.noiseDb;
        }
    float norm = 0;
    for (float v : ch) norm += v * v;
    norm = std::sqrt(norm);
    if (norm > 1e-9f)
        for (float& v : ch) v /= norm;

    for (int i = 0; i < N; ++i) sal[i] /= (float)n;
    // What rang before the strum (as the practice judge): up to 80 ms before it
    float before[N] = {}, added[N];
    int nb = 0;
    const uint64_t pre = (uint64_t)(0.08 * fs_), eps = (uint64_t)(0.004 * fs_);
    for (const Fr& p : frames_)
        if (p.hopEnd + pre >= onset && p.hopEnd <= onset + eps) {
            for (int i = 0; i < N; ++i) before[i] += p.pk[i];
            ++nb;
        }
    if (nb)
        for (int i = 0; i < N; ++i) before[i] /= (float)nb;
    chordAddedSpectrum(sal, nb ? before : nullptr, added);

    std::vector<int> mids;
    for (int st = 0; st < 6; ++st)
        if (midi_[st] >= 0) mids.push_back(midi_[st]);
    if (mids.empty()) return;

    ChordVerdict v;
    v.id = verdict_.id + 1;
    v.target = targetId_;
    v.levelDb = level;
    if (level < kMinStrumDb || level < noise + kMinStrumSnrDb) {  // heard, but too quiet to judge string by string
        v.tooQuiet = true;
        verdict_ = v;
        return;
    }
    v.match = chordChromaSim(ch, mids);
    const float tol = tol_.load(std::memory_order_relaxed);
    const ChordNotesResult cr = checkChordNotes(ChordSpectra{sal, added}, midi_, open_, tol, prev_);
    std::copy(cr.str, cr.str + 6, v.str);
    std::copy(cr.heard, cr.heard + 6, v.heard);
    v.extra = cr.extra;
    v.pass = cr.pass && v.match >= chordMatchThreshold(tol);
    verdict_ = v;
}

}  // namespace gs
