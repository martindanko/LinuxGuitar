// Fretboard tab (F7): play freely and see what you played on a front-on fretboard. The app hears the pitch, not the
// string, so each note lights up at its most likely place (near where your hand has been) with the other places it can
// be played as faint rings. The last few notes stay lit and fade, so a scale or riff leaves its shape on the board.
// Options: every note of the same name lit up (all the Cs), and every position's note name printed on the board.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "common/I18n.h"
#include "ui/App.h"
#include "ui/FretboardDraw.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

constexpr int kLastFret = 22;
constexpr double kTrailSec = 6.0;  // how long a played note stays on the board
constexpr size_t kTrailMax = 10;

// Open-string pitches for the tuning chosen on the Tuner page (string 0 = high e)
const int* openPitches(int tuning) {
    static const int t[3][6] = {{64, 59, 55, 50, 45, 40}, {63, 58, 54, 49, 44, 39}, {64, 59, 55, 50, 45, 38}};
    return t[std::clamp(tuning, 0, 2)];
}

}  // namespace

// Listens for new notes: a pitch held for a few frames that differs from the last one, or the same pitch plucked again
// (the level jumps), or any pitch after a moment of quiet
void App::listenFretboard() {
    const float m = analyzer_.currentMidi(), lvl = analyzer_.levelDb(), noise = analyzer_.noiseDb();
    const double now = ImGui::GetTime();
    const bool sounding = m > 0.f && lvl > noise + 10.f && lvl > -70.f;
    if (!sounding) {
        if (now - heardQuietSince_ > 0.15) heardLast_ = -1;  // after a short silence the same note counts again
        heardCand_ = -1;
        heardMinDb_ = std::min(heardMinDb_, lvl);
        return;
    }
    heardQuietSince_ = now;
    const int n = (int)std::lround(m);
    if (n != heardCand_) {
        heardCand_ = n;
        heardCandFrames_ = 0;
    }
    ++heardCandFrames_;
    heardMinDb_ = std::min(heardMinDb_, lvl);
    const bool repluck = n == heardLast_ && lvl > heardMinDb_ + 8.f;
    if (heardCandFrames_ < 3 || (n == heardLast_ && !repluck)) return;
    if (heardPaused_) return;

    // Where it was most likely played: the place nearest the hand (frets 0..22); ties go to the lower fret
    const int* open = openPitches(settings_.tuning);
    int bestS = -1, bestF = 0;
    float bestCost = 1e9f;
    for (int st = 0; st < 6; ++st) {
        const int f = n - open[st];
        if (f < 0 || f > kLastFret) continue;
        const float cost = (f == 0 ? std::max(0.f, heardHand_ - 3.f) : std::fabs(f - heardHand_)) + 0.01f * f;
        if (cost < bestCost) {
            bestCost = cost;
            bestS = st;
            bestF = f;
        }
    }
    if (bestS < 0) return;  // out of the board's range
    if (bestF > 0) heardHand_ = 0.6f * heardHand_ + 0.4f * bestF;
    heard_.push_back({n, bestS, bestF, now, m});
    if (heard_.size() > 64) heard_.erase(heard_.begin(), heard_.begin() + 32);
    heardLast_ = n;
    heardMinDb_ = lvl;
}

