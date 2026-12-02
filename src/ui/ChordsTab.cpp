// Chords tab (F8): a chord-change drill. Two chords side by side, the one to play now and the next one. Strum the
// chord; when every string is right it moves on, otherwise each string shows a tick or what was heard instead.
// Counts the clean changes in the last minute.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

#include "common/I18n.h"
#include "ui/App.h"
#include "ui/FretboardDraw.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

const int* openPitches(int tuning) {  // string 0 = high e; standard, half step down, drop D (as the Tuner page)
    static const int t[3][6] = {{64, 59, 55, 50, 45, 40}, {63, 58, 54, 49, 44, 39}, {64, 59, 55, 50, 45, 38}};
    return t[std::clamp(tuning, 0, 2)];
}

void shapeMidis(const ChordShape& c, int tuning, int out[6]) {
    const int* open = openPitches(tuning);
    for (int st = 0; st < 6; ++st) out[st] = c.fret[st] < 0 ? -1 : open[st] + c.fret[st];
}

// Strums whose loudest moment stays below this aren't picked out by the onset detector (tests/test_chordcheck, levels)
constexpr float kStrumHearDb = -50.f;

int clampChord(int i) { return std::clamp(i, 0, (int)chordLibrary().size() - 1); }

// One chord on a front-on board: dots with finger numbers, a barre, open rings and muted crosses.
// marks: draw the last strum's result per string at the right. Returns the board (for the marks' rows).
Board drawShape(ImDrawList* dl, const ChordShape& c, ImVec2 p, ImVec2 size, float alpha) {
    const float s = S();
    int maxF = 0, minF = 99;
    for (int st = 0; st < 6; ++st)
        if (c.fret[st] > 0) {
            maxF = std::max(maxF, c.fret[st]);
            minF = std::min(minF, c.fret[st]);
        }
    const int first = maxF <= 5 ? 1 : minF, last = first + 4;
    const Board b = makeBoard(p.x, p.x + size.x, p.y + size.y * 0.12f, p.y + size.y * 0.80f, first, last);
    float dim[6];
    for (int st = 0; st < 6; ++st) dim[st] = c.fret[st] < 0 ? 0.75f : 0.f;
    bool hot[32] = {};
    drawBoard(dl, b, dim, hot, p.x);
    const float R = std::min(b.sh * 0.42f, 22 * s);
    if (c.barre > 0) {
        int top = -1, bot = -1;  // strings the barre covers: from the highest string to the lowest one at that fret
        for (int st = 0; st < 6; ++st)
            if (c.fret[st] == c.barre) {
                if (top < 0) top = st;
                bot = st;
            }
        if (top >= 0) {
            const float x = b.fretX(c.barre);
            dl->AddRectFilled(ImVec2(x - R * 0.75f, b.strY(top) - R * 0.75f), ImVec2(x + R * 0.75f, b.strY(bot) + R * 0.75f),
                              withAlpha(IM_COL32(235, 235, 240, 255), 0.85f * alpha), R * 0.75f);
        }
    }
    for (int st = 0; st < 6; ++st) {
        const float y = b.strY(st);
        const int f = c.fret[st];
        if (f < 0) {
            const float x = b.fretX(0), r = R * 0.45f;
            const ImU32 col = withAlpha(P.textDim, alpha);
            dl->AddLine(ImVec2(x - r, y - r), ImVec2(x + r, y + r), col, 2.5f * s);
            dl->AddLine(ImVec2(x - r, y + r), ImVec2(x + r, y - r), col, 2.5f * s);
        } else if (f == 0) {
            dl->AddCircle(ImVec2(b.fretX(0), y), R * 0.6f, withAlpha(stringColor(st), alpha), 24, 2.5f * s);
        } else if (!(c.barre > 0 && f == c.barre && c.finger[st] == 1)) {
            const ImVec2 cp(b.fretX(f), y);
            dl->AddCircleFilled(ImVec2(cp.x + 1.5f * s, cp.y + 2 * s), R, IM_COL32(0, 0, 0, (int)(90 * alpha)), 28);
            dl->AddCircleFilled(cp, R, withAlpha(stringColor(st), alpha), 28);
            if (c.finger[st] > 0) {
                char fb[12];
                std::snprintf(fb, sizeof fb, "%d", c.finger[st]);
                const float fs = std::min(R * 1.3f, ImGui::GetFontSize() * 1.2f);
                ImGui::PushFont(boldFont(), fs);
                const ImVec2 ts = ImGui::CalcTextSize(fb);
                dl->AddText(ImVec2(cp.x - ts.x * 0.5f, cp.y - ts.y * 0.5f), IM_COL32(20, 20, 24, (int)(255 * alpha)), fb);
                ImGui::PopFont();
            }
        }
    }
    if (c.barre > 0) {  // the index finger's number on the barre
        int top = -1;
        for (int st = 0; st < 6 && top < 0; ++st)
            if (c.fret[st] == c.barre) top = st;
        if (top >= 0) {
            const float x = b.fretX(c.barre);
            ImGui::PushFont(boldFont(), std::min(R * 1.3f, ImGui::GetFontSize() * 1.2f));
            const ImVec2 ts = ImGui::CalcTextSize("1");
            dl->AddText(ImVec2(x - ts.x * 0.5f, b.strY(top) - ts.y * 0.5f), IM_COL32(20, 20, 24, (int)(255 * alpha)), "1");
            ImGui::PopFont();
        }
    }
    return b;
}

}  // namespace

