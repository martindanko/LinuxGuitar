// Practice page, "Fretboard" view: a big front-on fretboard showing where to play next. The next note or chord is
// drawn as large dots with a countdown ring above; the few notes after it show as faded, numbered dots, so the shape
// of the phrase (and where the hand is going) is visible. Strings the next note doesn't use are dimmed. A thin
// timing strip along the bottom keeps the rhythm without watching a lane. High e on top, as everywhere else.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "common/I18n.h"
#include "practice/Lead.h"
#include "ui/App.h"
#include "ui/FretboardDraw.h"
#include "ui/TabStrip.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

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
    std::string d = x.listen ? std::string(tr("listen")) + " " : std::string();  // a call isn't the same step as its answer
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

// ---- Lead view: roles and path (colors from Lead.h so the pitch trail agrees)
constexpr ImU32 kRoot = kLeadRoot, kTone = kLeadChord, kScale = kLeadScale;

// A dashed line
void dashed(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float w, float dash, float gap) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1) return;
    for (float t = 0; t < len; t += dash + gap) {
        const float t1 = std::min(len, t + dash);
        dl->AddLine(ImVec2(a.x + dx * t / len, a.y + dy * t / len), ImVec2(a.x + dx * t1 / len, a.y + dy * t1 / len), col, w);
    }
}

}  // namespace