void App::drawFretboardTab() {
    const float s = S();
    listenFretboard();
    const double now = ImGui::GetTime();
    const int* open = openPitches(settings_.tuning);
    const HeardNote* last = heard_.empty() ? nullptr : &heard_.back();
    const float liveMidi = analyzer_.currentMidi();
    const bool live = liveMidi > 0.f && analyzer_.levelDb() > analyzer_.noiseDb() + 10.f;

    // ---- top row: the note, its tuning, where it was probably played; options on the right
    ImGui::BeginGroup();
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 2.6f);
    if (last) ImGui::TextUnformatted(midiToName(last->midi).c_str());
    else ImGui::TextDisabled("--");
    ImGui::PopFont();
    ImGui::EndGroup();
    ImGui::SameLine(0, 18 * s);
    ImGui::BeginGroup();
    if (last) {
        char b[96];
        if (last->fret == 0) std::snprintf(b, sizeof b, tr("%s string open"), stringLabel(last->string));
        else std::snprintf(b, sizeof b, tr("%s string fret %d"), stringLabel(last->string), last->fret);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(stringColor(last->string)), "%s", b);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("(most likely; rings show the other places)"));
    } else {
        ImGui::TextDisabled("%s", tr("Play a note and it lights up where you played it"));
    }
    const float cents = live ? (liveMidi - std::round(liveMidi)) * 100.f : 0.f;
    CentsGauge(cents, live, ImVec2(300 * s, 14 * s));
    ImGui::EndGroup();

    ImGui::SameLine();
    const float chipsW = 520 * s;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 10 * s, ImGui::GetContentRegionMax().x - chipsW));
    ImGui::BeginGroup();
    char same[64];
    std::snprintf(same, sizeof same, tr("Every %s"), last ? pitchClassName(last->midi) : tr("note"));
    ToggleChip(same, &settings_.fbShowSame, P.accent, tr("Light up every place on the neck with the same note name, in every octave"));
    ImGui::SameLine();
    ToggleChip(tr("All note names"), &settings_.fbAllNames, P.cyan, tr("Print every note's name on the fretboard"));
    ImGui::SameLine();
    if (ImGui::Button(heardPaused_ ? tr("Resume") : tr("Pause"))) heardPaused_ = !heardPaused_;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Freeze the board to look at what you played (Space)"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Clear"))) heard_.clear();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Clear the board (C)"));
    if (heardPaused_) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(P.yellow), "%s", tr("Paused: new notes are not added"));
    ImGui::EndGroup();

    // ---- the board
    ImGui::Dummy(ImVec2(0, 6 * s));
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float histH = 56 * s, numH = 28 * s;
    const float boardH = std::min(avail.y - histH - numH - 24 * s, 6 * 84 * s) * 0.72f;  // strings a little closer together
    const float sh = boardH / 6.f, y0 = p.y + sh * 0.5f + 8 * s;
    Board board = makeBoard(p.x + 8 * s, p.x + avail.x - 12 * s, y0, y0 + 5 * sh, 1, kLastFret);
    board.taper = 0.08f;  // a little wider towards the body, as on a real neck
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::Dummy(ImVec2(avail.x, boardH + numH + 16 * s));

    // Notes still on the board, newest last; how faded each is
    std::vector<std::pair<const HeardNote*, float>> trail;
    for (size_t i = heard_.size(); i-- > 0 && trail.size() < kTrailMax;) {
        const double age = heardPaused_ ? (double)(heard_.size() - 1 - i) * 0.5 : now - heard_[i].at;
        if (age > kTrailSec) break;
        trail.push_back({&heard_[i], 1.f - (float)(age / kTrailSec)});
    }
    std::reverse(trail.begin(), trail.end());
    bool hot[32] = {};
    float dim[6] = {};
    for (auto& [n, a] : trail) hot[n->fret] = true;
    drawBoard(dl, board, dim, hot, p.x + 8 * s);

    const float R0 = std::min(sh * 0.40f, 19 * s);
    auto Rf = [&](int f) { return f > 0 ? std::min(R0, 0.48f * (board.wireX(f) - board.wireX(f - 1))) : R0; };  // narrow frets high up
    auto at = [&](int st, int f) { return ImVec2(board.fretX(f), board.strY(st, board.fretX(f))); };
    auto label = [&](ImVec2 c, float size, ImU32 col, const char* t) {
        const ImVec2 ts = boldFont()->CalcTextSizeA(size, FLT_MAX, 0, t);
        dl->AddText(boldFont(), size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, t);
    };
    // Every note's name, small, on every position
    if (settings_.fbAllNames)
        for (int st = 0; st < 6; ++st)
            for (int f = 0; f <= kLastFret; ++f) {
                const ImVec2 c = at(st, f);
                const char* nm = pitchClassName(open[st] + f);
                const bool sharp = nm[1] == '#';
                dl->AddCircleFilled(c, Rf(f) * 0.72f, IM_COL32(16, 12, 10, 190), 24);
                label(c, Rf(f) * (sharp ? 0.72f : 0.95f), IM_COL32(230, 230, 236, sharp ? 170 : 235), nm);
            }
    // Every note with the same name as the last one, in any octave
    if (settings_.fbShowSame && last)
        for (int st = 0; st < 6; ++st)
            for (int f = 0; f <= kLastFret; ++f)
                if ((open[st] + f) % 12 == last->midi % 12 && !(st == last->string && f == last->fret)) {
                    const ImVec2 c = at(st, f);
                    dl->AddCircleFilled(c, Rf(f) * 0.62f, withAlpha(P.accent, 0.30f), 24);
                    dl->AddCircle(c, Rf(f) * 0.62f, withAlpha(P.accent, 0.85f), 24, 2 * s);
                    label(c, Rf(f) * 0.62f, IM_COL32(255, 240, 220, 230), pitchClassName(open[st] + f));
                }
    // The other places the last note (the same pitch) could have been played
    if (last)
        for (int st = 0; st < 6; ++st) {
            const int f = last->midi - open[st];
            if (f < 0 || f > kLastFret || (st == last->string && f == last->fret)) continue;
            dl->AddCircle(at(st, f), Rf(f) * 0.85f, withAlpha(stringColor(st), 0.75f), 28, 2.5f * s);
        }
    // The trail: older notes faded, the newest bright with a glow
    for (size_t k = 0; k < trail.size(); ++k) {
        const HeardNote& n = *trail[k].first;
        const float a = trail[k].second;
        const bool newest = &n == last;
        const ImVec2 c = at(n.string, n.fret);
        const ImU32 col = stringColor(n.string);
        if (newest) {
            const float pulse = std::clamp(1.f - (float)(now - n.at) / 0.6f, 0.f, 1.f);
            dl->AddCircleFilled(c, Rf(n.fret) * (1.4f + 0.5f * pulse), withAlpha(col, 0.22f + 0.3f * pulse), 32);
        }
        const float r = Rf(n.fret) * (newest ? 1.f : 0.8f);
        if (n.fret == 0) dl->AddCircle(c, r * 0.85f, withAlpha(col, a), 32, 4 * s);
        else {
            dl->AddCircleFilled(c, r, withAlpha(col, newest ? 1.f : 0.25f + 0.6f * a), 32);
            if (newest) dl->AddCircle(c, r, IM_COL32(255, 255, 255, 210), 32, 2 * s);
        }
        label(c, r * 0.9f, n.fret == 0 ? withAlpha(col, a) : withAlpha(IM_COL32(18, 18, 20, 255), newest ? 1.f : 0.4f + 0.6f * a),
              pitchClassName(n.midi));
    }

    // ---- what you played, oldest to newest
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    ImGui::TextDisabled("%s", tr("Played:"));
    ImGui::SameLine();
    const size_t from = heard_.size() > 16 ? heard_.size() - 16 : 0;
    if (heard_.empty()) ImGui::TextDisabled("%s", tr("(nothing yet)"));
    for (size_t i = from; i < heard_.size(); ++i) {
        const HeardNote& n = heard_[i];
        const std::string t = midiToName(n.midi);
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const ImVec2 c1(c0.x + ts.x + 14 * s, c0.y + ts.y + 6 * s);
        dl->AddRectFilled(c0, c1, withAlpha(stringColor(n.string), i + 1 == heard_.size() ? 0.9f : 0.35f), 6 * s);
        dl->AddText(ImVec2(c0.x + 7 * s, c0.y + 3 * s), i + 1 == heard_.size() ? IM_COL32(18, 18, 20, 255) : P.text, t.c_str());
        ImGui::Dummy(ImVec2(c1.x - c0.x, c1.y - c0.y));
        ImGui::SameLine(0, 6 * s);
    }
    ImGui::NewLine();
    (void)hp;
    if (!live && heard_.empty())
        ImGui::TextDisabled("%s", tr("Nothing heard yet? Check the \"Input\" meter at the top jumps when you play."));
}

void App::fretboardKeys() {
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) heardPaused_ = !heardPaused_;
    if (ImGui::IsKeyPressed(ImGuiKey_C, false)) heard_.clear();
}

}  // namespace gs