const ChordShape& App::chordShape(int i) const {
    if (settings_.chordSong && !songChords_.empty()) return songChords_[std::clamp(i, 0, (int)songChords_.size() - 1)];
    return chordLibrary()[clampChord(i)];
}

// The loaded song's chords: every event with 3 or more notes is a shape (the same frets count once); the changes in
// song order, repeats of the same chord counted once
void App::chordsFromSong() {
    auto tl = practice_.timeline();
    if (tl.get() == songChordsFor_) return;
    songChordsFor_ = tl.get();
    songChords_.clear();
    songChordNames_.clear();
    songSeq_.clear();
    songPos_ = 0;
    songChordData_ = tl ? songChords(*tl) : SongChords{};
    for (size_t i = 0; i < songChordData_.chords.size(); ++i) {
        const SongChord& sc = songChordData_.chords[i];
        songChordNames_.push_back(sc.name.empty() ? std::string(tr("Chord")) + " " + std::to_string(i + 1) : sc.name);
        ChordShape c{songChordNames_.back().c_str(), {}, {}, 0};
        std::copy(sc.fret, sc.fret + 6, c.fret);
        songChords_.push_back(c);
    }
    songSeq_ = songChordData_.seq;
}

void App::chordsSetNow(int now, int next) {
    chordNow_ = now;
    chordNext_ = next;
    chordTuning_ = settings_.tuning;
    // From song: the song's own pitches (its tuning and capo), not the Tuner page's tuning
    if (settings_.chordSong && !songChords_.empty()) {
        const SongChord& sc = songChordData_.chords[std::clamp(chordNow_, 0, (int)songChordData_.chords.size() - 1)];
        std::copy(sc.midi, sc.midi + 6, chordNowMidi_);
        chordTarget_ = chordCheck_.setTarget(chordNowMidi_, songChordData_.open);
    } else {
        shapeMidis(chordShape(chordNow_), settings_.tuning, chordNowMidi_);
        chordTarget_ = chordCheck_.setTarget(chordNowMidi_, openPitches(settings_.tuning));
    }
    chordShownAt_ = -1e9;
}

void App::chordsKeys() {
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {  // reset the count
        chordChanges_.clear();
        chordTotal_ = chordStreak_ = 0;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && chordNow_ >= 0) {  // skip
        if (settings_.chordSong && !songSeq_.empty()) {
            songPos_ = (songPos_ + 1) % (int)songSeq_.size();
            chordsSetNow(songSeq_[songPos_], songSeq_[(songPos_ + 1) % songSeq_.size()]);
        } else {
            chordsSetNow(chordNext_, chordNow_);
        }
    }
}