void App::drawFretboardView(ImVec2 size) {
    if (settings_.tabView && practice_.timeline()) {
        drawTabView(size);
        return;
    }
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawCard(dl, p, q, 14 * s, IM_COL32(24, 27, 33, 255));  // the view sits on a card
    dl->PushClipRect(p, q, true);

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
    const bool roles = settings_.leadRoles, path = settings_.leadPath;
    const size_t maxSteps = path ? 8 : 4;
    if (tl && ev >= 0)
        for (int i = ev; i < (int)tl->events.size() && seq.size() < maxSteps && i < ev + 200; ++i) {
            const std::string d = describe(*tl, tl->events[i]);
            if (d.empty()) continue;
            if (d == prev) {
                if (seq.size() == 1) ++repeats;
                continue;
            }
            seq.push_back(i);
            prev = d;
        }

    // ---- How much help to show: full, roots only, or none (play from memory). Auto fades it as you play cleanly
    int streak = 0;
    bool missed = false;
    if (tl && ev > 0)
        for (int i = std::min(ev, (int)results_.size()) - 1; i >= 0 && streak < 40; --i) {
            const Judge j = results_[i].judge;
            if (j == Judge::Pending) continue;
            if (j == Judge::Miss || j == Judge::WrongPitch) {
                missed = streak == 0 && tl->events[i].time > pos - 3.0 * speed;  // just now
                break;
            }
            ++streak;
        }
    if (holding && holdSince_ < 0) holdSince_ = now;
    if (!holding) holdSince_ = -1;
    if (holding && ev >= 0 && ev < (int)results_.size() && results_[ev].attempts > 0) missed = true;  // a wrong note while waiting
    const int help = std::clamp(settings_.leadHelp, 0, 3);
    helpLevel_ = help == 3 ? (missed ? 0 : streak < 8 ? 0 : streak < 20 ? 1 : 2) : help;
    const bool hidden = helpLevel_ == 2;
    const bool hint = hidden && (missed || (holdSince_ >= 0 && now - holdSince_ > 1.5));

    // The whole neck, nut to fret 22, a little wider towards the body as on a real guitar
    const int first = 1, last = 22;

    // Layout: header (ring, title, "then"), the board, fret numbers, the timing strip
    const float headH = 64 * s, stripH = 46 * s, numH = 22 * s, pad = 16 * s;
    const float bx1 = q.x - pad;
    const float bottom = q.y - stripH - numH - 20 * s;                          // room for header and board
    const float boardH = std::max(30 * s, std::min(bottom - p.y - headH, 6 * 76 * s) * 0.72f);  // never negative, however small the window  // strings a little closer together           // not too tall in full screen
    const float hy = p.y + (bottom - p.y - headH - boardH) * 0.5f;             // header top: the pair is centred
    const float sh = boardH / 6.f, by0 = hy + headH + sh * 0.5f, by1 = by0 + 5 * sh;
    Board board = makeBoard(p.x + pad, bx1, by0, by1, first, last);
    board.taper = 0.08f;
    auto fretX = [&](int f) { return board.fretX(f); };
    auto strY = [&](int st, int f) { return board.strY(st, board.fretX(f)); };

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

    bool hotFret[32] = {};  // fret numbers lit where the next note is
    if (!seq.empty() && !hidden)
        forNotes(*tl, tl->events[seq[0]], [&](const TimelineNote& n) {
            if (n.fret >= 0 && n.fret < 32) hotFret[n.fret] = true;
        });
    drawBoard(dl, board, boardDim_, hotFret, p.x + pad);

    // ---- the dots: later notes first (faded, numbered), the next one last (big, on top)
    const float R0 = std::max(3 * s, std::min(sh * 0.42f, 20 * s));
    // Which steps land on each spot (string, fret); a spot is drawn once, as its earliest step
    std::vector<std::vector<int>> stepsAt(6 * 32);
    auto spot = [](const TimelineNote& n) { return n.string * 32 + std::clamp(n.fret, 0, 31); };
    for (int k = 0; k < (int)seq.size(); ++k)
        forNotes(*tl, tl->events[seq[k]], [&](const TimelineNote& n) {
            auto& v = stepsAt[spot(n)];
            if (v.empty() || v.back() != k) v.push_back(k);
        });
    int seqNotes[8] = {};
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
    // ---- Fingers for the next steps (single notes), and where the hand sits
    std::vector<int> stepFret(seq.size(), -1), stepFinger, stepPos;
    for (size_t k = 0; k < seq.size(); ++k) {
        int c = 0, f = -1;
        forNotes(*tl, tl->events[seq[k]], [&](const TimelineNote& n) { ++c, f = n.fret; });
        if (c == 1) stepFret[k] = f;
    }
    fingerRun(stepFret, stepFinger, stepPos);
    const int handPos = seq.empty() ? 1 : stepPos[0];
    int chordFinger[6] = {};  // the next step, if it's a chord
    if (!seq.empty() && seqNotes[0] >= 2) {
        int fr[6] = {-1, -1, -1, -1, -1, -1};
        forNotes(*tl, tl->events[seq[0]], [&](const TimelineNote& n) { fr[n.string] = n.fret; });
        chordFingers(fr, chordFinger);
    }

    // ---- Roles: the key's scale (pentatonic) around where the hand is, coloured root / chord tone / scale
    unsigned chordMask = 0, scaleBits = 0;
    int tonic = keyTonic_;
    std::string chordLabel;
    auto roleColor = [&](int midi) {
        const int pc = midi % 12;
        return pc == tonic ? kRoot : (chordMask >> pc & 1u) ? kTone : kScale;
    };
    if (tl && roles) {
        if (keyOf_ != tl.get()) {
            const SongKey k = findKey(*tl);
            keyTonic_ = k.tonic, keyMinor_ = k.minor, keyOf_ = tl.get();
            tonic = keyTonic_;
        }
        const int sc = std::clamp(settings_.leadScale, 0, kScaleTypes);
        scaleBits = sc == 0 ? SongKey{keyTonic_, keyMinor_}.pentatonic() : scaleMask(tonic, (ScaleType)(sc - 1));
        chordMask = chordAt(*tl, ev >= 0 ? ev : (int)tl->events.size() - 1, &chordLabel);
        // Where the hand is: the frets of the next notes, at least four frets wide
        int lo = 99, hi = -1;
        for (int k = 0; k < (int)seq.size(); ++k)
            forNotes(*tl, tl->events[seq[k]], [&](const TimelineNote& n) {
                if (n.fret > 0) lo = std::min(lo, n.fret), hi = std::max(hi, n.fret);
            });
        if (hi < 0) lo = 1, hi = 3;
        while (hi - lo < 3) (lo > 1 && (hi - lo) % 2) ? --lo : ++hi;
        lo = std::max(1, lo - (hi - lo < 4 ? 1 : 0));
        hi = std::min(last, hi);
        const float r = R0 * 0.8f;
        for (int st = 0; st < 6; ++st)
            for (int f = (lo <= 2 ? 0 : lo); f <= hi; ++f) {
                const int m = (int)tl->song->tuning[st] + tl->song->capo + f, pc = m % 12;
                if (!stepsAt[st * 32 + f].empty()) continue;  // a note to play: drawn below
                if (!(scaleBits >> pc & 1u) && !(chordMask >> pc & 1u)) continue;
                if (hidden || (helpLevel_ == 1 && pc != tonic)) continue;  // fading help
                const ImVec2 c(fretX(f), strY(st, f));
                const float rr = f > 0 ? std::min(r, 0.42f * (board.wireX(f) - board.wireX(f - 1))) : r;
                const ImU32 col = roleColor(m);
                const float a = col == kScale ? 0.6f : 0.85f;
                if (f == 0) dl->AddCircle(c, rr, withAlpha(col, a), 24, 2 * s);
                else dl->AddCircleFilled(c, rr, withAlpha(col, a), 24);
                if (rr < 7 * s) continue;  // too small for a name
                char fb[4] = "";
                if (settings_.leadFingers && f > 0 && f >= handPos && f <= handPos + 3) std::snprintf(fb, sizeof fb, "%d", f - handPos + 1);
                const char* nm = *fb ? fb : pitchClassName(m);
                const ImVec2 ts = boldFont()->CalcTextSizeA(rr * 1.05f, FLT_MAX, 0, nm);
                dl->AddText(boldFont(), rr * 1.05f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                            f == 0 ? withAlpha(col, a) : IM_COL32(18, 18, 20, 220), nm);
            }
    }

    // ---- Path: a dashed line through the notes in order, from the last two played; technique marks on the way
    auto centre = [&](int i, ImVec2& c) {  // the middle of an event's notes on the board
        float x = 0, y = 0;
        int n = 0;
        forNotes(*tl, tl->events[i], [&](const TimelineNote& t) {
            if (t.fret != 0 && (t.fret < first || t.fret > last)) return;
            x += fretX(t.fret), y += strY(t.string, t.fret), ++n;
        });
        if (n) c = ImVec2(x / n, y / n);
        return n > 0;
    };
    if (tl && path && !seq.empty() && !hidden) {
        std::vector<int> played;  // the last two notes played, newest first
        std::string last1 = describe(*tl, tl->events[seq[0]]);
        for (int i = seq[0] - 1; i >= 0 && played.size() < 2 && i > seq[0] - 100; --i) {
            const std::string d = describe(*tl, tl->events[i]);
            if (d.empty() || d == last1) continue;
            played.push_back(i);
            last1 = d;
        }
        std::vector<std::pair<int, bool>> pts;  // event, played
        for (auto it = played.rbegin(); it != played.rend(); ++it) pts.push_back({*it, true});
        for (int i : seq) pts.push_back({i, false});
        auto isChord = [&](int i) {
            int c = 0;
            forNotes(*tl, tl->events[i], [&](const TimelineNote&) { ++c; });
            return c >= 3;
        };
        pts.erase(std::remove_if(pts.begin(), pts.end(), [&](const std::pair<int, bool>& p) { return isChord(p.first); }), pts.end());
        for (size_t k = 0; k < played.size(); ++k) {  // the notes just played, small and dim
            forNotes(*tl, tl->events[played[k]], [&](const TimelineNote& n) {
                if (!stepsAt[spot(n)].empty() || (n.fret != 0 && (n.fret < first || n.fret > last))) return;
                const ImVec2 c(fretX(n.fret), strY(n.string, n.fret));
                dl->AddCircleFilled(c, R0 * 0.45f, withAlpha(roles ? roleColor(n.midi) : stringColor(n.string), 0.3f), 20);
            });
        }
        for (size_t k = 1; k < pts.size(); ++k) {
            ImVec2 a, b;
            if (!centre(pts[k - 1].first, a) || !centre(pts[k].first, b)) continue;
            const bool done = pts[k].second;
            dashed(dl, a, b, IM_COL32(255, 255, 255, done ? 50 : 120), 2 * s, 7 * s, 5 * s);
            // How the second note is reached: hammer-on, pull-off, slide
            const char* mark = nullptr;
            forNotes(*tl, tl->events[pts[k].first], [&](const TimelineNote& n) {
                if (n.flags & NF_Hammer) mark = "h";
                else if (n.flags & NF_Pull) mark = "p";
                else if (n.flags & NF_Slide) mark = "/";
            });
            if (mark && !done) {
                const ImVec2 mpt((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
                const ImVec2 ts = boldFont()->CalcTextSizeA(15 * s, FLT_MAX, 0, mark);
                dl->AddRectFilled(ImVec2(mpt.x - ts.x * 0.5f - 5 * s, mpt.y - ts.y * 0.5f - 1 * s),
                                  ImVec2(mpt.x + ts.x * 0.5f + 5 * s, mpt.y + ts.y * 0.5f + 1 * s), IM_COL32(20, 22, 30, 230), 6 * s);
                dl->AddText(boldFont(), 15 * s, ImVec2(mpt.x - ts.x * 0.5f, mpt.y - ts.y * 0.5f), IM_COL32(240, 240, 245, 255), mark);
            }
        }
    }

    if (hidden && hint && !seq.empty())  // play from memory: a dashed ring where the next note is, after a miss or a pause
        forNotes(*tl, tl->events[seq[0]], [&](const TimelineNote& n) {
            if (n.fret != 0 && (n.fret < first || n.fret > last)) return;
            const ImVec2 c(fretX(n.fret), strY(n.string, n.fret));
            const float R = R0 * 0.9f;
            for (int i = 0; i < 16; i += 2)
                dl->PathArcTo(c, R, 6.2832f * i / 16, 6.2832f * (i + 1) / 16, 6), dl->PathStroke(IM_COL32(255, 255, 255, 170), 0, 2 * s);
        });
    for (int k = hidden ? -1 : (int)seq.size() - 1; k >= 0; --k) {
        const TimelineEvent& e = tl->events[seq[k]];
        forNotes(*tl, e, [&](const TimelineNote& n) {
            if (n.fret != 0 && (n.fret < first || n.fret > last)) return;
            const std::vector<int>& steps = stepsAt[spot(n)];
            if (steps.empty() || steps[0] != k) return;  // drawn as an earlier step
            const ImVec2 c(fretX(n.fret), strY(n.string, n.fret));
            const float R = n.fret > 0 ? std::min(R0, 0.48f * (board.wireX(n.fret) - board.wireX(n.fret - 1))) : R0;  // narrow frets high up
            const ImU32 col = roles ? roleColor(n.midi) : stringColor(n.string);
            if (path && (n.flags & NF_Bend) && n.fret > 0) {  // a bend: an arrow up from the dot, the way the string is pushed
                const float ax = c.x + R * 0.95f, ay = c.y, h = std::min(sh * 0.8f, 30 * s);
                const ImU32 w = IM_COL32(255, 255, 255, k == 0 ? 230 : 130);
                dl->PathLineTo(ImVec2(ax, ay));
                dl->PathBezierQuadraticCurveTo(ImVec2(ax + 12 * s, ay), ImVec2(ax + 12 * s, ay - h), 10);
                dl->PathStroke(w, 0, 2 * s);
                dl->AddTriangleFilled(ImVec2(ax + 6 * s, ay - h + 2 * s), ImVec2(ax + 18 * s, ay - h + 2 * s), ImVec2(ax + 12 * s, ay - h - 8 * s), w);
                dl->AddText(boldFont(), 13 * s, ImVec2(ax + 20 * s, ay - h - 6 * s), w, tr("bend"));
            }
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
                const int fg = seqNotes[0] == 1 ? stepFinger[0] : chordFinger[n.string];
                const bool showFinger = settings_.leadFingers && n.fret > 0 && fg > 0;
                if (showFinger) std::snprintf(b, sizeof b, "%d", fg);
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
                const float a = std::max(0.22f, 0.55f - (path ? 0.06f : 0.12f) * k);
                const float r = R * 0.72f;
                if (n.fret == 0) dl->AddCircle(c, r, withAlpha(col, a), 28, 2.5f * s);
                else dl->AddCircleFilled(c, r, withAlpha(col, a * 0.8f), 28);
                char b[12];
                std::snprintf(b, sizeof b, "%d", k + 1);
                const bool fing = settings_.leadFingers;
                if (fing) {  // the finger inside (single notes; chords get theirs when they're next), the step number outside
                    dl->AddText(boldFont(), 12 * s, ImVec2(c.x + r * 0.8f, c.y - r - 8 * s), withAlpha(IM_COL32(255, 255, 255, 255), a + 0.25f), b);
                    if (stepFinger[k] > 0 && n.fret > 0) std::snprintf(b, sizeof b, "%d", stepFinger[k]);
                    else b[0] = 0;
                }
                const ImVec2 ts = (fing ? boldFont() : ImGui::GetFont())->CalcTextSizeA(r * 1.1f, FLT_MAX, 0, b);
                dl->AddText(fing ? boldFont() : ImGui::GetFont(), r * 1.1f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                            fing ? IM_COL32(18, 18, 20, 230) : withAlpha(IM_COL32(255, 255, 255, 255), a + 0.2f), b);
                if (fing && k > 0 && stepPos[k] != stepPos[k - 1] && stepFret[k] > 0) {  // the hand moves here
                    char sb[32];
                    std::snprintf(sb, sizeof sb, tr("shift to fret %d"), stepPos[k]);
                    const ImVec2 st2 = ImGui::CalcTextSize(sb);
                    dl->AddText(ImVec2(c.x - st2.x * 0.5f, c.y + r + 2 * s), IM_COL32(240, 192, 112, 230), sb);
                }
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
        if (count < 3) {  // what to do with the note
            const char* how = nullptr;
            forNotes(*tl, e, [&](const TimelineNote& n) {
                if (n.flags & NF_Bend) how = tr("bend it up");
                else if (n.flags & NF_Hammer) how = tr("hammer-on");
                else if (n.flags & NF_Pull) how = tr("pull-off");
                else if (n.flags & NF_Slide) how = tr("slide into it");
                else if ((n.flags & NF_Vibrato) && !how) how = tr("vibrato");
            });
            if (how) sub += std::string(" \xc2\xb7 ") + how;
        }
        const float tx = rc.x + Rr + 16 * s;
        if (repeats > 1) title += " \xc3\x97" + std::to_string(repeats);  // "Am ×2": strum it twice
        if (e.listen) {  // call and response: this one is played for you
            title = std::string(tr("Listen")) + ": " + title;
            sub = tr("then play it back");
            subCol = P.cyan;
        }
        dl->AddText(boldFont(), 32 * s, ImVec2(tx, hy + 6 * s), P.text, title.c_str());
        const float tw = boldFont()->CalcTextSizeA(32 * s, FLT_MAX, 0, title.c_str()).x;
        if (!hidden) dl->AddText(ImGui::GetFont(), 17 * s, ImVec2(tx + tw + 14 * s, hy + 20 * s), subCol, sub.c_str());
        if (holding) {
            const char* w = tr("Waiting for you...");
            dl->AddText(boldFont(), 16 * s, ImVec2(q.x - pad - TextWidth(w) * 1.1f, hy + 20 * s), P.cyan, w);
        } else if (!then.empty() && !hidden) {  // the next change after it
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

    // ---- how much help, under the header on the left
    if (tl && help != 0) {
        static const char* kLevel[3] = {"full", "roots only", "none, play from memory"};
        char b[96];
        if (help == 3) std::snprintf(b, sizeof b, tr("Help: %s \xc2\xb7 %d clean in a row"), tr(kLevel[helpLevel_]), streak);
        else std::snprintf(b, sizeof b, tr("Help: %s"), tr(kLevel[helpLevel_]));
        dl->AddText(ImVec2(p.x + pad, hy + headH - ImGui::GetFontSize() - 6 * s), P.textDim, b);
    }

    // ---- the roles legend, under the header on the right
    if (tl && roles) {
        static const char* kNm[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
        char a[48], b[64], c[64];
        std::snprintf(a, sizeof a, tr("Root %s"), kNm[tonic]);
        std::snprintf(b, sizeof b, tr("Chord %s"), chordLabel.empty() ? tr("now") : chordLabel.c_str());
        const int sc = std::clamp(settings_.leadScale, 0, kScaleTypes);
        const ScaleType st = sc == 0 ? (keyMinor_ ? ScaleType::MinorPent : ScaleType::MajorPent) : (ScaleType)(sc - 1);
        std::snprintf(c, sizeof c, "%s %s", kNm[tonic], tr(scaleTypeName(st)));
        const char* items[3] = {a, b, c};
        const ImU32 cols[3] = {kRoot, kTone, kScale};
        const bool showChord = chordMask != 0;
        float w = 0;
        for (int i = 0; i < 3; ++i)
            if (i != 1 || showChord) w += ImGui::CalcTextSize(items[i]).x + 26 * s;
        float x = q.x - pad - w;
        const float y = hy + headH - ImGui::GetFontSize() - 6 * s;
        for (int i = 0; i < 3; ++i) {
            if (i == 1 && !showChord) continue;
            dl->AddCircleFilled(ImVec2(x + 6 * s, y + ImGui::GetFontSize() * 0.5f), 5 * s, cols[i], 16);
            dl->AddText(ImVec2(x + 15 * s, y), P.textDim, items[i]);
            x += ImGui::CalcTextSize(items[i]).x + 26 * s;
        }
    }

    // ---- timing strip: the next few seconds, each note a block on a single line; it reaches the marker when due
    if (tl) {
        const float sx0 = p.x + pad, sx1 = q.x - pad, sy0 = q.y - stripH - 10 * s, sy1 = q.y - 10 * s;
        const float nowX = sx0 + (sx1 - sx0) * 0.12f, secW = (sx1 - nowX) / 5.f;  // 5 seconds ahead
        dl->AddRectFilled(ImVec2(sx0, sy0), ImVec2(sx1, sy1), IM_COL32(15, 17, 21, 255), 10 * s);  // sunken
        dl->AddRectFilled(ImVec2(sx0, sy0), ImVec2(sx1, sy0 + 3 * s), IM_COL32(0, 0, 0, 70), 10 * s, ImDrawFlags_RoundCornersTop);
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
            const ImU32 col = hidden ? IM_COL32(150, 154, 164, 255) : cnt >= 3 ? P.accent : stringColor(topSt);  // no string colours from memory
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
            if (x > sx0 && *b && !hidden) dl->AddText(ImVec2(x + 4 * s, (sy0 + sy1) * 0.5f - ImGui::GetFontSize() * 0.5f), IM_COL32(18, 18, 20, done ? 120 : 255), b);
        }
        dl->AddLine(ImVec2(nowX, sy0 - 2 * s), ImVec2(nowX, sy1 + 2 * s), P.accent, 3 * s);
    }
    dl->PopClipRect();
}

// The Tab view: the whole song as tab, four bars a row, coloured as on the neck; the bar being played lit and kept in
// view; click a bar to play from there
void App::drawTabView(ImVec2 size) {
    auto tl = practice_.timeline();
    PracticeAudio& pa = practice_.audio();
    const bool roles = settings_.leadRoles;
    if (tabColsOf_ != tl.get() || tabColsRoles_ != roles) {
        tabColsOf_ = tl.get(), tabColsRoles_ = roles;
        if (keyOf_ != tl.get()) {
            const SongKey k = findKey(*tl);
            keyTonic_ = k.tonic, keyMinor_ = k.minor, keyOf_ = tl.get();
        }
        tabCols_.clear();
        tabColOfEvent_.assign(tl->events.size(), 0);
        tabBarNames_.assign(tl->barTimes.size(), std::string());
        const int nb = (int)tl->barTimes.size();
        std::string lastChord;
        for (int i = 0; i < (int)tl->events.size(); ++i) {
            const TimelineEvent& e = tl->events[i];
            tabColOfEvent_[i] = (int)tabCols_.size();
            if (nb == 0) continue;
            const int bar = std::clamp(e.bar, 0, nb - 1);
            const double b0 = tl->barTimes[bar], b1 = bar + 1 < nb ? tl->barTimes[bar + 1] : std::max(tl->length, b0 + 0.1);
            if (!e.chordName.empty() && e.chordName != lastChord) {
                if (tabBarNames_[bar].empty()) tabBarNames_[bar] = e.chordName;
                lastChord = e.chordName;
            }
            const unsigned chord = roles ? chordAt(*tl, i) : 0;
            ui::TabColumn c;
            c.bar = bar;
            c.at = (float)std::clamp((e.time - b0) / (b1 - b0), 0.0, 0.999);
            forNotes(*tl, e, [&](const TimelineNote& n) {
                if (n.flags & NF_TieFromPrev) return;
                const int pc = n.midi % 12;
                const ImU32 col = !roles ? stringColor(n.string) : pc == keyTonic_ ? kRoot : (chord >> pc & 1u) ? kTone : kScale;
                c.notes.push_back({n.string, n.fret, col, (n.flags & NF_Dead) != 0});
            });
            if (!c.notes.empty()) tabCols_.push_back(std::move(c));
        }
    }
    const int ev = nextEventIndex();
    const bool holding = pa.holding();
    const double pos = pa.position();
    const int nb = (int)tl->barTimes.size();
    ui::TabStripView v;
    v.totalBars = std::max(1, nb);
    v.cur = ev >= 0 && ev < (int)tabColOfEvent_.size() ? tabColOfEvent_[ev] : (ev < 0 ? (int)tabCols_.size() : -1);
    v.curBar = nb ? std::clamp(ev >= 0 && holding ? tl->events[ev].bar : tl->barAt(pos), 0, nb - 1) : 0;
    v.numbers = helpLevel_ != 2;
    if (!holding && pa.state() == TransportState::Playing && nb) {
        const int b = tl->barAt(pos);
        const double b1 = b + 1 < nb ? tl->barTimes[b + 1] : std::max(tl->length, tl->barTimes[b] + 0.1);
        v.playhead = b + (float)std::clamp((pos - tl->barTimes[b]) / (b1 - tl->barTimes[b]), 0.0, 0.999);
    }
    const float footH = 30 * S();  // the Full screen button sits under the page
    const int bar = drawTabPage("##tabview", ImVec2(size.x, size.y - footH), tabCols_, v, tabPagePractice_, &tabBarNames_);
    ImGui::Dummy(ImVec2(size.x, footH));
    if (bar >= 0 && bar < nb) practice_.seek(tl->barTimes[bar]);
}

}  // namespace gs
