// Practice page, "Fretboard" view: a big front-on fretboard showing where to play next. The next note or chord is
// drawn as large dots with a countdown ring above; the few notes after it show as faded, numbered dots, so the shape
// of the phrase (and where the hand is going) is visible. Strings the next note doesn't use are dimmed. A thin
// timing strip along the bottom keeps the rhythm without watching a lane. High e on top, as everywhere else.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "common/I18n.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

bool fretMarker(int f) { return f == 3 || f == 5 || f == 7 || f == 9 || f == 15 || f == 17 || f == 19 || f == 21; }

// Playable notes of an event
template <class F>
void forNotes(const SongTimeline& tl, const TimelineEvent& e, F f) {
    for (int k = 0; k < e.noteCount; ++k) {
        const TimelineNote& n = tl.notes[e.firstNote + k];
        if (n.playable() && n.string >= 0 && n.string < 6) f(n);
    }
}

// What an event asks for: the chord's name, or "B 0" / "G 2 D 2" for a note or two; "" if nothing to play
std::string describe(const SongTimeline& tl, const TimelineEvent& x) {
    int c = 0;
    std::string d;
    forNotes(tl, x, [&](const TimelineNote& n) {
        ++c;
        char b[16];
        std::snprintf(b, sizeof b, "%s%d ", stringLabel(n.string), n.fret);
        d += b;
    });
    if (c >= 3) return x.chordName.empty() ? d : x.chordName;
    if (!d.empty()) d.pop_back();
    return d;
}

}  // namespace