void App::drawChordsTab() {
    const float s = S();
    const double now = ImGui::GetTime();
    const auto& lib = chordLibrary();
    const int nLib = (int)lib.size();
    settings_.chordA = clampChord(settings_.chordA);
    settings_.chordB = clampChord(settings_.chordB);
    chordCheck_.configure(analyzer_.sampleRate(), analyzer_.chromaWindow());
    chordCheck_.setTolerance(settings_.tolerance);
    static std::mt19937 rng{std::random_device{}()};
    auto pickRandom = [&](int avoid) {
        const int pool = settings_.chordBarre ? nLib : chordLibraryOpenCount();
        if (pool < 2) return 0;
        int r;
        do r = (int)(rng() % (unsigned)pool);
        while (r == avoid);
        return r;
    };
    chordsFromSong();
    const bool fromSong = settings_.chordSong && !songSeq_.empty();
    auto songStep = [&] {
        const int n = (int)songSeq_.size();
        chordsSetNow(songSeq_[songPos_ % n], songSeq_[(songPos_ + 1) % n]);
    };
    auto restart = [&] {
        if (fromSong) {
            songPos_ = 0;
            songStep();
        } else if (settings_.chordRandom) chordsSetNow(settings_.chordA, pickRandom(settings_.chordA));
        else chordsSetNow(settings_.chordA, settings_.chordB);
    };
    static const void* lastFor = nullptr;
    static bool lastFromSong = false;
    if (chordNow_ < 0 || chordTuning_ != settings_.tuning || fromSong != lastFromSong || (fromSong && lastFor != songChordsFor_)) restart();
    lastFromSong = fromSong;
    lastFor = songChordsFor_;

    // ---- the last strum
    const ChordVerdict v = chordCheck_.latest();
    if (v.id != chordSeen_) {
        chordSeen_ = v.id;
        if (v.tooQuiet) {
            chordQuietAt_ = now;  // heard, but too quiet to judge: say so, and it doesn't count against the player
        } else if (v.target == chordTarget_) {
            if (v.pass) {
                chordChanges_.push_back(now);
                ++chordTotal_;
                ++chordStreak_;
                chordPassed_ = chordShape(chordNow_).name;
                chordPassedAt_ = now;
                if (fromSong) {
                    songPos_ = (songPos_ + 1) % (int)songSeq_.size();
                    songStep();
                } else {
                    const int nextNext = settings_.chordRandom ? pickRandom(chordNext_) : chordNow_;
                    chordsSetNow(chordNext_, nextNext);
                }
            } else {
                chordShown_ = v;
                chordShownAt_ = now;
                chordStreak_ = 0;
            }
        }
    }
    while (!chordChanges_.empty() && chordChanges_.front() < now - 60.0) chordChanges_.pop_front();

    // ---- top row: the pair (or random), options; the count on the right
    auto combo = [&](const char* id, int* v) {
        ImGui::SetNextItemWidth(150 * s);
        bool changed = false;
        if (ImGui::BeginCombo(id, lib[*v].name)) {
            for (int i = 0; i < nLib; ++i) {
                if (i == chordLibraryOpenCount()) ImGui::SeparatorText(tr("Barre chords"));
                if (ImGui::Selectable(lib[i].name, i == *v)) {
                    *v = i;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    };
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    bool changed = false;
    const bool songHas = !songSeq_.empty();
    if (fromSong) {
        const auto tl = practice_.timeline();
        const std::string title = tl && tl->song && !tl->song->title.empty() ? loc(tl->song->title) : std::string(tr("this song"));
        char b[256];
        if (songChordData_.capo > 0) {  // the shapes are drawn relative to the capo, as the tab writes them
            char capo[48];
            std::snprintf(capo, sizeof capo, tr("capo %d"), songChordData_.capo);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(P.yellow), "%s", capo);
            ImGui::SameLine();
        }
        std::snprintf(b, sizeof b, tr("The chords of \"%s\": %d shapes, change %d of %d"),
                      title.c_str(), (int)songChords_.size(),
                      songPos_ + 1, (int)songSeq_.size());
        ImGui::TextUnformatted(b);
    } else {
        ImGui::TextDisabled("%s", tr("Practise changing between"));
        ImGui::SameLine();
        changed |= combo("##chordA", &settings_.chordA);
        ImGui::SameLine();
        ImGui::BeginDisabled(settings_.chordRandom);
        ImGui::TextUnformatted("\xe2\x87\x84");  // ⇄
        ImGui::SameLine();
        changed |= combo("##chordB", &settings_.chordB);
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0, 18 * s);
    ImGui::BeginDisabled(!songHas);
    if (ToggleChip(tr("From song"), &settings_.chordSong, P.green,
                   songHas ? tr("Practise the chords of the loaded song, in the order they change")
                           : tr("Load a song with chords on the Practice page first"))) {
        if (settings_.chordSong) settings_.chordRandom = false;
        changed = true;
    }
    ImGui::EndDisabled();
    if (!fromSong) {
        ImGui::SameLine();
        if (ToggleChip(tr("Random"), &settings_.chordRandom, P.accent,
                       tr("After each chord, pick the next one at random instead of switching between the two"))) {
            if (settings_.chordRandom) settings_.chordSong = false;
            changed = true;
        }
        if (settings_.chordRandom) {
            ImGui::SameLine();
            changed |= ToggleChip(tr("Barre chords"), &settings_.chordBarre, P.cyan, tr("Include barre chords in the random pick"));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Reset"))) {
        chordChanges_.clear();
        chordTotal_ = chordStreak_ = 0;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Start counting again (R)"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Skip"))) {
        if (fromSong) {
            songPos_ = (songPos_ + 1) % (int)songSeq_.size();
            songStep();
        } else {
            chordsSetNow(chordNext_, chordNow_);
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Move on to the next chord without playing this one (Space)"));
    ImGui::EndGroup();
    if (changed) restart();

    // the count, top right
    {
        char num[16], sub[96];
        std::snprintf(num, sizeof num, "%d", (int)chordChanges_.size());
        std::snprintf(sub, sizeof sub, tr("changes in the last minute  \xc2\xb7  %d in all"), chordTotal_);
        ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 2.2f);
        const float nw = ImGui::CalcTextSize(num).x;
        ImGui::PopFont();
        const float sw = TextWidth(sub);
        const ImVec2 wp = ImGui::GetWindowPos();
        const float right = wp.x + ImGui::GetWindowContentRegionMax().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float y = wp.y + ImGui::GetStyle().WindowPadding.y;
        ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 2.2f);
        dl->AddText(ImVec2(right - std::max(nw, sw) * 0.5f - nw * 0.5f, y + 30 * s), P.text, num);
        ImGui::PopFont();
        dl->AddText(ImVec2(right - sw, y + 30 * s + ImGui::GetStyle().FontSizeBase * 2.4f), P.textDim, sub);
    }

    // ---- the two chords
    ImGui::Dummy(ImVec2(0, 70 * s));
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float gap = 40 * s, marksW = 190 * s;
    const float nowW = std::min((avail.x - gap - marksW) * 0.6f, 760 * s);
    const float nextW = std::min(avail.x - gap - marksW - nowW, nowW * 0.62f);
    const float boardH = std::min(avail.y - 110 * s, nowW * 0.62f);
    const float x0 = p.x + std::max(0.f, (avail.x - (nowW + marksW + gap + nextW)) * 0.5f);
    const float titleH = 60 * s;

    auto title = [&](float x, const char* label, const char* name, bool main) {
        dl->AddText(ImVec2(x, p.y), P.textDim, label);
        ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * (main ? 2.4f : 1.7f));
        dl->AddText(ImVec2(x, p.y + 18 * s), main ? P.text : withAlpha(P.text, 0.6f), name);
        ImGui::PopFont();
    };
    const ChordShape& cn = chordShape(chordNow_);
    const ChordShape& cx = chordShape(chordNext_);
    title(x0, tr("NOW"), cn.name, true);
    const Board b = drawShape(dl, cn, ImVec2(x0, p.y + titleH), ImVec2(nowW, boardH), 1.f);
    const float nx = x0 + nowW + marksW + gap;
    title(nx, tr("NEXT"), cx.name, false);
    dl->AddText(ImVec2(nx - gap * 0.5f - 8 * s - marksW * 0.0f, p.y + titleH + boardH * 0.42f), P.textDim, "\xe2\x86\x92");  // →
    drawShape(dl, cx, ImVec2(nx, p.y + titleH + boardH * 0.12f), ImVec2(nextW, boardH * 0.76f), 0.55f);

    // ---- each string's result for the last strum of this chord
    const bool fresh = chordShownAt_ > now - 6.0 && chordShown_.target == chordTarget_;
    const float mx = x0 + nowW + 14 * s;
    for (int st = 0; st < 6; ++st) {
        const float y = b.strY(st) - ImGui::GetFontSize() * 0.5f;
        if (cn.fret[st] < 0) {
            if (fresh && chordShown_.str[st] == StringCheck::Rings)
                dl->AddText(ImVec2(mx, y), P.red, tr("\xe2\x9c\x97 rings: mute it"));
            else
                dl->AddText(ImVec2(mx, y), withAlpha(P.textDim, 0.6f), tr("not played"));
            continue;
        }
        if (!fresh) continue;
        char t[64];
        if (chordShown_.str[st] == StringCheck::Ok) {
            std::snprintf(t, sizeof t, "\xe2\x9c\x93 %s", pitchClassName(chordNowMidi_[st]));
            dl->AddText(ImVec2(mx, y), P.green, t);
        } else if (chordShown_.str[st] == StringCheck::Wrong) {
            const int want = chordNowMidi_[st];
            if (chordShown_.heard[st] >= 0 && chordShown_.heard[st] != want)
                std::snprintf(t, sizeof t, tr("\xe2\x9c\x97 heard %s, want %s"), pitchClassName(chordShown_.heard[st]), pitchClassName(want));
            else
                std::snprintf(t, sizeof t, tr("\xe2\x9c\x97 %s too quiet"), pitchClassName(want));
            dl->AddText(ImVec2(mx, y), P.red, t);
        }
    }

    // ---- the line under it
    const float ly = p.y + titleH + boardH + 30 * s;
    char line[160];
    ImU32 lc = P.textDim;
    if (chordPassedAt_ > now - 1.2) {
        std::snprintf(line, sizeof line, tr("\xe2\x9c\x93 %s  \xc2\xb7  now %s"), chordPassed_.c_str(), cn.name);
        lc = P.green;
    } else if (chordQuietAt_ > now - 3.0 && chordQuietAt_ > chordShownAt_) {
        std::snprintf(line, sizeof line, "%s", tr("Too quiet to judge: strum a little harder, or turn up the input gain"));
        lc = P.yellow;
    } else if (!fresh && analyzer_.levelDb() > analyzer_.noiseDb() + 6.f && analyzer_.levelDb() < kStrumHearDb &&
               analyzer_.levelDb() > -80.f) {
        // Sound is coming in, but below the level where strums can be told apart (measured in test_chordcheck)
        std::snprintf(line, sizeof line, "%s", tr("The guitar is very quiet: turn up the input gain so strums can be heard"));
        lc = P.yellow;
    } else if (fresh) {
        bool anyString = false;
        for (int st = 0; st < 6; ++st) anyString |= chordShown_.str[st] == StringCheck::Wrong || chordShown_.str[st] == StringCheck::Rings;
        if (!anyString && chordShown_.extra >= 0)  // every string right, but another note sounded too
            std::snprintf(line, sizeof line, tr("Not quite: a %s rang that isn't in the chord, strum again"), pitchClassName(chordShown_.extra));
        else
            std::snprintf(line, sizeof line, "%s", tr("Not quite: check the strings marked in red and strum again"));
        lc = P.yellow;
    } else {
        std::snprintf(line, sizeof line, tr("Strum %s"), cn.name);
    }
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    dl->AddText(ImVec2(x0, ly), lc, line);
    ImGui::PopFont();
    if (chordStreak_ >= 3) {
        char st[48];
        std::snprintf(st, sizeof st, tr("%d clean changes in a row"), chordStreak_);
        dl->AddText(ImVec2(x0, ly + 32 * s), P.textDim, st);
    }
    ImGui::Dummy(ImVec2(avail.x, titleH + boardH + 80 * s));
}

}  // namespace gs
