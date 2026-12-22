// Effects rack (pedalboard): one card per effect; drag the title to reorder, knobs for parameters, power button bypasses.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "common/I18n.h"
#include "fx/Preset.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {
constexpr int kCols = 3;
float knobRadius() { return 22.f * S(); }
float knobCellH() { return knobRadius() * 2.f + ImGui::GetFontSize() * 2.f + 12.f * S(); }
float choiceRowH() { return ImGui::GetFrameHeight() + ImGui::GetFontSize() + 12.f * S(); }
}  // namespace

// The text under a file-loading effect's button: what's loaded, then any warnings
std::string App::fxFileText(int idx) const {
    const auto& chain = engine_.chain();
    const Effect& fx = *chain[idx]->fx;
    std::string t = fx.fileLabel();
    if (t.empty()) t = fx.fileKind() == Effect::FileKind::Capture ? tr("No capture loaded: the guitar passes through")
                                                                  : tr("Using the built-in cabinet model");
    const std::string w = fx.fileWarning();
    if (!w.empty()) t += "\n" + w;
    if (fx.includesCabinet() && !fx.bypassed.load())
        for (size_t j = (size_t)idx + 1; j < chain.size(); ++j)
            if (std::strcmp(chain[j]->fx->typeId(), "cabinet") == 0 && !chain[j]->fx->bypassed.load()) {
                t += "\n";
                t += tr("This capture already includes a speaker cabinet: you may want to turn the Cabinet off.");
                break;
            }
    return t;
}

float App::fxCardHeight(int idx, float cardW) const {
    const Effect& fx = *engine_.chain()[idx]->fx;
    const float s = S();
    float h = 46.f * s;  // title bar
    int cells = 0;
    for (int i = 0; i < fx.numParams(); ++i) {
        if (fx.paramInfo(i).scale == ParamScale::Choice) h += choiceRowH();
        else ++cells;
    }
    h += ((cells + kCols - 1) / kCols) * knobCellH();
    h += fx.numMeters() * (ImGui::GetFontSize() + 8.f * s);
    if (fx.acceptsFile())
        h += ImGui::GetFrameHeight() + 10.f * s +
             ImGui::CalcTextSize(fxFileText(idx).c_str(), nullptr, false, cardW - 18.f * s).y;
    return h + 12.f * s;
}