void App::drawFretboardView(ImVec2 size) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p, q, true);
    dl->AddRectFilled(p, q, IM_COL32(16, 18, 24, 255), 6 * s);

    auto tl = practice_.timeline();
    PracticeAudio& pa = practice_.audio();
    const int ev = tl ? nextEventIndex() : -1;
    const bool holding = pa.holding();
    const float speed = std::max(0.25f, settings_.speed);
    const double pos = pa.position();
    const double now = ImGui::GetTime();

    // The next few changes, for the dots: [0] = the next note or chord, then up to three more. A note or chord
    // played again straight after is one step (the header says how many times).
    std::vector<int> seq;
    int repeats = 1;
    std::string prev;
    if (tl && ev >= 0)
        for (int i = ev; i < (int)tl->events.size() && seq.size() < 4 && i < ev + 200; ++i) {
            const std::string d = describe(*tl, tl->events[i]);
            if (d.empty()) continue;
            if (d == prev) {
                if (seq.size() == 1) ++repeats;
                continue;
            }
            seq.push_back(i);
            prev = d;
        }

    // Fret window: the nut and 12 frets, or a 12-fret stretch around where the notes are
    int maxF = 0, minF = 99;
    for (int i : seq)
        forNotes(*tl, tl->events[i], [&](const TimelineNote& n) {
            maxF = std::max(maxF, n.fret);
            if (n.fret > 0) minF = std::min(minF, n.fret);
        });
    const int span = 12;
    int first = 1;
    if (maxF > span) first = std::max(1, std::min(minF - 1, maxF - span + 1));
    const int last = first + span - 1;

    // Layout: header (ring, title, "then"), the board, fret numbers, the timing strip
    const float headH = 64 * s, stripH = 46 * s, numH = 22 * s, pad = 16 * s;
    const float labelW = 30 * s, openW = 34 * s;  // string names, and room left of the nut for open-string rings
    const float bx0 = p.x + pad + labelW + openW, bx1 = q.x - pad;
    const float bottom = q.y - stripH - numH - 20 * s;                          // room for header and board
    const float boardH = std::min(bottom - p.y - headH, 6 * 76 * s);           // not too tall in full screen
    const float hy = p.y + (bottom - p.y - headH - boardH) * 0.5f;             // header top: the pair is centred
    const float sh = boardH / 6.f, by0 = hy + headH + sh * 0.5f, by1 = by0 + 5 * sh;
    const float fw = (bx1 - bx0) / span;
    auto fretX = [&](int f) { return f == 0 ? bx0 - openW * 0.55f : bx0 + (f - first + 0.5f) * fw; };
    auto strY = [&](int st) { return by0 + stringRow(st) * sh; };

    // Which strings the next note or chord uses (the rest are dimmed as it comes)
    bool used[6] = {};
    float until = 99.f;
    if (!seq.empty()) {
        forNotes(*tl, tl->events[seq[0]], [&](const TimelineNote& n) { used[n.string] = true; });
        until = (float)((tl->events[seq[0]].time - pos) / speed);
    }
    const float dimTarget = (!seq.empty() && (holding || until < 1.4f)) ? 1.f : 0.f;
    const float dt = std::min(0.05f, ImGui::GetIO().DeltaTime);
    for (int i = 0; i < 6; ++i) boardDim_[i] += ((used[i] ? 0.f : dimTarget) - boardDim_[i]) * std::min(1.f, dt * 8.f);

    // ---- the board
    dl->AddRectFilled(ImVec2(bx0, by0 - sh * 0.5f), ImVec2(bx1, by1 + sh * 0.5f), IM_COL32(64, 44, 30, 255), 4 * s);
    for (int f = first; f <= last; ++f) {
        const float cx = fretX(f);
        if (fretMarker(f)) dl->AddCircleFilled(ImVec2(cx, (by0 + by1) * 0.5f), 6 * s, IM_COL32(225, 215, 195, 120));
        if (f == 12 || f == 24) {
            dl->AddCircleFilled(ImVec2(cx, by0 + sh * 1.5f), 6 * s, IM_COL32(225, 215, 195, 120));
            dl->AddCircleFilled(ImVec2(cx, by0 + sh * 3.5f), 6 * s, IM_COL32(225, 215, 195, 120));
        }
        char b[8];
        std::snprintf(b, sizeof b, "%d", f);
        ImU32 nc = P.textDim;
        if (!seq.empty())
            forNotes(*tl, tl->events[seq[0]], [&](const TimelineNote& n) {
                if (n.fret == f) nc = P.yellow;
            });
        const ImVec2 ts = boldFont()->CalcTextSizeA(16 * s, FLT_MAX, 0, b);
        dl->AddText(boldFont(), 16 * s, ImVec2(cx - ts.x * 0.5f, by1 + sh * 0.5f + 6 * s), nc, b);
    }
    for (int f = 0; f <= span; ++f) {  // fret wires (the nut when the window starts at fret 1)
        const float x = bx0 + f * fw;
        const bool nut = f == 0 && first == 1;
        dl->AddLine(ImVec2(x, by0 - sh * 0.5f), ImVec2(x, by1 + sh * 0.5f), nut ? IM_COL32(235, 230, 215, 255) : IM_COL32(175, 175, 182, 255),
                    nut ? 6 * s : 2 * s);
    }
    for (int st = 0; st < 6; ++st) {  // strings: tinted in their colour, dimmed if the next note doesn't use them
        const float y = strY(st), k = 1.f - 0.65f * boardDim_[st];
        const ImU32 c = stringColor(st);
        dl->AddLine(ImVec2(bx0 - openW, y), ImVec2(bx1, y), withAlpha(IM_COL32(215, 215, 222, 255), 0.85f * k), (1.2f + st * 0.45f) * s);
        dl->AddLine(ImVec2(bx0 - openW, y), ImVec2(bx1, y), withAlpha(c, 0.35f * k), (3.f + st * 0.5f) * s);
        dl->AddText(boldFont(), 17 * s, ImVec2(p.x + pad, y - 9 * s), withAlpha(c, 0.4f + 0.6f * k), stringLabel(st));
    }

    // ---- the dots: later notes first (faded, numbered), the next one last (big, on top)
    const float R = std::min(sh * 0.42f, 20 * s);
    // Which steps land on each spot (string, fret); a spot is drawn once, as its earliest step
    std::vector<std::vector<int>> stepsAt(6 * 32);
    auto spot = [](const TimelineNote& n) { return n.string * 32 + std::clamp(n.fret, 0, 31); };
    for (int k = 0; k < (int)seq.size(); ++k)
        forNotes(*tl, tl->events[seq[k]], [&](const TimelineNote& n) {
            auto& v = stepsAt[spot(n)];
            if (v.empty() || v.back() != k) v.push_back(k);
        });
    int seqNotes[4] = {};
    for (int k = 0; k < (int)seq.size(); ++k) forNotes(*tl, tl->events[seq[k]], [&](const TimelineNote&) { ++seqNotes[k]; });
    auto badge = [&](ImVec2 c, float r, const std::vector<int>& v) {  // the other steps on this spot
        if (v.size() < 2) return;
        char b[24] = "";
        for (size_t i = 1; i < v.size(); ++i) {
            char n[16];
            std::snprintf(n, sizeof n, i > 1 ? " %d" : "%d", v[i] + 1);
            std::strncat(b, n, sizeof b - std::strlen(b) - 1);
        }
        const float fs = 13 * s;
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, b);
        const ImVec2 a(c.x + r * 0.55f, c.y + r * 0.35f), z(a.x + ts.x + 10 * s, a.y + ts.y + 4 * s);
        dl->AddRectFilled(a, z, IM_COL32(20, 22, 30, 235), 7 * s);
        dl->AddRect(a, z, IM_COL32(255, 255, 255, 90), 7 * s, 0, 1 * s);
        dl->AddText(boldFont(), fs, ImVec2(a.x + 5 * s, a.y + 2 * s), IM_COL32(235, 235, 240, 255), b);
    };
    for (int k = (int)seq.size() - 1; k >= 0; --k) {
        const TimelineEvent& e = tl->events[seq[k]];
        forNotes(*tl, e, [&](const TimelineNote& n) {
            if (n.fret != 0 && (n.fret < first || n.fret > last)) return;
            const std::vector<int>& steps = stepsAt[spot(n)];
            if (steps.empty() || steps[0] != k) return;  // drawn as an earlier step
            const ImVec2 c(fretX(n.fret), strY(n.string));
            const ImU32 col = stringColor(n.string);
            if (k == 0) {
                const float pulse = holding ? 0.5f + 0.5f * std::sin((float)now * 6.f) : std::clamp(1.f - until / 1.4f, 0.f, 1.f);
                dl->AddCircleFilled(c, R * (1.35f + 0.25f * pulse), withAlpha(holding ? P.cyan : col, 0.18f + 0.2f * pulse), 32);
                if (n.fret == 0) {
                    dl->AddCircle(c, R * 0.85f, col, 32, 4 * s);
                } else {
                    dl->AddCircleFilled(c, R, col, 32);
                    dl->AddCircle(c, R, IM_COL32(255, 255, 255, 200), 32, 2 * s);
                }
                char b[12];
                const char* nn = settings_.noteNames ? pitchClassName(n.midi) : "";
                std::snprintf(b, sizeof b, "%s", n.fret == 0 ? nn : std::to_string(n.fret).c_str());
                if (*b) {
                    const ImVec2 ts = boldFont()->CalcTextSizeA(R * 1.1f, FLT_MAX, 0, b);
                    dl->AddText(boldFont(), R * 1.1f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), n.fret == 0 ? col : IM_COL32(18, 18, 20, 255), b);
                }
                if (settings_.noteNames && n.fret > 0) {  // the note's name just above the dot
                    const char* nm = pitchClassName(n.midi);
                    const ImVec2 ts = boldFont()->CalcTextSizeA(14 * s, FLT_MAX, 0, nm);
                    dl->AddText(boldFont(), 14 * s, ImVec2(c.x + R * 0.8f, c.y - R - ts.y * 0.6f), IM_COL32(240, 240, 245, 230), nm);
                }
            } else {
                const float a = 0.55f - 0.12f * k;
                const float r = R * 0.72f;
                if (n.fret == 0) dl->AddCircle(c, r, withAlpha(col, a), 28, 2.5f * s);
                else dl->AddCircleFilled(c, r, withAlpha(col, a * 0.8f), 28);
                char b[12];
                std::snprintf(b, sizeof b, "%d", k + 1);
                const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(r * 1.1f, FLT_MAX, 0, b);
                dl->AddText(ImGui::GetFont(), r * 1.1f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), withAlpha(IM_COL32(255, 255, 255, 255), a + 0.2f), b);
            }
            if (k == 0 && seqNotes[0] < 3) badge(c, R, steps);  // "3": this spot comes round again
        });
    }

    // ---- header: countdown ring, what to play, and the change after it
    if (!seq.empty()) {
        const TimelineEvent& e = tl->events[seq[0]];
        const float Rr = 22 * s;
        const ImVec2 rc(p.x + pad + Rr, hy + 8 * s + Rr);
        const float t01 = holding ? 1.f : std::clamp(1.f - until / 2.f, 0.f, 1.f);
        dl->PathArcTo(rc, Rr, 0, 6.2832f, 40);
        dl->PathStroke(IM_COL32(255, 255, 255, 40), 0, 5 * s);
        if (t01 > 0.f) {
            dl->PathArcTo(rc, Rr, -1.5708f, -1.5708f + 6.2832f * t01, 40);
            dl->PathStroke(holding ? P.cyan : (t01 > 0.92f ? P.yellow : P.accent), 0, 5 * s);
        }
        char cnt[16];
        if (holding) std::snprintf(cnt, sizeof cnt, "%s", tr("Now"));
        else std::snprintf(cnt, sizeof cnt, "%.1f", std::max(0.f, until));
        const ImVec2 cs = boldFont()->CalcTextSizeA(14 * s, FLT_MAX, 0, cnt);
        dl->AddText(boldFont(), 14 * s, ImVec2(rc.x - cs.x * 0.5f, rc.y - cs.y * 0.5f), P.text, cnt);

        const std::string then = seq.size() > 1 ? describe(*tl, tl->events[seq[1]]) : std::string();
        std::string title, sub;
        ImU32 subCol = P.textDim;
        int count = 0;
        forNotes(*tl, e, [&](const TimelineNote&) { ++count; });
        if (count >= 3) {
            title = e.chordName.empty() ? tr("Chord") : e.chordName;
            char b[48];
            std::snprintf(b, sizeof b, tr("%d strings"), count);
            sub = b;
        } else {
            forNotes(*tl, e, [&](const TimelineNote& n) {
                if (!title.empty()) title += "  ";
                title += pitchClassName(n.midi);
                if (sub.empty()) {
                    char b[64];
                    if (n.fret == 0) std::snprintf(b, sizeof b, tr("%s string open"), stringLabel(n.string));
                    else std::snprintf(b, sizeof b, tr("%s string fret %d"), stringLabel(n.string), n.fret);
                    sub = b;
                    subCol = stringColor(n.string);
                }
            });
        }
        const float tx = rc.x + Rr + 16 * s;
        if (repeats > 1) title += " \xc3\x97" + std::to_string(repeats);  // "Am ×2": strum it twice
        dl->AddText(boldFont(), 32 * s, ImVec2(tx, hy + 6 * s), P.text, title.c_str());
        const float tw = boldFont()->CalcTextSizeA(32 * s, FLT_MAX, 0, title.c_str()).x;
        dl->AddText(ImGui::GetFont(), 17 * s, ImVec2(tx + tw + 14 * s, hy + 20 * s), subCol, sub.c_str());
        if (holding) {
            const char* w = tr("Waiting for you...");
            dl->AddText(boldFont(), 16 * s, ImVec2(q.x - pad - TextWidth(w) * 1.1f, hy + 20 * s), P.cyan, w);
        } else if (!then.empty()) {  // the next change after it
            char b[64];
            std::snprintf(b, sizeof b, "%s %s", tr("then"), then.c_str());
            const ImVec2 ts = ImGui::CalcTextSize(b);
            const ImVec2 c0(q.x - pad - ts.x - 16 * s, hy + 16 * s);
            dl->AddRectFilled(c0, ImVec2(q.x - pad, c0.y + ts.y + 8 * s), IM_COL32(255, 255, 255, 22), 8 * s);
            dl->AddText(ImVec2(c0.x + 8 * s, c0.y + 4 * s), P.textDim, b);
        }
    } else {
        const char* t = tl ? tr("Song finished") : tr("No song yet");
        dl->AddText(boldFont(), 20 * s, ImVec2(p.x + pad, hy + 20 * s), P.textDim, t);
    }

    // ---- timing strip: the next few seconds, each note a block on a single line; it reaches the marker when due
    if (tl) {
        const float sx0 = p.x + pad, sx1 = q.x - pad, sy0 = q.y - stripH - 10 * s, sy1 = q.y - 10 * s;
        const float nowX = sx0 + (sx1 - sx0) * 0.12f, secW = (sx1 - nowX) / 5.f;  // 5 seconds ahead
        dl->AddRectFilled(ImVec2(sx0, sy0), ImVec2(sx1, sy1), IM_COL32(255, 255, 255, 10), 6 * s);
        auto xAt = [&](double t) { return nowX + (float)((t - pos) / speed) * secW; };
        for (size_t b = 0; b < tl->beatTimes.size(); ++b) {
            const float x = xAt(tl->beatTimes[b]);
            if (x < sx0 || x > sx1) continue;
            const bool bar = b < tl->beatAccent.size() && tl->beatAccent[b];
            dl->AddLine(ImVec2(x, sy0 + 4 * s), ImVec2(x, sy1 - 4 * s), IM_COL32(255, 255, 255, bar ? 70 : 25), bar ? 2 * s : 1 * s);
        }
        for (int i = std::max(0, tl->eventAt(pos - 1.0 * speed)); i < (int)tl->events.size(); ++i) {
            const TimelineEvent& e = tl->events[i];
            const float x = xAt(e.time);
            if (x > sx1) break;
            float x2 = xAt(e.time + std::max(0.12, e.dur * 0.9));
            if (x2 < sx0) continue;
            int topSt = -1, cnt = 0;
            forNotes(*tl, e, [&](const TimelineNote& n) {
                ++cnt;
                if (topSt < 0 || n.string > topSt) topSt = n.string;
            });
            if (cnt == 0) continue;
            const bool done = i < ev;
            const ImU32 col = cnt >= 3 ? P.accent : stringColor(topSt);
            const float m = 9 * s;
            dl->AddRectFilled(ImVec2(std::max(x, sx0), sy0 + m), ImVec2(std::min(std::max(x2, x + 18 * s), sx1), sy1 - m),
                              withAlpha(col, done ? 0.25f : 0.85f), 5 * s);
            char b[16];
            if (cnt >= 3) std::snprintf(b, sizeof b, "%s", e.chordName.c_str());
            else {
                const TimelineNote* first = nullptr;
                forNotes(*tl, e, [&](const TimelineNote& n) { if (!first) first = &n; });
                std::snprintf(b, sizeof b, "%s%d", stringLabel(first->string), first->fret);
            }
            if (x > sx0 && *b) dl->AddText(ImVec2(x + 4 * s, (sy0 + sy1) * 0.5f - ImGui::GetFontSize() * 0.5f), IM_COL32(18, 18, 20, done ? 120 : 255), b);
        }
        dl->AddLine(ImVec2(nowX, sy0 - 2 * s), ImVec2(nowX, sy1 + 2 * s), P.accent, 3 * s);
    }
    dl->PopClipRect();
}

}  // namespace gs
