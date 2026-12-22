// Scales tab (F9): pick a key, a scale and a box, then practise it three ways.
//   Explore: no clock. Each note of the box you play gets a green ring; find them all and the dots fade (every dot,
//            then roots only, then none) so you find them again from memory. A wrong note is never marked.
//   Run:     the box up and down (or in threes) against the metronome, looped. A clean loop speeds it up, a sloppy
//            one slows it down; the best tempo per box is kept.
//   Call and response: the app plays a short lick from the box, you play it back.
// Run and Call and response are generated drills (song/Drills.cpp) played on the practice engine; leaving the tab or
// stopping puts the song that was open back.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>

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
const int kOpen[6] = {64, 59, 55, 50, 45, 40};
constexpr int kRunBaseBpm = 60;  // Run's drill is written at 60 BPM; the tempo is the playback speed

// The box's notes with their pitches
struct BoxNote {
    int string, fret, midi;
};
std::vector<BoxNote> boxNotes(int tonic, ScaleType t, const ScaleShape& sh) {
    std::vector<BoxNote> v;
    for (auto& p : scaleShape(tonic, t, sh)) v.push_back({p.first, p.second, kOpen[p.first] + p.second});
    return v;
}
void fretSpan(const std::vector<BoxNote>& b, int& lo, int& hi) {
    lo = 99, hi = 0;
    for (auto& n : b) lo = std::min(lo, n.fret), hi = std::max(hi, n.fret);
}
// The chosen shape (shape `idx` of the chosen kind)
ScaleShape shapeOf(const Settings& st, int idx) { return ScaleShape{(ShapeSys)st.scSys, idx, st.scFrom, st.scWidth}; }
}  // namespace

std::string App::scaleKey(int box) const {
    // Boxes keep their old keys: the pentatonics' CAGED shapes and major and minor's 3-NPS positions are the old boxes
    const Settings& st = settings_;
    const ShapeSys sys = (ShapeSys)st.scSys;
    const bool seven = scaleBoxCount((ScaleType)st.drillScale) == 7;
    char b[48];
    if (sys == ShapeSys::Full) std::snprintf(b, sizeof b, "%d %d full", st.drillTonic, st.drillScale);
    else if (sys == ShapeSys::Range) std::snprintf(b, sizeof b, "%d %d r %d %d", st.drillTonic, st.drillScale, st.scFrom, st.scWidth);
    else if (sys == ShapeSys::Caged && seven) std::snprintf(b, sizeof b, "%d %d c %d", st.drillTonic, st.drillScale, box);
    else std::snprintf(b, sizeof b, "%d %d %d", st.drillTonic, st.drillScale, box);
    return b;
}

void App::loadScaleProgress() {
    std::ifstream f(dataDir() + "/scale_progress.tsv");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream is(line);
        std::string key;
        int best = 0;
        long long when = 0;
        if (std::getline(is, key, '\t') && (is >> best >> when)) scProg_[key] = {best, when};
    }
}

void App::saveScaleProgress() const {
    std::string out;
    for (auto& [k, v] : scProg_) out += k + "\t" + std::to_string(v.first) + "\t" + std::to_string(v.second) + "\n";
    writeFile(dataDir() + "/scale_progress.tsv", out);
}

void App::startScaleSession(int mode) {
    const ScaleType type = (ScaleType)settings_.drillScale;
    if ((ShapeSys)settings_.scSys == ShapeSys::Full) return;  // the whole neck is for exploring
    const ScaleShape sh = shapeOf(settings_, settings_.drillBox);
    std::string text = mode == 1 ? scaleDrillGtab(settings_.drillTonic, type, sh, settings_.drillPattern, kRunBaseBpm)
                                 : callResponseGtab(settings_.drillTonic, type, sh, settings_.crRounds, settings_.crBpm,
                                                    (unsigned)std::time(nullptr));
    auto song = std::make_shared<Song>();
    std::string err;
    if (!parseGtab(text, *song, err)) {
        toast(err, true);
        return;
    }
    if (trainerOn_) stopTrainer();
    practice_.stop();
    practice_.loadSong(song);
    PracticeAudio& pa = practice_.audio();
    if (mode == 1) {  // the whole drill, round and round
        auto tl = practice_.timeline();
        pa.loopA.store(0.0);
        pa.loopB.store(tl ? tl->length : 0.0);
        pa.loopOn = true;
        scTempo_ = std::clamp(settings_.drillBpm, 40, 180);
    } else {
        pa.loopOn = false;
    }
    scOn_ = true;
    scSession_ = mode;
    scMsg_.clear();
    syncPractice();
    scLastPass_ = practice_.passNumber();
    practice_.play();
}

void App::stopScaleSession() {
    if (!scOn_) return;
    scOn_ = false;
    practice_.stop();
    practice_.audio().loopOn = false;
    practice_.loadSong(song_ ? song_ : std::make_shared<Song>());  // the song that was open
    syncPractice();
}