void App::drawFxCard(int idx, float cardW, float cardH) {
    const float s = S();
    FxSlot& slot = *engine_.chain()[idx];
    Effect& fx = *slot.fx;
    const ImU32 col = categoryColor(fx.category());
    const bool on = !fx.bypassed.load();
    ImGui::PushID((int)slot.id);
    // The card itself (with its shadow) is drawn behind the child window, which stays transparent
    {
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        DrawCard(ImGui::GetWindowDrawList(), cp, ImVec2(cp.x + cardW, cp.y + cardH), 14.f * s);
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.f * s);
    ImGui::BeginChild("card", ImVec2(cardW, cardH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetWindowPos();
    // Title bar
    // Title bar: the effect's colour only as a soft tint fading down the card, a glowing power ring and the knob arcs
    const float th = 40.f * s;
    const float tint = Ease(ImGui::GetID("tint"), on ? 0.2f : 0.06f);
    dl->AddRectFilled(p, ImVec2(p.x + cardW, p.y + th * 0.6f), withAlpha(col, tint), 14.f * s, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilledMultiColor(ImVec2(p.x, p.y + th * 0.6f), ImVec2(p.x + cardW, p.y + th * 1.4f), withAlpha(col, tint), withAlpha(col, tint),
                                withAlpha(col, 0.f), withAlpha(col, 0.f));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 8 * s, p.y + 7 * s));
    {
        const ImVec2 bp = ImGui::GetCursorScreenPos();
        const float glow = Ease(ImGui::GetID("glow"), on ? 1.f : 0.f);
        const ImVec2 bc(bp.x + 13 * s, bp.y + 13 * s);
        if (glow > 0.01f) dl->AddCircleFilled(bc, 14 * s, withAlpha(col, 0.22f * glow), 24);
        dl->AddCircle(bc, 11.5f * s, on ? col : IM_COL32(80, 85, 95, 255), 24, 2.f * s);
    }
    if (PowerButton("pwr", on, 26.f * s, col)) fx.bypassed = on;
    ImGui::SameLine(0, 4 * s);
    // Title (drag to reorder)
    const float titleW = cardW - 74 * s;
    const ImVec2 tp = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("title", ImVec2(titleW, 26 * s));
    // Dragging the title picks the card up; drawRack shows where it will land and moves it on release
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5 * s)) dragFx_ = idx;
    if (ImGui::IsItemHovered() || dragFx_ == idx) ImGui::SetMouseCursor(dragFx_ == idx ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
    if (ImGui::IsItemHovered() && dragFx_ < 0 && !ImGui::IsMouseDragging(0)) {
        for (auto& t : effectTypes())
            if (t.typeId == fx.typeId()) ImGui::SetTooltip(tr("%s\n(drag the title to change the order)"), tr(t.description.c_str()));
    }
    ImGui::PushFont(boldFont(), 0.f);
    dl->PushClipRect(tp, ImVec2(tp.x + titleW, tp.y + 26 * s), true);
    dl->AddText(ImVec2(tp.x + 4 * s, tp.y + 3 * s), on ? P.text : P.textDim, tr(fx.displayName()));
    dl->PopClipRect();
    ImGui::PopFont();
    ImGui::SameLine(0, 2 * s);
    ImGui::SetCursorScreenPos(ImVec2(p.x + cardW - 36 * s, p.y + 7 * s));
    if (IconButton("menu", IconMenu, ImVec2(28 * s, 26 * s))) ImGui::OpenPopup("fxmenu");
    bool removed = false;
    if (ImGui::BeginPopup("fxmenu")) {
        if (ImGui::MenuItem(tr("Reset to defaults"))) fx.resetParamsToDefault();
        if (ImGui::MenuItem(on ? tr("Bypass (turn off)") : tr("Turn on"))) fx.bypassed = on;
        if (ImGui::MenuItem(tr("Move left"), nullptr, false, idx > 0)) engine_.moveEffect(idx, idx - 1);
        if (ImGui::MenuItem(tr("Move right"), nullptr, false, idx + 1 < (int)engine_.chain().size())) engine_.moveEffect(idx, idx + 1);
        if (ImGui::MenuItem(tr("Insert an effect after this..."))) {
            addFxInsertAt_ = idx + 1;
            addFxOpen_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Delete"))) removed = true;
        ImGui::EndPopup();
    }

    // Parameters
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + th + 6 * s));
    const float innerW = cardW - 16 * s;
    const float cellW = innerW / kCols;
    const float r = knobRadius();
    // Choice parameters first (full rows)
    for (int i = 0; i < fx.numParams(); ++i) {
        if (fx.paramInfo(i).scale != ParamScale::Choice) continue;
        ImGui::SetCursorScreenPos(ImVec2(p.x + 10 * s, ImGui::GetCursorScreenPos().y));
        if (ParamControl(fx, i, r, col, innerW - 4 * s)) curPreset_.clear();
        ImGui::Dummy(ImVec2(0, 2 * s));
    }
    int cell = 0;
    float rowY = ImGui::GetCursorScreenPos().y;
    for (int i = 0; i < fx.numParams(); ++i) {
        if (fx.paramInfo(i).scale == ParamScale::Choice) continue;
        const int c = cell % kCols;
        if (c == 0 && cell > 0) rowY += knobCellH();
        const float kw = std::max(r * 2.f + 14.f * s, TextWidth(tr(fx.paramInfo(i).name.c_str())) + 4.f);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 8 * s + c * cellW + (cellW - kw) * 0.5f, rowY));
        if (ParamControl(fx, i, r, on ? col : P.textDim, cellW)) curPreset_.clear();
        ++cell;
    }
    float y = rowY + (cell > 0 ? knobCellH() : 0.f);
    // Meters
    for (int m = 0; m < fx.numMeters(); ++m) {
        const char* nm = fx.meterName(m);
        float v = fx.meterValue(m);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 10 * s, y));
        ImGui::TextDisabled("%s", tr(nm));
        const float labelW = std::max(84 * s, TextWidth(tr(nm)) + 10 * s);
        float bw = std::max(30 * s, innerW - 16 * s - labelW);
        ImVec2 bp(p.x + 10 * s + labelW, y + 5 * s);
        dl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + 8 * s), IM_COL32(20, 22, 26, 255), 3 * s);
        // dB-valued meters (e.g. compressor gain reduction, positive) have "dB" in their name; others are 0..1
        bool isDb = std::strstr(nm, "dB") != nullptr;
        float t = isDb ? std::clamp(v / 24.f, 0.f, 1.f) : std::clamp(v, 0.f, 1.f);
        dl->AddRectFilled(bp, ImVec2(bp.x + bw * t, bp.y + 8 * s), isDb ? P.yellow : P.green, 3 * s);
        y += ImGui::GetFontSize() + 8 * s;
    }
    // File (cabinet IR or NAM capture)
    if (fx.acceptsFile()) {
        const bool capture = fx.fileKind() == Effect::FileKind::Capture;
        ImGui::SetCursorScreenPos(ImVec2(p.x + 10 * s, y + 2 * s));
        if (ImGui::Button(capture ? tr("Load capture...") : tr("Load IR file..."), ImVec2(innerW - 4 * s, 0))) {
            irTargetSlot_ = (int)slot.id;
            if (capture) fileDlg_.open(FileDialog::IR, tr("Choose a NAM capture (.nam)"), "*.nam *.NAM", homeDir());
            else fileDlg_.open(FileDialog::IR, tr("Choose a cabinet impulse response (WAV)"), "*.wav *.WAV", homeDir());
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", capture ? tr("Load a .nam capture of a pedal or amp, e.g. downloaded from TONE3000, or drop it onto the window")
                                            : tr("Use any free guitar cabinet IR from the internet (WAV file), or just drop a WAV onto the window"));
        const std::string lab = fxFileText(idx), w = fx.fileWarning();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 10 * s, ImGui::GetCursorScreenPos().y));
        ImGui::PushTextWrapPos(p.x + cardW - 8 * s);
        const size_t nl = lab.find('\n');
        if (capture && !fx.fileLabel().empty()) {  // the capture's name stands out, the details below it are dimmer
            ImGui::TextUnformatted(lab.substr(0, nl).c_str());
            if (nl != std::string::npos) ImGui::TextDisabled("%s", lab.substr(nl + 1).c_str());
        } else {
            ImGui::TextDisabled("%s", lab.c_str());
        }
        ImGui::PopTextWrapPos();
    }
    // A bypassed effect fades back (gently, so it is still readable)
    const float fade = Ease(ImGui::GetID("fade"), on ? 0.f : 1.f);
    if (dragFx_ == idx)  // the card being dragged stays in place as a faint outline of where it came from
        dl->AddRectFilled(p, ImVec2(p.x + cardW, p.y + cardH), IM_COL32(20, 22, 27, 170), 14.f * s);
    if (fade > 0.01f) dl->AddRectFilled(ImVec2(p.x, p.y + th), ImVec2(p.x + cardW, p.y + cardH), IM_COL32(20, 22, 27, (int)(120 * fade)), 14.f * s,
                                        ImDrawFlags_RoundCornersBottom);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopID();
    if (removed) {
        engine_.removeEffect(idx);
        curPreset_.clear();
    }
}

