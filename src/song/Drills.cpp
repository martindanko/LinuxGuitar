// Scales, their boxes on the fretboard, and drills generated from them as .gtab text: a scale-positions drill and
// call and response. The text goes through the normal parser, so a drill is an ordinary song everywhere else.
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "song/Song.h"

namespace gs {

namespace {
const std::vector<int>& intervals(ScaleType t) {
    static const std::vector<int> kMinPent = {0, 3, 5, 7, 10}, kMajPent = {0, 2, 4, 7, 9}, kMajor = {0, 2, 4, 5, 7, 9, 11},
                                  kMinor = {0, 2, 3, 5, 7, 8, 10};
    switch (t) {
        case ScaleType::MajorPent: return kMajPent;
        case ScaleType::Major: return kMajor;
        case ScaleType::Minor: return kMinor;
        default: return kMinPent;  // minor pentatonic, and the blues scale's frame
    }
}
const int kOpen[6] = {64, 59, 55, 50, 45, 40};  // standard tuning, string 0 = high e
}  // namespace

const char* scaleTypeName(ScaleType t) {
    switch (t) {
        case ScaleType::MinorPent: return "minor pentatonic";
        case ScaleType::MajorPent: return "major pentatonic";
        case ScaleType::Blues: return "blues scale";
        case ScaleType::Major: return "major scale";
        case ScaleType::Minor: return "natural minor scale";
    }
    return "";
}
bool scaleIsMinor(ScaleType t) { return t == ScaleType::MinorPent || t == ScaleType::Blues || t == ScaleType::Minor; }
int scaleBoxCount(ScaleType t) { return (int)intervals(t).size(); }
const char* pitchClassLabel(int pc) {
    static const char* kNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    return kNames[((pc % 12) + 12) % 12];
}

unsigned scaleMask(int tonic, ScaleType t) {
    unsigned m = 0;
    for (int v : intervals(t)) m |= 1u << ((tonic + v) % 12);
    if (t == ScaleType::Blues) m |= 1u << ((tonic + 6) % 12);  // the blue note, a flat fifth
    return m;
}

std::vector<std::pair<int, int>> scaleBox(int tonic, ScaleType t, int box) {
    const std::vector<int>& iv = intervals(t);
    const int n = (int)iv.size(), perString = n == 5 ? 2 : 3;
    box = ((box % n) + n) % n;
    // The scale's pitches upwards from the tonic on the low E string (fret 0..11), starting `box` notes higher
    auto build = [&](int start) {
        std::vector<int> pitches;
        int degree = box, octave = 0;
        for (int k = 0; k < 6 * perString; ++k, ++degree) {
            if (degree >= n) degree -= n, octave += 12;
            pitches.push_back(start + octave + iv[degree]);
        }
        std::vector<std::pair<int, int>> out;
        for (int s = 5, k = 0; s >= 0; --s)
            for (int j = 0; j < perString; ++j, ++k) out.push_back({s, pitches[k] - kOpen[s]});
        return out;
    };
    const int start = 40 + (((tonic - 4) % 12) + 12) % 12;  // the tonic on the low E string
    std::vector<std::pair<int, int>> out = build(start);
    int lo = 99, hi = -1;
    for (auto& p : out) lo = std::min(lo, p.second), hi = std::max(hi, p.second);
    if (lo < 0) out = build(start + 12);
    else if (lo >= 12 || hi > 21) out = build(start - 12);  // the lower of the two places on the neck
    if (t == ScaleType::Blues) {  // the blue note a fret below each fifth
        const int fifth = (tonic + 7) % 12;
        std::vector<std::pair<int, int>> b;
        for (auto& p : out) {
            if ((kOpen[p.first] + p.second) % 12 == fifth && p.second > 0) b.push_back({p.first, p.second - 1});
            b.push_back(p);
        }
        out = b;
    }
    return out;
}

int shapeCount(ScaleType t, ShapeSys sys) {
    switch (sys) {
        case ShapeSys::Caged: return 5;
        case ShapeSys::Nps: return intervals(t).size() == 7 ? 7 : 0;
        default: return 1;
    }
}

std::vector<std::pair<int, int>> scaleShape(int tonic, ScaleType t, const ScaleShape& sh) {
    const bool seven = intervals(t).size() == 7;
    const int n = std::max(1, shapeCount(t, sh.sys)), idx = ((sh.index % n) + n) % n;
    if (sh.sys == ShapeSys::Nps && seven) return scaleBox(tonic, t, idx);
    if (sh.sys == ShapeSys::Caged && !seven) return scaleBox(tonic, t, idx);
    std::vector<std::pair<int, int>> out;
    const unsigned mask = scaleMask(tonic, t);
    if (sh.sys == ShapeSys::Caged) {
        // The pentatonic box, with the scale's other notes put on whichever neighbouring string keeps them in the box
        const std::vector<std::pair<int, int>> pb = scaleBox(tonic, t == ScaleType::Major ? ScaleType::MajorPent : ScaleType::MinorPent, idx);
        int lo = 99, hi = -1;
        for (auto& p : pb) lo = std::min(lo, p.second), hi = std::max(hi, p.second);
        auto outside = [&](int f) { return f < lo ? lo - f : f > hi ? f - hi : 0; };
        for (size_t i = 0; i < pb.size(); ++i) {
            out.push_back(pb[i]);
            if (i + 1 == pb.size()) break;
            const int a = kOpen[pb[i].first] + pb[i].second, b = kOpen[pb[i + 1].first] + pb[i + 1].second;
            for (int m = a + 1; m < b; ++m) {
                if (!(mask >> (m % 12) & 1u)) continue;
                const int s0 = pb[i].first, s1 = pb[i + 1].first, f0 = m - kOpen[s0], f1 = m - kOpen[s1];
                const bool useNext = s1 != s0 && f1 >= 0 && outside(f1) < outside(f0);
                out.push_back({useNext ? s1 : s0, useNext ? f1 : f0});
            }
        }
        return out;
    }
    const int a = sh.sys == ShapeSys::Full ? 0 : std::clamp(sh.from, 0, 21);
    const int b = sh.sys == ShapeSys::Full ? 21 : std::min(21, a + std::max(1, sh.width) - 1);
    for (int s = 5; s >= 0; --s)
        for (int f = a; f <= b; ++f)
            if (mask >> ((kOpen[s] + f) % 12) & 1u) out.push_back({s, f});
    return out;
}

std::string shapeLabel(const ScaleShape& sh, bool zh) {
    char b[64];
    const int a = std::clamp(sh.from, 0, 21), e = std::min(21, a + std::max(1, sh.width) - 1);
    switch (sh.sys) {
        case ShapeSys::Full: return zh ? "整个指板" : "whole neck";
        case ShapeSys::Caged: std::snprintf(b, sizeof b, zh ? "CAGED 第 %d 型" : "CAGED shape %d", sh.index + 1); break;
        case ShapeSys::Nps: std::snprintf(b, sizeof b, zh ? "每弦三音 第 %d 把位" : "3-NPS position %d", sh.index + 1); break;
        case ShapeSys::Range: std::snprintf(b, sizeof b, zh ? "第 %d-%d 品" : "frets %d-%d", a, e); break;
    }
    return b;
}

namespace {
const char* scaleTypeNameZh(ScaleType t) {
    static const char* kZh[kScaleTypes] = {"小调五声音阶", "大调五声音阶", "布鲁斯音阶", "大调音阶", "自然小调音阶"};
    return kZh[(int)t];
}
std::string keyName(int tonic, ScaleType t) { return std::string(pitchClassLabel(tonic)) + (scaleIsMinor(t) ? "m" : ""); }
std::string note(const std::pair<int, int>& p) { return std::to_string(p.first + 1) + "." + std::to_string(p.second); }
// Pads a bar of `used` eighths out to 8 with rests
void padBar(std::string& out, int used) {
    for (int r = 8 - used % 8; r < 8 && r > 0;) {
        const int d = r >= 4 && used % 4 == 0 ? 4 : r >= 2 && used % 2 == 0 ? 2 : 1;
        out += d == 4 ? " r/2" : d == 2 ? " r/4" : " r/8";
        r -= d, used += d;
    }
}
}  // namespace

std::vector<int> scaleDrillOrder(int n, int pattern) {
    std::vector<int> order;
    if (pattern == 1) {  // in threes, up then down
        for (int i = 0; i + 2 < n; ++i) order.insert(order.end(), {i, i + 1, i + 2});
        for (int i = n - 1; i - 2 >= 0; --i) order.insert(order.end(), {i, i - 1, i - 2});
    } else {
        for (int i = 0; i < n; ++i) order.push_back(i);
        for (int i = n - 2; i >= 0; --i) order.push_back(i);
    }
    return order;
}

std::string scaleDrillGtab(int tonic, ScaleType t, const ScaleShape& sh, int pattern, int bpm) {
    const std::vector<std::pair<int, int>> b = scaleShape(tonic, t, sh);
    const std::string where = shapeLabel(sh), whereZh = shapeLabel(sh, true);
    const std::vector<int> order = scaleDrillOrder((int)b.size(), pattern);
    char head[768];
    const std::string scale = std::string(pitchClassLabel(tonic)) + " " + scaleTypeName(t);
    const std::string zh = std::string(pitchClassLabel(tonic)) + " " + scaleTypeNameZh(t);
    std::snprintf(head, sizeof head,
                  "title: Scale drill: %s, %s|音阶练习: %s, %s\nartist: Drill|练习\nbpm: %d\ntime: 4/4\nkey: %s\nlevel: 2\n"
                  "desc: The %s, %s, %s, in eighth notes. Turn on Wait mode to learn it, then let the phrase trainer speed it up.|"
                  "%s %s, %s, 八分音符. 先打开等待模式学会它, 再用乐句训练逐步加速.\n---\n@Run\n",
                  scale.c_str(), where.c_str(), zh.c_str(), whereZh.c_str(), bpm, keyName(tonic, t).c_str(), scale.c_str(), where.c_str(),
                  pattern == 1 ? "in threes" : "up and down", zh.c_str(), whereZh.c_str(), pattern == 1 ? "三个一组" : "上行再下行");
    std::string body;
    int used = 0;
    for (size_t k = 0; k < order.size(); ++k) {
        body += (k ? " " : "") + note(b[order[k]]) + (k == 0 ? "/8" : "");
        if (++used % 8 == 0) body += " |\n";
    }
    padBar(body, used);
    return std::string(head) + body + (used % 8 ? " |\n" : "");
}

std::string callResponseGtab(int tonic, ScaleType t, const ScaleShape& sh, int rounds, int bpm, unsigned seed) {
    const std::vector<std::pair<int, int>> b = scaleShape(tonic, t, sh);
    const std::string where = shapeLabel(sh), whereZh = shapeLabel(sh, true);
    const int n = (int)b.size();
    std::mt19937 rng(seed);
    auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(rng) < p; };
    auto pc = [&](int i) { return (kOpen[b[i].first] + b[i].second) % 12; };
    const unsigned home = 1u << tonic | 1u << ((tonic + (scaleIsMinor(t) ? 3 : 4)) % 12) | 1u << ((tonic + 7) % 12);
    char head[768];
    const std::string scale = std::string(pitchClassLabel(tonic)) + " " + scaleTypeName(t);
    const std::string zh = std::string(pitchClassLabel(tonic)) + " " + scaleTypeNameZh(t);
    std::snprintf(head, sizeof head,
                  "title: Call and response: %s, %s|问答练习: %s, %s\nartist: Drill|练习\nbpm: %d\ntime: 4/4\nkey: %s\nlevel: 3\n"
                  "desc: Listen to the short lick in the first bar, then play it back in the second. The licks use the %s, %s, and grow longer as you go.|"
                  "第一小节先听一个短乐句, 第二小节把它弹回来. 乐句来自 %s %s, 会越来越长.\n---\n",
                  scale.c_str(), where.c_str(), zh.c_str(), whereZh.c_str(), bpm, keyName(tonic, t).c_str(), scale.c_str(), where.c_str(), zh.c_str(),
                  whereZh.c_str());
    std::string body;
    for (int r = 0; r < rounds; ++r) {
        // The lick: a few steps through the box, ending on a note of the home chord
        const int len = std::min(6, 3 + r / 3);
        int i = std::uniform_int_distribution<int>(n / 4, n - 1 - n / 4)(rng);
        std::vector<int> lick{i};
        for (int k = 1; k < len; ++k) {
            const int step = (chance(0.7) ? 1 : 2) * (chance(0.5) ? 1 : -1);
            i = std::clamp(i + step, 0, n - 1);
            if (i == lick.back()) i = std::clamp(i - step, 0, n - 1);
            lick.push_back(i);
        }
        for (int d = 0; d < n && !(home >> pc(lick.back()) & 1u); ++d) {  // land home: the nearest chord note
            const int up = std::min(n - 1, lick.back() + 1), dn = std::max(0, lick.back() - 1);
            lick.back() = (home >> pc(up) & 1u) ? up : (home >> pc(dn) & 1u) ? dn : (d % 2 ? up : dn);
        }
        // Its rhythm in eighths: mostly eighths and quarters, the last note held, at most six eighths with a rest after
        std::vector<int> dur(lick.size(), 1);
        int total = (int)lick.size();
        for (size_t k = 0; k + 1 < lick.size() && total < 5; ++k)
            if (chance(0.35)) dur[k] = 2, ++total;
        dur.back() = std::max(1, std::min(6 - (total - 1), 2));
        auto bar = [&](bool call) {
            std::string s;
            int used = 0;
            for (size_t k = 0; k < lick.size(); ++k) {
                s += " " + note(b[lick[k]]) + (dur[k] == 2 ? "/4" : "/8") + (call ? "c" : "");
                used += dur[k];
            }
            padBar(s, used);
            return s + " |";
        };
        char sec[64];
        std::snprintf(sec, sizeof sec, "@Round_%d|第%d轮", r + 1, r + 1);
        body += std::string(sec) + "\n" + bar(true) + bar(false) + "\n";
    }
    return std::string(head) + body;
}

}  // namespace gs