void App::stepScaleSession() {
    if (!scOn_) return;
    if (tab_ != Tab::Scales) {  // the drill belongs to this tab
        stopScaleSession();
        return;
    }
    if (scSession_ != 1) return;
    // Run: after each loop, faster if it was clean, slower if it was sloppy
    for (const PassSummary& ps : practice_.passes()) {
        if (ps.pass <= scLastPass_ || ps.stats.judged == 0) continue;
        scLastPass_ = ps.pass;
        const int acc = (int)std::lround(100.0 * ps.stats.hitRate());
        const int was = (int)std::lround(scTempo_);
        char b[128];
        if (ps.wait) {  // waiting for each note: no tempo to judge
            std::snprintf(b, sizeof b, tr("Round done, %d%% first time \xc2\xb7 turn off Wait to play it in time"), acc);
            scMsgCol_ = acc >= 90 ? P.green : P.textDim;
        } else if (acc >= 90) {
            auto& pr = scProg_[scaleKey(settings_.drillBox)];
            pr.first = std::max(pr.first, was);
            pr.second = (long long)std::time(nullptr);
            scTempo_ = std::min(180.0, scTempo_ + 4);
            std::snprintf(b, sizeof b, tr("Clean run! %d \xe2\x86\x92 %d BPM"), was, (int)scTempo_);
            scMsgCol_ = P.green;
        } else if (acc < 70) {
            scTempo_ = std::max(40.0, scTempo_ - 4);
            std::snprintf(b, sizeof b, tr("%d%% \xc2\xb7 a little slower: %d BPM"), acc, (int)scTempo_);
            scMsgCol_ = P.yellow;
        } else {
            std::snprintf(b, sizeof b, tr("%d%% \xc2\xb7 again at %d BPM"), acc, was);
            scMsgCol_ = P.textDim;
        }
        scMsg_ = b;
    }
}

void App::onScaleSessionFinished() {
    const auto ps = practice_.passes();
    if (scSession_ == 2 && !ps.empty()) {
        char b[128];
        std::snprintf(b, sizeof b, tr("You played back %d of %d notes"), ps.back().stats.hits(), ps.back().stats.judged);
        scMsg_ = b;
        scMsgCol_ = ps.back().stats.hitRate() >= 0.8f ? P.green : P.yellow;
        scProg_[scaleKey(settings_.drillBox)].second = (long long)std::time(nullptr);
    }
    stopScaleSession();
}

void App::scalesKeys() {
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        if (scOn_) stopScaleSession();
        else if (settings_.scMode > 0) startScaleSession(settings_.scMode);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_T, false) && settings_.scMode == 1) settings_.tabView = !settings_.tabView;
    int& step = (ShapeSys)settings_.scSys == ShapeSys::Range ? settings_.scFrom : settings_.drillBox;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) --step;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) ++step;
}