void App::drawAddFxPopup() {
    static char search[64] = "";
    static int catFilter = -1;  // -1 = all
    if (addFxOpen_) {
        ImGui::OpenPopup("##addfx");
        addFxOpen_ = false;
        search[0] = 0;
        catFilter = -1;
    }
    const float s = S();
    const ImVec2 vp = ImGui::GetMainViewport()->WorkSize;
    const float W = std::min(780 * s, vp.x - 40 * s);
    ImGui::SetNextWindowSize(ImVec2(W, 0));
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkPos.x + vp.x * 0.5f, ImGui::GetMainViewport()->WorkPos.y + vp.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(W, vp.y - 60 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * s, 18 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 16 * s);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(IM_COL32(28, 31, 38, 252)));
    if (ImGui::BeginPopup("##addfx")) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // Heading, with where the effect will go, and a search box on the right
        const auto& chain = engine_.chain();
        std::string where;
        if (addFxInsertAt_ > 0 && addFxInsertAt_ <= (int)chain.size())
            where = std::string(tr("Goes after ")) + tr(chain[addFxInsertAt_ - 1]->fx->displayName());
        else
            where = tr("Goes at the end of the chain");
        const ImVec2 top = ImGui::GetCursorPos();
        CardHeading(tr("Add effect"), IconPlus, where.c_str());
        const ImVec2 after = ImGui::GetCursorPos();
        // The search box sits at the top right, beside the heading
        const float sw = 240 * s;
        ImGui::SetCursorPos(ImVec2(ImGui::GetContentRegionMax().x - sw, top.y + 4 * s));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(sw);
        ImGui::InputTextWithHint("##fxsearch", tr("Search effects"), search, sizeof search);
        ImGui::SetCursorPos(after);
        ImGui::Dummy(ImVec2(0, 2 * s));

        // Category chips, in the usual order of a signal chain (left to right = guitar to speaker)
        std::vector<FxCategory> cats;
        for (const auto& t : effectTypes())
            if (std::find(cats.begin(), cats.end(), t.category) == cats.end()) cats.push_back(t.category);
        SectionLabel(tr("Usual order, guitar to speaker"));
        {
            const float avail = ImGui::GetContentRegionAvail().x;
            float x = 0;
            auto chip = [&](const char* label, ImU32 c, int id) {
                const float w = TextWidth(label) + 26 * s, h = 26 * s;
                if (x > 0 && x + w > avail) x = 0;
                else if (x > 0) ImGui::SameLine(0, 6 * s);
                ImGui::PushID(id + 100);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("chip", ImVec2(w, h))) catFilter = catFilter == id ? -1 : id;
                const bool sel = catFilter == id, hov = ImGui::IsItemHovered();
                const float e = Ease(ImGui::GetID("e"), sel ? 1.f : hov ? 0.5f : 0.f);
                dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), withAlpha(c, 0.10f + 0.22f * e), h * 0.5f);
                if (sel) dl->AddRect(p, ImVec2(p.x + w, p.y + h), c, h * 0.5f, 0, 1.5f * s);
                dl->AddCircleFilled(ImVec2(p.x + 11 * s, p.y + h * 0.5f), 3.5f * s, c, 12);
                dl->AddText(ImVec2(p.x + 19 * s, p.y + (h - ImGui::GetFontSize()) * 0.5f), sel ? P.text : lerpColor(P.textDim, P.text, e), label);
                ImGui::PopID();
                x += w + 6 * s;
            };
            chip(tr("All"), P.accent, -1);
            for (FxCategory c : cats) chip(tr(categoryName(c)), categoryColor(c), (int)c);
        }
        ImGui::Dummy(ImVec2(0, 6 * s));

        // The effects as tiles, three across
        auto lower = [](std::string t) {
            for (char& ch : t) ch = (char)std::tolower((unsigned char)ch);
            return t;
        };
        const std::string q = lower(search);
        std::vector<const EffectTypeInfo*> shown;
        for (const auto& t : effectTypes()) {
            if (catFilter >= 0 && (int)t.category != catFilter) continue;
            if (!q.empty()) {
                const std::string hay = lower(std::string(tr(t.displayName.c_str())) + " " + t.displayName + " " + tr(t.description.c_str()) + " " +
                                              tr(categoryName(t.category)));
                if (hay.find(q) == std::string::npos) continue;
            }
            shown.push_back(&t);
        }
        const int cols = ImGui::GetContentRegionAvail().x > 560 * s ? 3 : 2;
        // Tiles leave room for the scrollbar, and are tall enough for three whole lines of description
        const float descFont = ImGui::GetStyle().FontSizeBase * 0.85f;
        const float descLines = 3 * std::ceil(ImGui::GetFontSize() * 0.85f) * 1.0f;
        const float gap = 10 * s, tw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize - 4 * s - gap * (cols - 1)) / cols;
        const float th = 44 * s + descLines + 10 * s;
        ImGui::BeginChild("##tiles", ImVec2(0, std::min(5.f, std::ceil(shown.size() / (float)cols)) * (th + gap) + 2 * s),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImDrawList* tdl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
        const EffectTypeInfo* pick = (enter && shown.size() == 1) ? shown[0] : nullptr;
        for (size_t i = 0; i < shown.size(); ++i) {
            const EffectTypeInfo& t = *shown[i];
            const ImU32 c = categoryColor(t.category);
            const ImVec2 p(o.x + (i % cols) * (tw + gap), o.y + (i / cols) * (th + gap));
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(t.typeId.c_str());
            if (ImGui::InvisibleButton("tile", ImVec2(tw, th))) pick = &t;
            const bool hov = ImGui::IsItemHovered();
            const float e = Ease(ImGui::GetID("h"), hov ? 1.f : 0.f);
            const float lift = e * 1.5f * s;
            const ImVec2 a(p.x, p.y - lift), b(p.x + tw, p.y + th - lift);
            tdl->AddRectFilled(ImVec2(a.x, a.y + 2 * s), ImVec2(b.x, b.y + 3 * s), IM_COL32(0, 0, 0, (int)(50 + 40 * e)), 12 * s);
            tdl->AddRectFilled(a, b, lerpColor(IM_COL32(37, 41, 49, 255), lerpColor(IM_COL32(37, 41, 49, 255), c, 0.16f), e), 12 * s);
            tdl->AddRect(a, b, withAlpha(c, 0.15f + 0.55f * e), 12 * s, 0, 1.f * s);
            // A ring in the effect's colour, like the power ring on its card
            const ImVec2 rc(a.x + 22 * s, a.y + 24 * s);
            tdl->AddCircleFilled(rc, 12 * s, withAlpha(c, 0.18f + 0.2f * e), 24);
            tdl->AddCircle(rc, 9 * s, c, 24, 2.f * s);
            ImGui::PushFont(boldFont(), 0.f);
            tdl->AddText(ImVec2(a.x + 42 * s, a.y + 14 * s), P.text, tr(t.displayName.c_str()));
            ImGui::PopFont();
            // How many of these are already in the chain
            int have = 0;
            for (auto& sl : chain) have += t.typeId == sl->fx->typeId();
            if (have > 0) {
                char hb[32];
                std::snprintf(hb, sizeof hb, have > 1 ? tr("In chain ×%d") : tr("In chain"), have);
                ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.75f);
                const float hw = TextWidth(hb) + 12 * s;
                tdl->AddRectFilled(ImVec2(b.x - hw - 8 * s, a.y + 12 * s), ImVec2(b.x - 8 * s, a.y + 30 * s), IM_COL32(255, 255, 255, 16), 9 * s);
                tdl->AddText(ImVec2(b.x - hw - 2 * s, a.y + 14 * s), P.textDim, hb);
                ImGui::PopFont();
            }
            // The description, wrapped to two lines
            ImGui::PushFont(nullptr, descFont);
            tdl->PushClipRect(ImVec2(a.x + 12 * s, a.y + 40 * s), ImVec2(b.x - 10 * s, a.y + 44 * s + 3 * ImGui::GetFontSize() + 1), true);
            tdl->AddText(nullptr, 0.f, ImVec2(a.x + 14 * s, a.y + 44 * s), lerpColor(P.textDim, P.text, e * 0.4f), tr(t.description.c_str()), nullptr,
                         tw - 26 * s);
            tdl->PopClipRect();
            ImGui::PopFont();
            if (hov) ImGui::SetTooltip("%s", tr(t.description.c_str()));
            ImGui::PopID();
        }
        if (shown.empty()) {
            ImGui::SetCursorScreenPos(o);
            ImGui::TextDisabled("%s", tr("No effect matches. Try another word, or pick All."));
        } else {
            ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + ((shown.size() + cols - 1) / cols) * (th + gap) - gap));
            ImGui::Dummy(ImVec2(1, 1));
        }
        ImGui::EndChild();
        if (pick) {
            if (!engine_.addEffect(pick->typeId, addFxInsertAt_)) toast(tr("Too many effects (24 at most)"), true);
            curPreset_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::Dummy(ImVec2(0, 2 * s));
        ImGui::TextDisabled("%s", tr("Click a tile to add it. Type to search; Enter adds the only match; Esc closes."));
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void App::drawRack() {
    const float s = S();
    // ---- Toolbar: presets, on a card ----
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 6 * s);
    ImGui::PushItemWidth(-1);
    BeginCard();
    ImGui::Dummy(ImVec2(0, 4 * s));
    ImGui::Indent(12 * s);
    {
        ImDrawList* tdl = ImGui::GetWindowDrawList();
        const ImVec2 ip = ImGui::GetCursorScreenPos();
        const float d = ImGui::GetFrameHeight();
        tdl->AddRectFilled(ip, ImVec2(ip.x + d, ip.y + d), withAlpha(P.accent, 0.12f), 8 * s);
        DrawIcon(tdl, IconSliders, ImVec2(ip.x + d * 0.5f, ip.y + d * 0.5f), d * 0.6f, P.accent);
        ImGui::Dummy(ImVec2(d, d));
        ImGui::SameLine(0, 10 * s);
        ImGui::AlignTextToFramePadding();
        ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 1.1f);
        ImGui::TextUnformatted(tr("Effect chain"));
        ImGui::PopFont();
    }
    ImGui::SameLine(0, 18 * s);
    ImGui::SetNextItemWidth(260 * s);
    if (ImGui::BeginCombo("##preset", curPreset_.empty() ? tr("(custom / not saved)") : tr(curPreset_.c_str()), ImGuiComboFlags_HeightLarge)) {
        bool sepDone = false;
        for (size_t i = 0; i < presets_.size(); ++i) {
            if (!presets_[i].builtin && !sepDone) {
                ImGui::SeparatorText(tr("My presets"));
                sepDone = true;
            }
            ImGui::PushID((int)i);
            if (ImGui::Selectable(tr(presets_[i].data.name.c_str()), presets_[i].data.name == curPreset_)) {
                std::string warn;
                engine_.loadPreset(presets_[i].data, &warn);
                curPreset_ = presets_[i].data.name;
                if (!warn.empty()) toast(warn, true);
            }
            if (ImGui::IsItemHovered() && !presets_[i].data.description.empty())
                ImGui::SetTooltip("%s", tr(presets_[i].data.description.c_str()));
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Save preset..."))) {
        std::snprintf(presetName_, sizeof presetName_, "%s", curPreset_.empty() ? tr("My tone") : curPreset_.c_str());
        ImGui::OpenPopup("##savepreset");
    }
    ImGui::SameLine();
    bool isUser = false;
    std::string userPath;
    for (auto& p : presets_)
        if (!p.builtin && p.data.name == curPreset_) {
            isUser = true;
            userPath = p.path;
        }
    // Delete and Clear are quiet (text-only) buttons; Add effect is the one amber button
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(P.textDim));
    ImGui::BeginDisabled(!isUser);
    if (ImGui::Button(tr("Delete preset"))) {
        std::remove(userPath.c_str());
        scanPresets();
        toast(std::string(tr("Deleted preset ")) + curPreset_);
        curPreset_.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Clear"))) {
        engine_.clearChain();
        curPreset_.clear();
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(P.accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(lerpColor(P.accent, IM_COL32_WHITE, 0.15f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(lerpColor(P.accent, IM_COL32_BLACK, 0.1f)));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.1f, 0.08f, 0.03f, 1));
    ImGui::PushFont(boldFont(), 0.f);
    if (ImGui::Button(tr("+ Add effect"))) {
        addFxInsertAt_ = -1;
        addFxOpen_ = true;
    }
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    // Latency info on the right: the long form if it fits, otherwise the short one, otherwise nothing
    const double fxMs = engine_.fxLatencySamples() / engine_.sampleRate() * 1000.0;
    char lat[192];
    std::snprintf(lat, sizeof lat, tr("  Effects latency %.2f ms · total round trip about %.1f ms"), fxMs, engine_.roundTripMs());
    ImGui::SameLine();
    const float room = ImGui::GetContentRegionAvail().x - 14 * s;
    if (TextWidth(lat) > room) std::snprintf(lat, sizeof lat, tr("  Effects latency %.2f ms"), fxMs);
    if (TextWidth(lat) <= room) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - TextWidth(lat));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", lat);
    } else {
        ImGui::NewLine();
    }
    ImGui::Unindent(12 * s);
    ImGui::Dummy(ImVec2(0, 2 * s));
    EndCard();
    ImGui::PopItemWidth();
    if (ImGui::BeginPopupModal("##savepreset", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        SectionTitle(tr("Save preset"));
        ImGui::TextUnformatted(tr("Preset name:"));
        ImGui::SetNextItemWidth(300 * s);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputText("##pn", presetName_, sizeof presetName_, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Button(tr("Save"), ImVec2(120 * s, 0)) || enter) {
            saveCurrentPreset(presetName_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"), ImVec2(120 * s, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    drawAddFxPopup();

    // ---- Pedalboard (wraps automatically) ----
    // Measured first, then placed: every card in a row gets the row's height, and one cable runs through each row.
    ImGui::BeginChild("##board", ImVec2(0, 0), ImGuiChildFlags_None);
    const float availW = ImGui::GetContentRegionAvail().x - 8 * s;
    const float cardW = 216.f * s, gap = 16.f * s, endW = 84 * s, endH = 170 * s, addW = 104 * s, addH = 150 * s;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin(ImGui::GetCursorScreenPos().x + 6 * s, ImGui::GetCursorScreenPos().y + 8 * s);
    const auto& chain = engine_.chain();
    const size_t nFx = chain.size();
    struct Item { int kind; int fx; float w, h; ImVec2 pos; int row; };  // kind: 0 in, 1 effect, 2 add, 3 out
    std::vector<Item> items;
    items.push_back({0, -1, endW, endH, {}, 0});
    for (int i = 0; i < (int)chain.size(); ++i) items.push_back({1, i, cardW, fxCardHeight(i, cardW), {}, 0});
    items.push_back({2, -1, addW, addH, {}, 0});
    items.push_back({3, -1, endW, endH, {}, 0});
    std::vector<float> rowH(1, 0.f), rowEnd(1, 0.f), rowTop(1, origin.y);
    float x = 0, y = 0;
    for (auto& it : items) {
        if (x > 0 && x + it.w > availW) {
            x = 0;
            y += rowH.back() + gap;
            rowH.push_back(0.f);
            rowEnd.push_back(0.f);
            rowTop.push_back(origin.y + y);
        }
        it.row = (int)rowH.size() - 1;
        it.pos = ImVec2(origin.x + x, origin.y + y);
        rowEnd.back() = x + it.w;
        x += it.w + gap;
        rowH.back() = std::max(rowH.back(), it.h);
    }
    // The cable: a dark line with a slow amber pulse drifting along it (signal flows left to right)
    {
        const float t = (float)ImGui::GetTime();
        for (size_t r = 0; r < rowH.size(); ++r) {
            float ry = 0;
            for (auto& it : items)
                if (it.row == (int)r) { ry = it.pos.y; break; }
            const float cy = ry + 52 * s, x0 = origin.x + 20 * s, x1 = origin.x + rowEnd[r] - 20 * s;
            dl->AddLine(ImVec2(x0, cy), ImVec2(x1, cy), IM_COL32(52, 57, 67, 255), 3.f * s);
            const float len = 220 * s, span = x1 - x0 + len;
            const float hx = x0 - len + std::fmod(t * 90.f * s + r * 137.f * s, span);
            const int n = 24;
            for (int k = 0; k < n; ++k) {
                const float a = hx + len * k / n, b = hx + len * (k + 1) / n;
                if (b < x0 || a > x1) continue;
                const float f = std::sin(3.14159f * (k + 0.5f) / n);
                dl->AddLine(ImVec2(std::max(a, x0), cy), ImVec2(std::min(b, x1), cy), withAlpha(P.accent, 0.45f * f * f), 3.f * s);
            }
        }
    }
    // The ends: Guitar in and Output, each a card with an upright level meter
    auto endNode = [&](const Item& it, const char* name, float db, bool clip, const char* note) {
        const ImVec2 pos = it.pos;
        DrawCard(dl, pos, ImVec2(pos.x + it.w, pos.y + it.h), 14 * s);
        const float tw = TextWidth(name);
        dl->AddText(ImVec2(pos.x + (it.w - tw) * 0.5f, pos.y + 10 * s), P.textDim, name);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + it.w * 0.5f - 7 * s, pos.y + 36 * s));
        Meter(db, ImVec2(14 * s, it.h - 84 * s), nullptr, clip, true);
        char b[32];
        if (db > -90.f) std::snprintf(b, sizeof b, "%.0f dB", db);
        else std::snprintf(b, sizeof b, "--");
        ImGui::PushFont(boldFont(), 0.f);
        dl->AddText(ImVec2(pos.x + (it.w - TextWidth(b)) * 0.5f, pos.y + it.h - 42 * s), P.text, b);
        ImGui::PopFont();
        if (note && *note) {
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.8f);
            dl->AddText(ImVec2(pos.x + (it.w - TextWidth(note)) * 0.5f, pos.y + it.h - 22 * s), P.textDim, note);
            ImGui::PopFont();
        }
    };
    for (auto& it : items) {
        if (it.kind == 0) {
            endNode(it, tr("Guitar in"), engine_.inputPeakDb(), engine_.inputClipped(),
                    activeSource_.empty() ? "" : tr(CardMixer::sourceLabel(activeSource_)).c_str());
        } else if (it.kind == 1) {
            ImGui::SetCursorScreenPos(it.pos);
            drawFxCard(it.fx, cardW, rowH[it.row]);
            if (engine_.chain().size() != nFx) break;  // an effect was deleted: the layout is stale, redraw next frame
        } else if (it.kind == 2) {
            const ImVec2 pos = it.pos;
            ImGui::SetCursorScreenPos(pos);
            if (ImGui::InvisibleButton("##add", ImVec2(it.w, it.h))) {
                addFxInsertAt_ = -1;
                addFxOpen_ = true;
            }
            const bool hov = ImGui::IsItemHovered();
            const float e = Ease(ImGui::GetID("##addhov"), hov ? 1.f : 0.f);
            dl->AddRectFilled(pos, ImVec2(pos.x + it.w, pos.y + it.h), P.bg, 14 * s);  // hides the cable behind it
            // A dashed outline
            const ImU32 oc = lerpColor(IM_COL32(58, 63, 74, 255), P.accent, e);
            const float dsh = 7 * s;
            for (float u = pos.x + 14 * s; u < pos.x + it.w - 14 * s; u += dsh * 2) {
                dl->AddLine(ImVec2(u, pos.y), ImVec2(std::min(u + dsh, pos.x + it.w - 14 * s), pos.y), oc, 2.f * s);
                dl->AddLine(ImVec2(u, pos.y + it.h), ImVec2(std::min(u + dsh, pos.x + it.w - 14 * s), pos.y + it.h), oc, 2.f * s);
            }
            for (float v = pos.y + 14 * s; v < pos.y + it.h - 14 * s; v += dsh * 2) {
                dl->AddLine(ImVec2(pos.x, v), ImVec2(pos.x, std::min(v + dsh, pos.y + it.h - 14 * s)), oc, 2.f * s);
                dl->AddLine(ImVec2(pos.x + it.w, v), ImVec2(pos.x + it.w, std::min(v + dsh, pos.y + it.h - 14 * s)), oc, 2.f * s);
            }
            const float rr = 14 * s;
            dl->PathArcTo(ImVec2(pos.x + rr, pos.y + rr), rr, 3.14159f, 4.712f, 8); dl->PathStroke(oc, 0, 2.f * s);
            dl->PathArcTo(ImVec2(pos.x + it.w - rr, pos.y + rr), rr, 4.712f, 6.283f, 8); dl->PathStroke(oc, 0, 2.f * s);
            dl->PathArcTo(ImVec2(pos.x + it.w - rr, pos.y + it.h - rr), rr, 0.f, 1.571f, 8); dl->PathStroke(oc, 0, 2.f * s);
            dl->PathArcTo(ImVec2(pos.x + rr, pos.y + it.h - rr), rr, 1.571f, 3.14159f, 8); dl->PathStroke(oc, 0, 2.f * s);
            DrawIcon(dl, IconPlus, ImVec2(pos.x + it.w * 0.5f, pos.y + it.h * 0.42f), 34 * s, P.accent);
            const char* t = tr("Add effect");
            dl->AddText(ImVec2(pos.x + it.w * 0.5f - TextWidth(t) * 0.5f, pos.y + it.h * 0.66f), hov ? P.text : P.textDim, t);
        } else {
            endNode(it, tr("Output"), engine_.outputPeakDb(), engine_.outputLimited(), engine_.mute.load() ? tr("Muted") : "");
        }
    }
    y += rowH.back();
    // ---- Dragging a card: an amber marker in the gap where it will land, and a ghost of the card under the mouse ----
    if (dragFx_ >= (int)engine_.chain().size()) dragFx_ = -1;
    if (dragFx_ >= 0) {
        const ImVec2 m = ImGui::GetMousePos();
        int row = 0;
        for (size_t r = 0; r < rowTop.size(); ++r)
            if (m.y >= rowTop[r] - gap * 0.5f) row = (int)r;
        int ins = -1;
        float mx = 0, my0 = rowTop[row], my1 = rowTop[row] + rowH[row];
        const Item* lastFx = nullptr;
        for (auto& it : items) {
            if (it.row != row || it.kind != 1) continue;
            if (ins < 0 && m.x < it.pos.x + it.w * 0.5f) {
                ins = it.fx;
                mx = it.pos.x - gap * 0.5f;
            }
            lastFx = &it;
        }
        if (ins < 0) {
            if (lastFx) {
                ins = lastFx->fx + 1;
                mx = lastFx->pos.x + lastFx->w + gap * 0.5f;
            } else {  // a row with no effect cards (only Add / Output): the end of the chain
                ins = (int)engine_.chain().size();
                mx = items[items.size() - 2].pos.x - gap * 0.5f;
            }
        }
        const int to = ins > dragFx_ ? ins - 1 : ins;  // the index after removing the card from its old place
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        if (to != dragFx_) {
            fg->AddRectFilled(ImVec2(mx - 6 * s, my0), ImVec2(mx + 6 * s, my1), withAlpha(P.accent, 0.15f), 6 * s);
            fg->AddRectFilled(ImVec2(mx - 2 * s, my0 + 4 * s), ImVec2(mx + 2 * s, my1 - 4 * s), P.accent, 2 * s);
            fg->AddCircleFilled(ImVec2(mx, my0 + 4 * s), 5 * s, P.accent, 12);
            fg->AddCircleFilled(ImVec2(mx, my1 - 4 * s), 5 * s, P.accent, 12);
        }
        {
            const Effect& dfx = *engine_.chain()[dragFx_]->fx;
            const ImU32 c = categoryColor(dfx.category());
            const ImVec2 g(m.x - 30 * s, m.y - 18 * s), g2(g.x + cardW * 0.8f, g.y + 44 * s);
            fg->AddRectFilled(ImVec2(g.x + 2 * s, g.y + 5 * s), ImVec2(g2.x + 2 * s, g2.y + 7 * s), IM_COL32(0, 0, 0, 90), 12 * s);
            fg->AddRectFilled(g, g2, lerpColor(IM_COL32(37, 41, 49, 240), c, 0.18f), 12 * s);
            fg->AddRect(g, g2, withAlpha(c, 0.8f), 12 * s, 0, 1.5f * s);
            fg->AddCircle(ImVec2(g.x + 22 * s, g.y + 22 * s), 9 * s, c, 24, 2.f * s);
            ImGui::PushFont(boldFont(), 0.f);
            fg->AddText(ImVec2(g.x + 40 * s, g.y + 22 * s - ImGui::GetFontSize() * 0.5f), P.text, tr(dfx.displayName()));
            ImGui::PopFont();
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {  // dropped
            if (to != dragFx_) {
                engine_.moveEffect(dragFx_, to);
                curPreset_.clear();
            }
            dragFx_ = -1;
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + y + gap));
    ImGui::Dummy(ImVec2(1, 1));
    if (chain.empty()) {
        ImGui::TextDisabled("%s", tr("The chain is empty = dry signal. Click \"Add effect\" or pick a preset above (try \"Practice Clean\" first)."));
    } else {
        ImGui::TextDisabled("%s", tr("Tip: drag knobs up/down (hold Shift for fine control) or use the mouse wheel; double-click resets. Drag a card by its title to move it in the chain."));
    }
    ImGui::EndChild();
}

}  // namespace gs
