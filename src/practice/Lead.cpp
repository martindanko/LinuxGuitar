#include "practice/Lead.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "common/I18n.h"

namespace gs {

unsigned SongKey::pentatonic() const {
    static const int kMin[5] = {0, 3, 5, 7, 10}, kMaj[5] = {0, 2, 4, 7, 9};
    unsigned m = 0;
    for (int v : minor ? kMin : kMaj) m |= 1u << ((tonic + v) % 12);
    return m;
}

SongKey findKey(const SongTimeline& tl) {
    if (tl.song && !tl.song->key.empty()) {  // the song says
        const std::string& k = tl.song->key;
        const unsigned m = chordTones(k);
        if (m) {
            SongKey key;
            static const int kLetter[7] = {9, 11, 0, 2, 4, 5, 7};
            key.tonic = (kLetter[k[0] - 'A'] + (k.size() > 1 && k[1] == '#' ? 1 : k.size() > 1 && k[1] == 'b' ? 11 : 0)) % 12;
            key.minor = k.find('m') != std::string::npos && k.find("maj") == std::string::npos;
            return key;
        }
    }
    static const double kMaj[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
    static const double kMin[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
    double h[12] = {};
    int firstBass = -1, lastBass = -1;
    for (const TimelineEvent& e : tl.events) {
        int bass = -1;
        float bassDur = 0;
        for (int k = 0; k < e.noteCount; ++k) {
            const TimelineNote& n = tl.notes[e.firstNote + k];
            if (!n.playable()) continue;
            const int pitch = n.midi + ((n.flags & NF_Bend) ? 2 : 0);  // a bend is heard mostly at the note it reaches
            h[pitch % 12] += std::max(0.05f, n.dur);
            if (bass < 0 || pitch < bass) bass = pitch, bassDur = std::max(0.05f, n.dur);
        }
        if (bass < 0) continue;
        if (e.noteCount > 1) h[bass % 12] += bassDur;  // a chord's bass counts double
        if (firstBass < 0) firstBass = bass % 12;
        lastBass = bass % 12;
    }
    SongKey key;
    double best = -1e9;
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < 2; ++m) {
            const double* prof = m ? kMin : kMaj;
            double sp = 0, sh = 0, spp = 0, shh = 0, sph = 0;
            for (int i = 0; i < 12; ++i) {
                const double a = prof[i], b = h[(t + i) % 12];
                sp += a, sh += b, spp += a * a, shh += b * b, sph += a * b;
            }
            const double den = std::sqrt((spp - sp * sp / 12) * (shh - sh * sh / 12));
            double r = den > 0 ? (sph - sp * sh / 12) / den : 0;
            if (t == firstBass) r += 0.1;  // songs usually start and end at home
            if (t == lastBass) r += 0.1;
            if (r > best) best = r, key.tonic = t, key.minor = m;
        }
    return key;
}

unsigned chordTones(const std::string& name) {
    static const int kLetter[7] = {9, 11, 0, 2, 4, 5, 7};  // A..G
    if (name.empty() || name[0] < 'A' || name[0] > 'G') return 0;
    int root = kLetter[name[0] - 'A'];
    size_t i = 1;
    if (i < name.size() && (name[i] == '#' || name[i] == 'b')) root += name[i++] == '#' ? 1 : 11;
    const size_t slash = name.find('/', i);
    const std::string q = name.substr(i, slash == std::string::npos ? std::string::npos : slash - i);
    auto has = [&](const char* t) { return q.find(t) != std::string::npos; };
    const bool maj = has("maj") || has("M7");
    std::vector<int> iv = {0, 4, 7};
    if (has("dim")) iv = {0, 3, 6};
    else if (has("aug") || has("+")) iv = {0, 4, 8};
    else if (!maj && !q.empty() && q[0] == 'm') iv = {0, 3, 7};
    if (q == "5") iv = {0, 7};
    if (has("sus2")) iv[1] = 2;
    if (has("sus4") || q == "sus") iv[1] = 5;
    if (has("m7b5")) iv = {0, 3, 6, 10};
    else if (has("dim7")) iv.push_back(9);
    else if (maj) iv.push_back(11);
    else if (has("7") || (!has("6") && ((has("9") && !has("add9")) || (has("11") && !has("add11")) || (has("13") && !has("add13"))))) iv.push_back(10);
    if (has("6")) iv.push_back(9);
    if (has("9") || has("add2")) iv.push_back(2);
    if (has("11") || has("add11")) iv.push_back(5);
    unsigned m = 0;
    for (int v : iv) m |= 1u << ((root + v) % 12);
    return m;
}

unsigned chordAt(const SongTimeline& tl, int ev, std::string* label) {
    const int from = std::min((int)tl.events.size() - 1, ev);
    for (int i = from; i >= 0 && i > from - 400; --i) {
        const TimelineEvent& e = tl.events[i];
        if (!e.chordName.empty())
            if (unsigned m = chordTones(e.chordName)) {
                if (label) *label = e.chordName;
                return m;
            }
        unsigned m = 0;
        int c = 0;
        for (int k = 0; k < e.noteCount; ++k) {
            const TimelineNote& n = tl.notes[e.firstNote + k];
            if (n.playable()) m |= 1u << (n.midi % 12), ++c;
        }
        if (c >= 3) return m;
    }
    return 0;
}

void fingerRun(const std::vector<int>& frets, std::vector<int>& finger, std::vector<int>& pos) {
    finger.assign(frets.size(), 0);
    pos.assign(frets.size(), 0);
    // Start: the lowest fret of the first notes that fit in four frets
    int lo = 99, hi = -1;
    for (int f : frets) {
        if (f <= 0) continue;
        if (std::max(hi, f) - std::min(lo, f) > 3) break;
        lo = std::min(lo, f), hi = std::max(hi, f);
    }
    int p = hi < 0 ? 1 : lo;
    for (size_t i = 0; i < frets.size(); ++i) {
        const int f = frets[i];
        if (f > 0) {
            if (f < p) p = f;
            else if (f > p + 3) p = f - 3;
            finger[i] = f - p + 1;
        }
        pos[i] = p;
    }
}

void chordFingers(const int fret[6], int finger[6]) {
    std::vector<std::pair<int, int>> notes;  // (fret, string from the low E up)
    int lo = 99, atLo = 0;
    for (int st = 0; st < 6; ++st) {
        finger[st] = 0;
        if (fret[st] > 0) notes.push_back({fret[st], 5 - st}), lo = std::min(lo, fret[st]);
    }
    for (auto& n : notes) atLo += n.first == lo;
    std::sort(notes.begin(), notes.end());
    const bool barre = atLo >= 3;
    int next = barre ? 2 : 1;
    for (auto& n : notes) {
        const int st = 5 - n.second;
        finger[st] = barre && n.first == lo ? 1 : next++;
    }
    if (next > 5)  // more than four fingers: no honest answer
        for (int st = 0; st < 6; ++st) finger[st] = 0;
}

namespace {
// The clear pitches over f0..f1 near midi (octave slips and silence left out)
std::vector<float> pitchesIn(const std::vector<PitchPoint>& pts, uint64_t f0, uint64_t f1, float lo, float hi) {
    std::vector<float> v;
    for (const PitchPoint& p : pts)
        if (p.frame >= f0 && p.frame < f1 && p.midi >= lo && p.midi <= hi && p.clarity >= 0.6f) v.push_back(p.midi);
    return v;
}
}  // namespace

BendCheck checkBend(const std::vector<PitchPoint>& pts, uint64_t f0, uint64_t f1, int midi) {
    BendCheck b;
    std::vector<float> v = pitchesIn(pts, f0, f1, midi - 0.7f, midi + 3.5f);
    if (v.size() < 8) return b;
    b.heard = true;
    std::sort(v.begin(), v.end());
    b.reached = std::max(0.f, v[v.size() * 9 / 10] - (float)midi);  // the top tenth: where the bend was held
    return b;
}

VibratoCheck checkVibrato(const std::vector<PitchPoint>& pts, uint64_t f0, uint64_t f1, float midi, double fs) {
    VibratoCheck r;
    const uint64_t start = f0 + (f1 - f0) / 4;  // after the attack
    std::vector<float> v;
    std::vector<double> t;
    for (const PitchPoint& p : pts)
        if (p.frame >= start && p.frame < f1 && p.midi >= midi - 1.5f && p.midi <= midi + 3.5f && p.clarity >= 0.6f) {
            v.push_back(p.midi);
            t.push_back((double)(p.frame - start) / fs);
        }
    if (v.size() < 20) return r;
    r.heard = true;
    // Take out the slow drift (a straight line), leaving the swing
    double st = 0, sv = 0, stt = 0, stv = 0;
    const double n = (double)v.size();
    for (size_t i = 0; i < v.size(); ++i) st += t[i], sv += v[i], stt += t[i] * t[i], stv += t[i] * v[i];
    const double den = n * stt - st * st, slope = den > 0 ? (n * stv - st * sv) / den : 0, icpt = (sv - slope * st) / n;
    // Half-cycles: the signal crosses from below -h to above +h (or back); each one's peak is its size
    const float h = 0.04f;
    std::vector<float> amps;
    std::vector<double> at;
    int side = 0;
    float peak = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const float x = v[i] - (float)(icpt + slope * t[i]);
        const int sgn = x > h ? 1 : x < -h ? -1 : 0;
        if (sgn != 0 && sgn != side) {
            if (side != 0) amps.push_back(peak), at.push_back(t[i]);
            side = sgn;
            peak = 0;
        }
        peak = std::max(peak, std::fabs(x));
    }
    r.swings = (int)amps.size();
    if (amps.size() < 3) return r;
    double sum = 0, sq = 0;
    for (float a : amps) sum += a, sq += (double)a * a;
    const double mean = sum / (double)amps.size(), sd = std::sqrt(std::max(0.0, sq / (double)amps.size() - mean * mean));
    r.width = (float)(2 * mean);
    r.evenness = mean > 0 ? (float)std::clamp(1.0 - sd / mean, 0.0, 1.0) : 0.f;
    r.rate = at.back() > at.front() ? (float)((double)(amps.size() - 1) / 2.0 / (at.back() - at.front())) : 0.f;
    return r;
}

std::string describeBend(const BendCheck& b, float target) {
    if (!b.heard) return {};
    const int pct = (int)std::lround(100.0 * b.reached / target);
    char buf[96];
    if (pct < 25) return tr("no bend heard \xc2\xb7 push the string up");
    if (pct < 88) std::snprintf(buf, sizeof buf, tr("bend reached %d%% \xc2\xb7 aim a little higher"), pct);
    else if (pct > 115) std::snprintf(buf, sizeof buf, tr("bend went to %d%% \xc2\xb7 ease off a little"), pct);
    else return tr("bend on pitch");
    return buf;
}

std::string describeVibrato(const VibratoCheck& v) {
    if (!v.heard) return {};
    if (v.swings < 3 || v.width < 0.12f) return tr("vibrato: hardly any yet \xc2\xb7 rock the string gently");
    const char* even = v.evenness >= 0.7f ? tr("even") : tr("uneven");
    const char* wide = v.width < 0.35f ? tr("narrow") : v.width < 0.75f ? tr("\xc2\xbc tone") : v.width < 1.4f ? tr("\xc2\xbd tone") : tr("wide");
    char buf[96];
    std::snprintf(buf, sizeof buf, tr("vibrato: %s, %s"), even, wide);
    return buf;
}

}  // namespace gs