void App::drawScalesTab() {
    const float s = S();
    Settings& st = settings_;
    st.drillTonic = std::clamp(st.drillTonic, 0, 11);
    st.drillScale = std::clamp(st.drillScale, 0, kScaleTypes - 1);
    st.scMode = std::clamp(st.scMode, 0, 2);
    const ScaleType type = (ScaleType)st.drillScale;
    st.scSys = std::clamp(st.scSys, 0, 3);
    if (shapeCount(type, (ShapeSys)st.scSys) == 0) st.scSys = (int)ShapeSys::Caged;  // no 3-NPS for the pentatonics
    st.scWidth = std::clamp(st.scWidth, 3, 7);
    st.scFrom = std::clamp(st.scFrom, 0, 22 - st.scWidth);
    const ShapeSys sys = (ShapeSys)st.scSys;
    const int nBoxes = shapeCount(type, sys);
    st.drillBox = ((st.drillBox % nBoxes) + nBoxes) % nBoxes;
    const std::vector<BoxNote> box = boxNotes(st.drillTonic, type, shapeOf(st, st.drillBox));
    const int tonic = st.drillTonic;
    const unsigned triad = 1u << tonic | 1u << ((tonic + (scaleIsMinor(type) ? 3 : 4)) % 12) | 1u << ((tonic + 7) % 12);
    auto roleCol = [&](int midi) { return midi % 12 == tonic ? (ImU32)kLeadRoot : (triad >> (midi % 12) & 1u) ? (ImU32)kLeadChord : (ImU32)kLeadScale; };

    // A new key, scale or box starts afresh
    char what[48];
    std::snprintf(what, sizeof what, "%d %d %d %d %d %d", tonic, st.drillScale, st.drillBox, st.scSys, st.scFrom, st.scWidth);
    if (scWhat_ != what) {
        scWhat_ = what;
        scFound_.assign(box.size(), false);
        scStage_ = 0;
        scHeardSeen_ = heard_.size();
        if (scOn_) stopScaleSession();
    }
    if (st.scMode != 0 && !scOn_) scHeardSeen_ = heard_.size();

    // Explore: what was just played
    if (st.scMode == 0) {
        listenFretboard();
        for (; scHeardSeen_ < heard_.size(); ++scHeardSeen_) {
            const int m = heard_[scHeardSeen_].midi;
            bool hit = false;
            for (size_t i = 0; i < box.size(); ++i)
                if (box[i].midi == m) scFound_[i] = hit = true;
            if (!hit && !(scaleMask(tonic, type) >> (m % 12) & 1u)) scWrongMidi_ = m, scWrongAt_ = ImGui::GetTime();
        }
        if (!box.empty() && std::all_of(scFound_.begin(), scFound_.end(), [](bool b) { return b; })) {
            scProg_[scaleKey(st.drillBox)].second = (long long)std::time(nullptr);
            static const char* kNext[3] = {"All found! Now with the roots only", "All found! Now from memory, no dots", "All found from memory. Well done!"};
            scMsg_ = tr(kNext[scStage_]);
            scMsgCol_ = P.green;
            if (scStage_ < 2) {
                ++scStage_;
                scFound_.assign(box.size(), false);
            }
        }
    }

    // ================= left: choose
    const float leftW = 250 * s;
    ImGui::BeginChild("##scchoose", ImVec2(leftW, 0), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("%s", tr("Key"));
    for (int k = 0; k < 12; ++k) {
        if (k % 6) ImGui::SameLine(0, 4 * s);
        const bool on = k == tonic;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(90, 62, 26, 255));
        if (ImGui::Button(pitchClassLabel(k), ImVec2((leftW - 50 * s) / 6.f, 0))) st.drillTonic = k;
        if (on) ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("Scale"));
    for (int k = 0; k < kScaleTypes; ++k) {
        std::string nm = tr(scaleTypeName((ScaleType)k));  // a heading here: "Minor pentatonic"
        if (!nm.empty() && nm[0] >= 'a' && nm[0] <= 'z') nm[0] = (char)(nm[0] - 'a' + 'A');
        if (ImGui::Selectable(nm.c_str(), k == st.drillScale)) st.drillScale = k;
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("Where on the neck"));
    {  // the neck from the nut to fret 17, and each box as a bar on its own row; click one to choose it
        const float mw = ImGui::GetContentRegionAvail().x, rowH = 15 * s, numH = 16 * s, mh = numH + rowH * nBoxes + 4 * s;
        const ImVec2 mp = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##scmap", ImVec2(mw, mh));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const int lastF = sys == ShapeSys::Full || sys == ShapeSys::Range ? 21 : 17;
        auto wx = [&](float n) {  // fret wire n, spaced as on a guitar
            const float g = 1.f - std::pow(2.f, -n / 12.f), G = 1.f - std::pow(2.f, -(float)lastF / 12.f);
            return mp.x + 4 * s + (mw - 8 * s) * g / G;
        };
        dl->AddRectFilled(ImVec2(wx(0), mp.y + numH), ImVec2(wx(lastF), mp.y + mh), IM_COL32(52, 32, 22, 255), 3 * s);
        for (int f = 0; f <= lastF; ++f) {
            dl->AddLine(ImVec2(wx(f), mp.y + numH), ImVec2(wx(f), mp.y + mh), f == 0 ? IM_COL32(232, 224, 204, 255) : IM_COL32(150, 150, 158, 120),
                        f == 0 ? 3 * s : 1 * s);
            if (f == 3 || f == 5 || f == 7 || f == 9 || f == 12 || f == 15 || f == 17) {
                char n[8];
                std::snprintf(n, sizeof n, "%d", f);
                const float x = (wx(f - 1) + wx(f)) * 0.5f, tw = ImGui::CalcTextSize(n).x * 0.85f;
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.85f, ImVec2(x - tw * 0.5f, mp.y), P.textDim, n);
            }
        }
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        int clicked = -1;
        for (int b = 0; b < nBoxes; ++b) {
            int lo, hi;
            fretSpan(boxNotes(tonic, type, shapeOf(st, b)), lo, hi);
            const float x0 = wx((float)std::max(0, lo - 1)) + 1 * s, x1 = wx((float)std::min(lastF, hi)) - 1 * s;
            const float y0 = mp.y + numH + 2 * s + rowH * b, y1 = y0 + rowH - 3 * s;
            const bool on = b == st.drillBox;
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), on ? P.accent : IM_COL32(205, 200, 190, 150), 4 * s);
            char n[16];
            std::snprintf(n, sizeof n, "%d", b + 1);
            const float fs = rowH - 3 * s;
            const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, n);
            dl->AddText(boldFont(), fs, ImVec2((x0 + x1 - ts.x) * 0.5f, y0 + (y1 - y0 - ts.y) * 0.5f), IM_COL32(24, 20, 18, 255), n);
            if (mouse.y >= y0 && mouse.y < y0 + rowH && mouse.x >= x0 && mouse.x <= x1) clicked = b;
        }
        if (ImGui::IsItemClicked() && clicked >= 0) st.drillBox = clicked;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Click a shape to practise it (\xe2\x86\x90 \xe2\x86\x92 also step through them)"));
    }
    // The notes in the shape, from the root up, coloured by role; then what the colours mean
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("In this shape"));
    {
        unsigned pcs = 0;
        for (auto& n : box) pcs |= 1u << (n.midi % 12);
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        const float r = 16 * s, step = 2 * r + 6 * s;
        ImVec2 c = ImGui::GetCursorScreenPos();
        c.x += r, c.y += r + 2 * s;
        int k = 0;
        for (int i = 0; i < 12; ++i) {
            const int pc = (tonic + i) % 12;
            if (!(pcs >> pc & 1u)) continue;
            const ImVec2 at(c.x + (k % 6) * step, c.y + (k / 6) * step);
            ldl->AddCircleFilled(at, r, roleCol(pc + 60), 32);
            const char* nm = pitchClassLabel(pc);
            const ImVec2 ts = boldFont()->CalcTextSizeA(14 * s, FLT_MAX, 0, nm);
            ldl->AddText(boldFont(), 14 * s, ImVec2(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f), IM_COL32(21, 22, 26, 255), nm);
            ++k;
        }
        ImGui::Dummy(ImVec2(0, ((k + 5) / 6) * step + 2 * s));
    }
    ImGui::Spacing();
    {
        static const char* kNm[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
        const std::string chord = std::string(kNm[tonic]) + (scaleIsMinor(type) ? "m" : "");
        char a[48], b[64], c[64];
        std::snprintf(a, sizeof a, tr("Root %s"), kNm[tonic]);
        std::snprintf(b, sizeof b, tr("Chord tones of %s"), chord.c_str());
        std::snprintf(c, sizeof c, "%s", tr("Other scale notes"));
        const char* items[4] = {a, b, c, tr("Found")};
        const ImU32 cols[4] = {kLeadRoot, kLeadChord, kLeadScale, P.green};
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        for (int i = 0; i < (st.scMode == 0 ? 4 : 3); ++i) {
            const ImVec2 lp = ImGui::GetCursorScreenPos();
            const ImVec2 dc(lp.x + 6 * s, lp.y + ImGui::GetFontSize() * 0.5f);
            if (i == 3) ldl->AddCircle(dc, 5 * s, cols[i], 16, 2 * s);
            else ldl->AddCircleFilled(dc, 5 * s, cols[i], 16);
            ImGui::SetCursorScreenPos(ImVec2(lp.x + 18 * s, lp.y));
            ImGui::TextDisabled("%s", items[i]);
        }
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 10 * s);

    // ================= right: modes, status, the board, the boxes
    ImGui::BeginChild("##scmain", ImVec2(0, 0), ImGuiChildFlags_None);
    {
        const char* modes[3] = {tr("Explore"), tr("Run"), tr("Call and response")};
        for (int m = 0; m < 3; ++m) {
            if (m) ImGui::SameLine(0, 4 * s);
            const bool on = st.scMode == m;
            if (on) {
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(200, 128, 40, 255));
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(20, 20, 22, 255));
            }
            if (ImGui::Button(modes[m]) && st.scMode != m) {
                stopScaleSession();
                st.scMode = m;
                scMsg_.clear();
            }
            if (on) ImGui::PopStyleColor(2);
        }
        ImGui::SameLine(0, 24 * s);
        ToggleChip(tr("Fingers"), &st.leadFingers, P.accent, tr("Finger numbers in the dots (1 index .. 4 little finger)"));
        ImGui::SameLine(0, 6 * s);
        ToggleChip(tr("Note names"), &st.scNames, P.accent, tr("Note names beside the dots"));
        if (st.scMode == 1) {  // Run: the neck, or the run as a page of tab
            ImGui::SameLine(0, 24 * s);
            for (int k = 0; k < 2; ++k) {
                if (k) ImGui::SameLine(0, 2 * s);
                const bool on = st.tabView == (k == 1);
                if (on) {
                    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(200, 128, 40, 255));
                    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(20, 20, 22, 255));
                }
                if (ImGui::Button(k ? tr("Tab") : tr("Neck"))) st.tabView = k == 1;
                if (on) ImGui::PopStyleColor(2);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Neck: the fretboard to play along with. Tab: the run as tab to study (T)"));
            }
        }
    }

    // ---- status line for the mode
    auto tl = practice_.timeline();
    const int ev = scOn_ ? nextEventIndex() : -1;
    const bool listening = scOn_ && tl && ev >= 0 && tl->events[ev].listen;
    const int found = (int)std::count(scFound_.begin(), scFound_.end(), true);
    ImGui::Dummy(ImVec2(0, 4 * s));
    ImGui::BeginGroup();
    char big[64], sub[160];
    ImU32 bigCol = P.text;
    if (st.scMode == 0) {
        std::snprintf(big, sizeof big, tr("%d of %d found"), found, (int)box.size());
        static const char* kStage[3] = {"Any order, no clock: play every note of the box.", "Roots only now: find them all again.",
                                        "From memory: no dots, find every note."};
        std::snprintf(sub, sizeof sub, "%s", tr(kStage[scStage_]));
    } else if (st.scMode == 1) {
        if (st.scWait) std::snprintf(big, sizeof big, "%s", scOn_ && practice_.audio().holding() ? tr("Your note...") : tr("At your pace"));
        else std::snprintf(big, sizeof big, tr("%d BPM"), scOn_ ? (int)std::lround(scTempo_) : st.drillBpm);
        const int best = scProg_.count(scaleKey(st.drillBox)) ? scProg_[scaleKey(st.drillBox)].first : 0;
        if (st.scWait) std::snprintf(sub, sizeof sub, "%s", tr("Waiting for each note: learn the order, then turn Wait off"));
        else if (best) std::snprintf(sub, sizeof sub, tr("Eighth notes \xc2\xb7 best %d BPM \xc2\xb7 clean runs speed it up"), best);
        else std::snprintf(sub, sizeof sub, "%s", tr("Eighth notes \xc2\xb7 clean runs speed it up, sloppy ones slow it down"));
    } else {
        if (!scOn_) std::snprintf(big, sizeof big, "%s", tr("Ready"));
        else std::snprintf(big, sizeof big, "%s", listening ? tr("Listen...") : practice_.audio().holding() ? tr("Your note...") : tr("Your turn"));
        bigCol = listening ? P.cyan : P.text;
        int round = 0;
        if (scOn_ && tl && ev >= 0)
            for (int i = 0; i <= ev; ++i)
                if (tl->events[i].listen && (i == 0 || !tl->events[i - 1].listen)) ++round;
        if (scOn_) std::snprintf(sub, sizeof sub, tr("Round %d of %d \xc2\xb7 listen, then play it back"), std::max(1, round), st.crRounds);
        else std::snprintf(sub, sizeof sub, "%s", tr("The app plays a short lick from the box; you play it back in the next bar"));
    }
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 2.0f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(bigCol), "%s", big);
    ImGui::PopFont();
    ImGui::TextDisabled("%s", sub);
    if (!scMsg_.empty()) {
        ImGui::SameLine(0, 16 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(scMsgCol_), "%s", scMsg_.c_str());
    }
    ImGui::EndGroup();
    // The controls, in one line on the right of the status, Start last
    {
        const ImGuiStyle& gs = ImGui::GetStyle();
        const float gap = 14 * s, radio = ImGui::GetFrameHeight() + gs.ItemInnerSpacing.x;
        float w = 0;
        if (st.scMode == 0) w = TextWidth(tr("Start over")) + 2 * gs.FramePadding.x;
        else {
            w = ToggleChipWidth(tr("Wait for me")) + gap + 110 * s;
            if (st.scMode == 1)
                w += radio * 2 + TextWidth(tr("Up and down")) + TextWidth(tr("In threes")) + gs.ItemSpacing.x + gap + TextWidth(tr("Start at")) +
                     gs.ItemSpacing.x + 130 * s + gap;
            else
                w += TextWidth(tr("Rounds")) + TextWidth(tr("Tempo")) + 2 * gs.ItemSpacing.x + 100 * s + 120 * s + 14 * s + gap;
        }
        const float top = ImGui::GetItemRectMin().y, hgt = ImGui::GetItemRectSize().y;
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        ImGui::SameLine(0, 24 * s);
        if (ImGui::GetCursorScreenPos().x + w <= right) {  // fits beside the status: right-aligned, centred on it
            ImGui::SetCursorScreenPos(ImVec2(right - w, top + (hgt - ImGui::GetFrameHeight()) * 0.5f));
        } else {
            ImGui::NewLine();
        }
    }
    ImGui::BeginGroup();
    if (st.scMode == 0) {
        if (ImGui::Button(tr("Start over"))) {
            scFound_.assign(box.size(), false);
            scStage_ = 0;
            scMsg_.clear();
        }
    } else {
        ToggleChip(tr("Wait for me"), &st.scWait, P.cyan,
                   tr("Each note you play waits until you pluck the right one (the app's calls still play through). Turn it off to play in time; Run then speeds up as you get it clean"));
        ImGui::SameLine(0, 14 * s);
        ImGui::BeginDisabled(scOn_);
        if (st.scMode == 1) {
            ImGui::RadioButton(tr("Up and down"), &st.drillPattern, 0);
            ImGui::SameLine();
            ImGui::RadioButton(tr("In threes"), &st.drillPattern, 1);
            ImGui::SameLine(0, 14 * s);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("Start at"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130 * s);
            ImGui::SliderInt("##scbpm", &st.drillBpm, 40, 160, tr("%d BPM"));
            ImGui::SameLine(0, 14 * s);
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("Rounds"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(100 * s);
            ImGui::SliderInt("##scr", &st.crRounds, 4, 16, "%d");
            ImGui::SameLine(0, 14 * s);
            ImGui::TextDisabled("%s", tr("Tempo"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120 * s);
            ImGui::SliderInt("##scrbpm", &st.crBpm, 40, 140, tr("%d BPM"));
            ImGui::SameLine(0, 14 * s);
        }
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!scOn_ && sys == ShapeSys::Full);
        if (ImGui::Button(scOn_ ? tr("Stop") : tr("Start"), ImVec2(110 * s, 0))) {
            if (scOn_) stopScaleSession();
            else startScaleSession(st.scMode);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tr(sys == ShapeSys::Full ? "Pick a shape or a range to practise it this way" : "Space"));
    }
    ImGui::EndGroup();

    // ---- the board: the same fretboard as everywhere else
    const int lastFret = 21;  // the whole neck, so any fret can be clicked
    ImGui::Dummy(ImVec2(0, 6 * s));
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float stripH = 64 * s, numH = 30 * s, shapeH = 40 * s;
    const float room = avail.y - stripH - numH - shapeH - 30 * s;
    // As tall as the room allows, but kept in a neck's proportions: at most about a quarter of its width (and the height
    // it always had); never negative, however small the window. Spare height goes evenly above and below it.
    const float boardH = std::max(40 * s, std::min({room * 0.9f, 6 * 84 * s * 0.72f, avail.x * 0.27f}));
    const float boardPad = std::max(0.f, (room - 10 * s - boardH) * 0.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int lo, hi;
    fretSpan(box, lo, hi);
    // Run with Tab chosen: the run as a page of tab in the board's place, to study before (or while) playing it
    if (st.scMode == 1 && st.tabView) {
        const std::vector<int> order = scaleDrillOrder((int)box.size(), st.drillPattern);
        const int per = 8, bars = ((int)order.size() + per - 1) / per;
        TabStripView v;
        v.totalBars = bars;
        v.cur = scOn_ && ev >= 0 && ev < (int)order.size() ? ev : -1;
        v.curBar = v.cur < 0 ? -1 : v.cur / per;
        std::vector<TabColumn> cols;
        for (int i = 0; i < (int)order.size(); ++i) {
            const BoxNote& n = box[order[i]];
            cols.push_back({i / per, (i % per + 0.5f) / per, {{n.string, n.fret, roleCol(n.midi)}}});
        }
        if (st.drillPattern == 1)  // in threes: a bracket over each group
            for (int g = 0; g * 3 + 2 < (int)order.size(); ++g) v.groups.push_back({g * 3, g * 3 + 2});
        const int bar = drawTabPage("##scpage", ImVec2(avail.x, std::max(120 * s, room + numH)), cols, v, tabPageScales_);
        if (bar >= 0 && scOn_ && tl && bar < (int)tl->barTimes.size()) practice_.seek(tl->barTimes[bar]);
    } else {
        const float sh = boardH / 6.f, y0 = p.y + boardPad + sh * 0.5f + 8 * s;
        Board board = makeBoard(p.x + 8 * s, p.x + avail.x - 12 * s, y0, y0 + 5 * sh, 1, lastFret);
        board.taper = 0.08f;
        ImGui::Dummy(ImVec2(avail.x, boardPad + boardH + numH + 16 * s));
        bool hot[32] = {};
        if (sys != ShapeSys::Full)
            for (int f = std::max(1, lo); f <= hi && f < 32; ++f) hot[f] = true;
        // The fret numbers are buttons: chips behind them (the board draws the numbers), the frets of the shape tinted and
        // the one it starts on outlined. Clicking one moves the shape there.
        int fretClicked = -1;
        {
            const float wy0 = board.by0 - board.sh * 0.14f, wy1 = board.by1 + board.sh * 0.25f, mid = 0.5f * (wy0 + wy1);
            const float ny = mid + (wy1 - mid) * board.spread(board.bx1) + 6 * s, nh = 22 * s;
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const bool canClick = ImGui::IsWindowHovered() && !scOn_;
            for (int f = 0; f <= lastFret; ++f) {
                const float cx = board.fretX(f), w = f == 0 ? 24 * s : std::min(42 * s, board.wireX(f) - board.wireX(f - 1) - 4 * s);
                const ImVec2 a(cx - w * 0.5f, ny), b(cx + w * 0.5f, ny + nh);
                const bool in = sys != ShapeSys::Full && f >= lo && f <= hi, start = in && f == lo;
                const bool over = canClick && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
                dl->AddRectFilled(a, b, over ? IM_COL32(64, 60, 52, 255) : in ? IM_COL32(58, 50, 34, 255) : IM_COL32(38, 41, 48, 255), 5 * s);
                if (start) dl->AddRect(a, b, P.accent, 5 * s, 0, 1.5f * s);
                if (f == 0) {
                    const ImVec2 ts = boldFont()->CalcTextSizeA(16 * s, FLT_MAX, 0, "0");
                    dl->AddText(boldFont(), 16 * s, ImVec2(cx - ts.x * 0.5f, ny + 2 * s), in ? P.yellow : P.textDim, "0");
                }
                if (over) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsMouseClicked(0)) fretClicked = f;
                }
            }
        }
        float dim[6] = {};
        drawBoard(dl, board, dim, hot, p.x + 8 * s);
        if (fretClicked >= 0) {
            if (sys == ShapeSys::Full || sys == ShapeSys::Range) {  // a range from there (the whole neck becomes a range)
                st.scSys = (int)ShapeSys::Range;
                st.scFrom = std::min(fretClicked, 22 - st.scWidth);
            } else {  // the shape that starts nearest that fret
                int best = st.drillBox, bd = 99;
                for (int b = 0; b < nBoxes; ++b) {
                    int blo, bhi;
                    fretSpan(boxNotes(tonic, type, shapeOf(st, b)), blo, bhi);
                    if (std::abs(blo - fretClicked) < bd) bd = std::abs(blo - fretClicked), best = b;
                }
                st.drillBox = best;
            }
        }
        const float R0 = std::max(3 * s, std::min(sh * 0.40f, 19 * s));
        auto Rf = [&](int f) { return f > 0 ? std::min(R0, 0.48f * (board.wireX(f) - board.wireX(f - 1))) : R0; };
        auto at = [&](int stg, int f) { return ImVec2(board.fretX(f), board.strY(stg, board.fretX(f))); };
        auto label = [&](ImVec2 c, float size, ImU32 col, const char* t) {
            const ImVec2 ts = boldFont()->CalcTextSizeA(size, FLT_MAX, 0, t);
            dl->AddText(boldFont(), size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, t);
        };
        // Fingers for the box, one finger per fret from where the hand sits
        std::vector<int> frets, fingers, pos;
        for (auto& n : box) frets.push_back(n.fret);
        fingerRun(frets, fingers, pos);

        // Which box notes are lit, and the path to draw (Run: the box in order; Call: this lick)
        auto boxIndex = [&](int stg, int f) {
            for (size_t i = 0; i < box.size(); ++i)
                if (box[i].string == stg && box[i].fret == f) return (int)i;
            return -1;
        };
        int nextIdx = -1;
        std::vector<int> lick;  // box indices of the lick being called or answered
        if (scOn_ && tl && ev >= 0) {
            const TimelineNote& n = tl->notes[tl->events[ev].firstNote];
            nextIdx = boxIndex(n.string, n.fret);
            if (scSession_ == 2) {
                const bool l = tl->events[ev].listen;
                int a = ev, b = ev;
                while (a > 0 && tl->events[a - 1].listen == l) --a;
                while (b + 1 < (int)tl->events.size() && tl->events[b + 1].listen == l) ++b;
                for (int i = a; i <= b; ++i) {
                    const TimelineNote& x = tl->notes[tl->events[i].firstNote];
                    lick.push_back(boxIndex(x.string, x.fret));
                }
            }
        }
        auto dashed = [&](ImVec2 a, ImVec2 b, ImU32 col) {
            const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
            for (float t = 0; t < len; t += 12 * s) {
                const float t1 = std::min(len, t + 7 * s);
                dl->AddLine(ImVec2(a.x + dx * t / len, a.y + dy * t / len), ImVec2(a.x + dx * t1 / len, a.y + dy * t1 / len), col, 2 * s);
            }
        };
        if (st.scMode == 1)
            for (size_t i = 1; i < box.size(); ++i)
                dashed(at(box[i - 1].string, box[i - 1].fret), at(box[i].string, box[i].fret), IM_COL32(255, 255, 255, 60));
        if (st.scMode == 2)
            for (size_t i = 1; i < lick.size(); ++i)
                if (lick[i - 1] >= 0 && lick[i] >= 0)
                    dashed(at(box[lick[i - 1]].string, box[lick[i - 1]].fret), at(box[lick[i]].string, box[lick[i]].fret),
                           listening ? withAlpha(P.cyan, 0.7f) : IM_COL32(255, 255, 255, 120));

        // The rest of the scale, faintly, so the shape sits in the whole neck (not while finding notes from memory)
        if (sys != ShapeSys::Full && !(st.scMode == 0 && scStage_ > 0)) {
            const unsigned mask = scaleMask(tonic, type);
            for (int stg = 0; stg < 6; ++stg)
                for (int f = 0; f <= lastFret; ++f) {
                    const int m = kOpen[stg] + f;
                    if (!(mask >> (m % 12) & 1u) || boxIndex(stg, f) >= 0) continue;
                    dl->AddCircleFilled(at(stg, f), Rf(f) * 0.32f, withAlpha(roleCol(m), 0.28f), 16);
                }
        }
        const double now = ImGui::GetTime();
        const HeardNote* lastHeard = heard_.empty() ? nullptr : &heard_.back();
        for (size_t i = 0; i < box.size(); ++i) {
            const BoxNote& n = box[i];
            const ImVec2 c = at(n.string, n.fret);
            const ImU32 col = roleCol(n.midi);
            const bool isRoot = n.midi % 12 == tonic;
            const bool inLick = std::find(lick.begin(), lick.end(), (int)i) != lick.end();
            const bool next = (int)i == nextIdx;
            float a = 0.55f;
            bool show = true;
            if (st.scMode == 0) {
                show = scFound_[i] || scStage_ == 0 || (scStage_ == 1 && isRoot);
                a = scFound_[i] ? 1.f : 0.75f;
            } else if (st.scMode == 1) {
                a = next ? 1.f : 0.7f;
            } else {
                a = inLick ? 1.f : 0.4f;
            }
            const float r = Rf(n.fret);
            if (next) dl->AddCircleFilled(c, r * 1.55f, withAlpha(listening ? P.cyan : col, 0.25f), 32);
            if (st.scMode == 0 && lastHeard && lastHeard->midi == n.midi && now - lastHeard->at < 0.8)
                dl->AddCircleFilled(c, r * 1.55f, withAlpha(P.green, 0.3f * (float)(1.0 - (now - lastHeard->at) / 0.8)), 32);
            if (!show) continue;
            if (n.fret == 0) dl->AddCircle(c, r * 0.85f, withAlpha(col, a), 32, 4 * s);
            else dl->AddCircleFilled(c, r, withAlpha(col, a), 32);
            if (next) dl->AddCircle(c, r, IM_COL32(255, 255, 255, 220), 32, 2 * s);
            if (st.scMode == 0 && scFound_[i]) dl->AddCircle(c, r + 4 * s, P.green, 32, 2.5f * s);
            char t[16];
            if (st.leadFingers && fingers[i] > 0) std::snprintf(t, sizeof t, "%d", fingers[i]);
            else std::snprintf(t, sizeof t, "%s", pitchClassLabel(n.midi));
            label(c, r * (t[1] ? 0.8f : 1.05f), n.fret == 0 ? withAlpha(col, a) : withAlpha(IM_COL32(18, 18, 20, 255), 0.4f + 0.6f * a), t);
            if (st.scNames && st.leadFingers && r > 9 * s)
                dl->AddText(boldFont(), 12 * s, ImVec2(c.x + r * 0.8f, c.y - r - 6 * s), IM_COL32(220, 220, 228, (int)(200 * a)), pitchClassLabel(n.midi));
        }
        // Explore: a note outside the scale, gently
        if (st.scMode == 0 && scWrongMidi_ >= 0 && now - scWrongAt_ < 1.5 && lastHeard && lastHeard->midi == scWrongMidi_) {
            const ImVec2 c = at(lastHeard->string, lastHeard->fret);
            dl->AddCircle(c, Rf(lastHeard->fret) * 0.9f, IM_COL32(200, 200, 210, 160), 28, 2 * s);
            char b[64];
            std::snprintf(b, sizeof b, tr("%s isn't in this scale"), pitchClassLabel(scWrongMidi_));
            dl->AddText(ImVec2(c.x + Rf(lastHeard->fret), c.y - Rf(lastHeard->fret) - ImGui::GetFontSize()), P.textDim, b);
        }

        ImGui::Dummy(ImVec2(0, boardPad));
    }  // the board

    // ---- the kind of shape, and which one (or, for a range, how wide)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", tr("Shape"));
        ImGui::SameLine();
        ImGui::BeginDisabled(scOn_);
        static const char* kSys[4] = {"Full", "CAGED", "3-NPS", "Range"};
        static const char* kTip[4] = {"Every note of the scale on the whole neck", "Five shapes, one for each open-chord form",
                                      "Three notes on every string, seven positions (seven-note scales only)",
                                      "Every scale note in a span of frets: click a fret number to start it there"};
        for (int k = 0; k < 4; ++k) {
            if (k) ImGui::SameLine(0, 4 * s);
            const bool on = st.scSys == k, can = shapeCount(type, (ShapeSys)k) > 0;
            ImGui::BeginDisabled(!can);
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(90, 62, 26, 255));
            if (ImGui::Button(tr(kSys[k]))) {
                if (k == (int)ShapeSys::Range && st.scSys != k && sys != ShapeSys::Full) st.scFrom = std::max(0, lo);  // start where the shape was
                st.scSys = k;
            }
            if (on) ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr(can ? kTip[k] : "Pentatonic and blues scales don't have three notes on every string"));
        }
        ImGui::SameLine(0, 20 * s);
        if (sys == ShapeSys::Caged || sys == ShapeSys::Nps) {
            for (int b = 0; b < nBoxes; ++b) {
                if (b) ImGui::SameLine(0, 4 * s);
                const bool on = b == st.drillBox;
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(90, 62, 26, 255));
                char n[16];
                std::snprintf(n, sizeof n, "%d##shp", b + 1);
                if (ImGui::Button(n, ImVec2(30 * s, 0))) st.drillBox = b;
                if (on) ImGui::PopStyleColor();
            }
        } else if (sys == ShapeSys::Range) {
            for (int w = 3; w <= 7; ++w) {
                if (w > 3) ImGui::SameLine(0, 4 * s);
                const bool on = w == st.scWidth;
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(90, 62, 26, 255));
                char n[32];
                std::snprintf(n, sizeof n, tr("%d frets"), w);
                if (ImGui::Button(n)) st.scWidth = w;
                if (on) ImGui::PopStyleColor();
            }
        } else {
            ImGui::TextDisabled("%s", tr("Click a fret number to practise a range from there"));
        }
        ImGui::EndDisabled();
    }

    // ---- one card per box: best Run tempo, when it was last practised
    {
        const float gap = 8 * s, cw = (ImGui::GetContentRegionAvail().x - gap * (nBoxes - 1)) / nBoxes;
        const long long nowT = (long long)std::time(nullptr);
        for (int b = 0; b < nBoxes; ++b) {
            if (b) ImGui::SameLine(0, gap);
            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            ImGui::PushID(b);
            if (ImGui::InvisibleButton("##card", ImVec2(cw, stripH))) st.drillBox = b;
            ImGui::PopID();
            const bool on = b == st.drillBox;
            dl->AddRectFilled(c0, ImVec2(c0.x + cw, c0.y + stripH), IM_COL32(31, 34, 40, 255), 8 * s);
            if (on) dl->AddRect(c0, ImVec2(c0.x + cw, c0.y + stripH), P.accent, 8 * s, 0, 1.5f * s);
            int blo, bhi;
            fretSpan(boxNotes(tonic, type, shapeOf(st, b)), blo, bhi);
            char t1[64], t2[96];
            if (sys == ShapeSys::Full) std::snprintf(t1, sizeof t1, "%s", tr("Whole neck"));
            else if (sys == ShapeSys::Range) std::snprintf(t1, sizeof t1, tr("Frets %d-%d"), blo, bhi);
            else std::snprintf(t1, sizeof t1, tr(sys == ShapeSys::Nps ? "Position %d \xc2\xb7 frets %d-%d" : "Shape %d \xc2\xb7 frets %d-%d"), b + 1, blo, bhi);
            const auto it = scProg_.find(scaleKey(b));
            int best = 0;
            if (it == scProg_.end() || it->second.second == 0) std::snprintf(t2, sizeof t2, "%s", tr("not practised yet"));
            else {
                best = it->second.first;
                const long long days = (nowT - it->second.second) / 86400;
                char ago[48];
                std::snprintf(ago, sizeof ago, tr("%d days ago"), (int)days);
                const std::string when = days <= 0 ? tr("today") : days == 1 ? tr("yesterday") : ago;
                if (best) std::snprintf(t2, sizeof t2, tr("best %d BPM \xc2\xb7 %s"), best, when.c_str());
                else std::snprintf(t2, sizeof t2, "%s", when.c_str());
            }
            dl->AddText(boldFont(), ImGui::GetFontSize(), ImVec2(c0.x + 10 * s, c0.y + 7 * s), P.text, t1);
            dl->AddText(ImVec2(c0.x + 10 * s, c0.y + 9 * s + ImGui::GetFontSize()), P.textDim, t2);
            const float bw = cw - 20 * s, by = c0.y + stripH - 12 * s;
            dl->AddRectFilled(ImVec2(c0.x + 10 * s, by), ImVec2(c0.x + 10 * s + bw, by + 5 * s), IM_COL32(48, 52, 60, 255), 3 * s);
            if (best) dl->AddRectFilled(ImVec2(c0.x + 10 * s, by), ImVec2(c0.x + 10 * s + bw * std::min(1.f, best / 120.f), by + 5 * s), P.accent, 3 * s);
        }
    }
    ImGui::EndChild();
}

}  // namespace gs
