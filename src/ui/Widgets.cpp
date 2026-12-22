#include "ui/Widgets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>

#include "common/I18n.h"
#include "ui/Theme.h"

namespace gs::ui {

static const float kPi = 3.14159265f;

float TextWidth(const char* s) { return ImGui::CalcTextSize(s).x; }

std::string formatParam(const ParamInfo& p, float v) {
    char buf[64];
    if (p.scale == ParamScale::Choice) {
        int i = std::clamp((int)std::lround(v), 0, (int)p.choices.size() - 1);
        return p.choices.empty() ? std::to_string(i) : tr(p.choices[i]);
    }
    if (p.scale == ParamScale::Toggle) return v > 0.5f ? tr("On") : tr("Off");
    const std::string& u = p.unit;
    if (u == "Hz") {
        if (v >= 1000.f) std::snprintf(buf, sizeof buf, "%.2f kHz", v / 1000.f);
        else std::snprintf(buf, sizeof buf, v < 10 ? "%.2f Hz" : "%.0f Hz", v);
    } else if (u == "ms") {
        if (v >= 1000.f) std::snprintf(buf, sizeof buf, "%.2f s", v / 1000.f);
        else std::snprintf(buf, sizeof buf, v < 10 ? "%.1f ms" : "%.0f ms", v);
    } else if (u == "s") {
        std::snprintf(buf, sizeof buf, "%.2f s", v);
    } else if (u == "dB") {
        std::snprintf(buf, sizeof buf, "%+.1f dB", v);
    } else if (u == "%") {
        std::snprintf(buf, sizeof buf, "%.0f%%", v);
    } else if (p.scale == ParamScale::Int) {
        std::snprintf(buf, sizeof buf, "%d%s%s", (int)std::lround(v), u.empty() ? "" : " ", u.c_str());
    } else {
        std::snprintf(buf, sizeof buf, "%.2f%s%s", v, u.empty() ? "" : " ", u.c_str());
    }
    return buf;
}

bool Knob(const char* id, const char* label, float* v, float vmin, float vmax, float vdef, bool logScale, float r,
          ImU32 color, const char* fmt, bool integer, const char* tooltip) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float s = S();
    const float lh = ImGui::GetFontSize();
    const float w = std::max(r * 2.f + 14.f * s, TextWidth(label) + 4.f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, r * 2.f + lh * 2.f + 6.f * s));
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    if (logScale && vmin <= 0) logScale = false;
    auto toN = [&](float x) {
        return logScale ? std::log(std::max(x, vmin) / vmin) / std::log(vmax / vmin) : (x - vmin) / (vmax - vmin);
    };
    auto fromN = [&](float t) { return logScale ? vmin * std::pow(vmax / vmin, t) : vmin + t * (vmax - vmin); };
    float t = std::clamp(toN(*v), 0.f, 1.f);
    bool changed = false;
    if (active && io.MouseDelta.y != 0.f) {
        t = std::clamp(t - io.MouseDelta.y * (io.KeyShift ? 0.0012f : 0.0055f), 0.f, 1.f);
        changed = true;
    }
    if (hovered) {
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);  // the wheel turns the knob instead of scrolling
        if (io.MouseWheel != 0.f) {
            t = std::clamp(t + io.MouseWheel * (io.KeyShift ? 0.005f : 0.03f), 0.f, 1.f);
            changed = true;
        }
    }
    if (changed) {
        float nv = fromN(t);
        if (integer) nv = std::round(nv);
        *v = std::clamp(nv, vmin, vmax);
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        *v = vdef;
        changed = true;
        t = std::clamp(toN(*v), 0.f, 1.f);
    }
    const ImVec2 c(p.x + w * 0.5f, p.y + r + 1.f);
    const float a0 = 0.75f * kPi, a1 = 2.25f * kPi, a = a0 + (a1 - a0) * t;
    // A dark track ring with the value as a coloured arc from the minimum, round-capped, around a raised knob
    dl->PathArcTo(c, r - 3.f * s, a0, a1, 40);
    dl->PathStroke(IM_COL32(18, 20, 25, 255), 0, 4.5f * s);
    if (t > 0.002f) {
        const ImU32 ac = active || hovered ? lerpColor(color, IM_COL32_WHITE, 0.25f) : color;
        dl->PathArcTo(c, r - 3.f * s, a0, a, 40);
        dl->PathStroke(ac, 0, 4.f * s);
        for (float e : {a0, a}) dl->AddCircleFilled(ImVec2(c.x + std::cos(e) * (r - 3.f * s), c.y + std::sin(e) * (r - 3.f * s)), 2.f * s, ac, 10);
    }
    const float rk = r - 8.5f * s;
    dl->AddCircleFilled(ImVec2(c.x, c.y + 1.5f * s), rk, IM_COL32(0, 0, 0, 70), 32);  // a soft shadow under the knob
    dl->AddCircleFilled(c, rk, IM_COL32(45, 49, 58, 255), 32);
    dl->AddCircle(c, rk, IM_COL32(64, 70, 82, 255), 32, 1.f);
    const ImVec2 d(std::cos(a), std::sin(a));
    dl->AddLine(ImVec2(c.x + d.x * rk * 0.25f, c.y + d.y * rk * 0.25f), ImVec2(c.x + d.x * (rk - 1.f), c.y + d.y * (rk - 1.f)),
                IM_COL32(240, 240, 240, 255), 2.2f * s);
    // Label + value
    const float lw = TextWidth(label);
    dl->AddText(ImVec2(c.x - lw * 0.5f, p.y + r * 2.f + 3.f * s), P.textDim, label);
    if (fmt && *fmt) {
        char vb[48];
        std::snprintf(vb, sizeof vb, fmt, *v);
        const float vw = TextWidth(vb);
        dl->AddText(ImVec2(c.x - vw * 0.5f, p.y + r * 2.f + 3.f * s + lh), active ? P.accent2 : P.text, vb);
    }
    if (hovered && !active && tooltip) ImGui::SetTooltip("%s", tooltip);
    return changed;
}

bool ParamControl(Effect& fx, int i, float r, ImU32 color, float width) {
    const ParamInfo& p = fx.paramInfo(i);
    const std::string name = tr(p.name);
    float v = fx.param(i);
    bool changed = false;
    ImGui::PushID(i);
    const float s = S();
    if (p.scale == ParamScale::Toggle) {
        const float h = r * 2.f + ImGui::GetFontSize() * 2.f + 6.f * s;
        ImGui::BeginGroup();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float bw = std::max(width, r * 2.f + 14.f * s);
        ImGui::InvisibleButton("tog", ImVec2(bw, h));
        if (ImGui::IsItemClicked()) {
            v = v > 0.5f ? 0.f : 1.f;
            changed = true;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 c(pos.x + bw * 0.5f, pos.y + r);
        const bool on = v > 0.5f;
        dl->AddRectFilled(ImVec2(c.x - 16 * s, c.y - 9 * s), ImVec2(c.x + 16 * s, c.y + 9 * s),
                          on ? withAlpha(color, 0.9f) : IM_COL32(30, 32, 36, 255), 9 * s);
        dl->AddCircleFilled(ImVec2(on ? c.x + 7 * s : c.x - 7 * s, c.y), 6.5f * s, IM_COL32(235, 235, 235, 255));
        const float lw = TextWidth(name.c_str());
        dl->AddText(ImVec2(c.x - lw * 0.5f, pos.y + r * 2.f + 3.f * s), P.textDim, name.c_str());
        const char* st = on ? tr("On") : tr("Off");
        dl->AddText(ImVec2(c.x - TextWidth(st) * 0.5f, pos.y + r * 2.f + 3.f * s + ImGui::GetFontSize()), P.text, st);
        ImGui::EndGroup();
    } else if (p.scale == ParamScale::Choice) {
        ImGui::BeginGroup();
        ImGui::TextDisabled("%s", name.c_str());
        ImGui::SetNextItemWidth(width);
        int cur = std::clamp((int)std::lround(v), 0, std::max(0, (int)p.choices.size() - 1));
        if (ImGui::BeginCombo("##c", p.choices.empty() ? "" : tr(p.choices[cur].c_str()), ImGuiComboFlags_HeightLarge)) {
            for (int k = 0; k < (int)p.choices.size(); ++k)
                if (ImGui::Selectable(tr(p.choices[k].c_str()), k == cur)) {
                    v = (float)k;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        ImGui::EndGroup();
    } else {
        std::string val = formatParam(p, v);
        float tmp = v;
        char tip[256];
        std::snprintf(tip, sizeof tip, tr("%s: %s  (range %s ~ %s, double-click to reset to %s)"), name.c_str(), val.c_str(),
                      formatParam(p, p.minV).c_str(), formatParam(p, p.maxV).c_str(), formatParam(p, p.defV).c_str());
        // The knob draws no value text itself; we draw the formatted value (with units) underneath
        ImGui::BeginGroup();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        changed = Knob("k", name.c_str(), &tmp, p.minV, p.maxV, p.defV, p.scale == ParamScale::Log, r, color, nullptr,
                       p.scale == ParamScale::Int, tip);
        if (changed) v = tmp;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float w = std::max(r * 2.f + 14.f * s, TextWidth(name.c_str()) + 4.f);
        val = formatParam(p, changed ? v : fx.param(i));
        dl->AddText(ImVec2(pos.x + w * 0.5f - TextWidth(val.c_str()) * 0.5f, pos.y + r * 2.f + 3.f * s + ImGui::GetFontSize()),
                    ImGui::IsItemActive() ? P.accent2 : P.text, val.c_str());
        ImGui::EndGroup();
    }
    if (changed) fx.setParam(i, v);
    ImGui::PopID();
    return changed;
}

void Meter(float db, ImVec2 size, float* peakHold, bool clip, bool vertical) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const float lo = -60.f, hi = 3.f;
    auto norm = [&](float d) { return std::clamp((d - lo) / (hi - lo), 0.f, 1.f); };
    const float t = norm(db);
    if (peakHold) {
        const float dt = ImGui::GetIO().DeltaTime;
        *peakHold = std::max(db, *peakHold - 20.f * dt);  // falls back at 20 dB/s
    }
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, IM_COL32(16, 18, 21, 255), 3.f);
    const float yel = norm(-12.f), red = norm(-3.f);
    auto seg = [&](float a, float b, ImU32 col) {
        if (b <= a) return;
        if (vertical)
            dl->AddRectFilled(ImVec2(p.x + 1, q.y - 1 - (size.y - 2) * b), ImVec2(q.x - 1, q.y - 1 - (size.y - 2) * a), col, 2.f);
        else
            dl->AddRectFilled(ImVec2(p.x + 1 + (size.x - 2) * a, p.y + 1), ImVec2(p.x + 1 + (size.x - 2) * b, q.y - 1), col, 2.f);
    };
    seg(0.f, std::min(t, yel), IM_COL32(90, 200, 90, 255));
    seg(yel, std::min(t, red), IM_COL32(230, 200, 60, 255));
    seg(red, t, IM_COL32(240, 70, 60, 255));
    if (peakHold && *peakHold > lo) {
        float pt = norm(*peakHold);
        if (vertical) {
            float y = q.y - 1 - (size.y - 2) * pt;
            dl->AddLine(ImVec2(p.x + 1, y), ImVec2(q.x - 1, y), IM_COL32(255, 255, 255, 200), 2.f);
        } else {
            float x = p.x + 1 + (size.x - 2) * pt;
            dl->AddLine(ImVec2(x, p.y + 1), ImVec2(x, q.y - 1), IM_COL32(255, 255, 255, 200), 2.f);
        }
    }
    // 0 dB tick
    const float z = norm(0.f);
    if (vertical) dl->AddLine(ImVec2(p.x, q.y - size.y * z), ImVec2(q.x, q.y - size.y * z), IM_COL32(255, 255, 255, 60));
    else dl->AddLine(ImVec2(p.x + size.x * z, p.y), ImVec2(p.x + size.x * z, q.y), IM_COL32(255, 255, 255, 60));
    if (clip) dl->AddRect(p, q, IM_COL32(255, 60, 60, 255), 3.f, 0, 2.f);
}

bool PowerButton(const char* id, bool on, float size, ImU32 color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + size * 0.5f, p.y + size * 0.5f);
    const float r = size * 0.42f;
    dl->AddCircleFilled(c, r, on ? withAlpha(color, 0.25f) : IM_COL32(25, 27, 31, 255), 24);
    const ImU32 col = on ? lerpColor(color, IM_COL32_WHITE, 0.2f) : IM_COL32(110, 115, 125, 255);
    dl->PathArcTo(c, r * 0.6f, -0.5f * kPi + 0.7f, 1.5f * kPi - 0.7f, 24);
    dl->PathStroke(col, 0, 2.f * S());
    dl->AddLine(ImVec2(c.x, c.y - r * 0.75f), ImVec2(c.x, c.y - r * 0.05f), col, 2.f * S());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", on ? tr("Click to bypass (turn this effect off)") : tr("Click to turn this effect on"));
    return clicked;
}

// Line icons on a 24-unit grid, stroked (in the spirit of Lucide, drawn here)
static void DrawLineIcon(ImDrawList* dl, Icon icon, ImVec2 c, float sz, ImU32 col) {
    const float u = sz / 24.f, lw = std::max(1.4f, 1.9f * u);
    auto P2 = [&](float x, float y) { return ImVec2(c.x + (x - 12) * u, c.y + (y - 12) * u); };
    auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(P2(x0, y0), P2(x1, y1), col, lw); };
    auto circ = [&](float x, float y, float r, bool fill = false) {
        if (fill) dl->AddCircleFilled(P2(x, y), r * u, col, 24);
        else dl->AddCircle(P2(x, y), r * u, col, 24, lw);
    };
    auto rect = [&](float x0, float y0, float x1, float y1, float r) { dl->AddRect(P2(x0, y0), P2(x1, y1), col, r * u, 0, lw); };
    switch (icon) {
        case IconSliders:
            line(4, 21, 4, 14), line(4, 10, 4, 3), line(12, 21, 12, 12), line(12, 8, 12, 3), line(20, 21, 20, 16), line(20, 12, 20, 3);
            line(1, 14, 7, 14), line(9, 8, 15, 8), line(17, 16, 23, 16);
            break;
        case IconPractice:
            circ(12, 12, 9);
            dl->AddTriangleFilled(P2(10, 8), P2(10, 16), P2(16.5f, 12), col);
            break;
        case IconTuner:
            dl->PathArcTo(P2(12, 15), 9 * u, 3.4f, 6.02f, 24);
            dl->PathStroke(col, 0, lw);
            line(12, 15, 16, 9), circ(12, 15, 1.6f, true);
            break;
        case IconLooper:
            dl->PathArcTo(P2(12, 12), 8 * u, -2.6f, 2.2f, 28);
            dl->PathStroke(col, 0, lw);
            dl->AddTriangleFilled(P2(3, 6.5f), P2(8.5f, 5.5f), P2(5.5f, 10.5f), col);
            circ(12, 12, 2.2f, true);
            break;
        case IconGear:
            circ(12, 12, 3.2f);
            for (int k = 0; k < 8; ++k) {
                const float a = k * 0.785398f, ca = std::cos(a), sa = std::sin(a);
                line(12 + 6.2f * ca, 12 + 6.2f * sa, 12 + 9.4f * ca, 12 + 9.4f * sa);
            }
            circ(12, 12, 6.6f);
            break;
        case IconStrum:
            line(6, 4, 6, 18), line(3, 15, 6, 19), line(9, 15, 6, 19);
            line(16, 20, 16, 6), line(13, 9, 16, 5), line(19, 9, 16, 5);
            break;
        case IconFretboard:
            rect(3, 5, 21, 19, 2), line(9, 5, 9, 19), line(15, 5, 15, 19), line(3, 10, 21, 10), line(3, 14, 21, 14);
            break;
        case IconChords:
            line(4, 4, 20, 4), line(4, 20, 20, 20), circ(7, 9, 2, true), circ(12, 14, 2, true), circ(17, 10, 2, true);
            break;
        case IconScales:
            line(3, 19, 8, 19), line(8, 19, 8, 14), line(8, 14, 13, 14), line(13, 14, 13, 9), line(13, 9, 18, 9), line(18, 9, 18, 4),
                line(18, 4, 21, 4);
            break;
        case IconSearch: circ(11, 11, 7), line(16.5f, 16.5f, 21, 21); break;
        case IconDownload: line(12, 3, 12, 15), line(7, 10, 12, 15), line(17, 10, 12, 15), line(5, 20, 19, 20); break;
        case IconSpeaker:
            dl->AddQuadFilled(P2(3, 9), P2(7, 9), P2(7, 15), P2(3, 15), col);
            dl->AddTriangleFilled(P2(6, 9), P2(12, 4), P2(12, 20), col);
            dl->AddTriangleFilled(P2(6, 9), P2(12, 20), P2(6, 15), col);
            line(16, 9, 21, 15), line(21, 9, 16, 15);
            break;
        case IconLanes: line(4, 6, 20, 6), line(4, 12, 20, 12), line(4, 18, 20, 18); break;
        case IconLayers:
            dl->AddQuad(P2(12, 3), P2(21, 8), P2(12, 13), P2(3, 8), col, lw);
            line(3, 13, 12, 18), line(12, 18, 21, 13);
            break;
        case IconGlobe:
            circ(12, 12, 9), line(3, 12, 21, 12);
            dl->AddEllipse(P2(12, 12), ImVec2(4 * u, 9 * u), col, 0, 24, lw);
            break;
        default: break;
    }
}

void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float sz, ImU32 col) {
    const float h = sz * 0.5f;
    switch (icon) {
        case IconPlay:
            dl->AddTriangleFilled(ImVec2(c.x - h * 0.55f, c.y - h * 0.7f), ImVec2(c.x - h * 0.55f, c.y + h * 0.7f),
                                  ImVec2(c.x + h * 0.75f, c.y), col);
            break;
        case IconPause:
            dl->AddRectFilled(ImVec2(c.x - h * 0.6f, c.y - h * 0.65f), ImVec2(c.x - h * 0.15f, c.y + h * 0.65f), col, 1.5f);
            dl->AddRectFilled(ImVec2(c.x + h * 0.15f, c.y - h * 0.65f), ImVec2(c.x + h * 0.6f, c.y + h * 0.65f), col, 1.5f);
            break;
        case IconStop:
            dl->AddRectFilled(ImVec2(c.x - h * 0.55f, c.y - h * 0.55f), ImVec2(c.x + h * 0.55f, c.y + h * 0.55f), col, 2.f);
            break;
        case IconRec: dl->AddCircleFilled(c, h * 0.6f, col, 24); break;
        case IconBack:
            dl->AddRectFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.6f), ImVec2(c.x - h * 0.45f, c.y + h * 0.6f), col);
            dl->AddTriangleFilled(ImVec2(c.x + h * 0.6f, c.y - h * 0.6f), ImVec2(c.x + h * 0.6f, c.y + h * 0.6f),
                                  ImVec2(c.x - h * 0.4f, c.y), col);
            break;
        case IconLoop: {
            dl->PathArcTo(c, h * 0.6f, 0.2f, 2.f * kPi - 0.6f, 24);
            dl->PathStroke(col, 0, 2.f * S());
            ImVec2 tip(c.x + h * 0.6f * std::cos(0.2f), c.y + h * 0.6f * std::sin(0.2f));
            dl->AddTriangleFilled(ImVec2(tip.x - h * 0.3f, tip.y - h * 0.05f), ImVec2(tip.x + h * 0.3f, tip.y - h * 0.05f),
                                  ImVec2(tip.x, tip.y + h * 0.35f), col);
            break;
        }
        case IconPlus:
            dl->AddLine(ImVec2(c.x - h * 0.6f, c.y), ImVec2(c.x + h * 0.6f, c.y), col, 2.5f * S());
            dl->AddLine(ImVec2(c.x, c.y - h * 0.6f), ImVec2(c.x, c.y + h * 0.6f), col, 2.5f * S());
            break;
        case IconMenu:
            for (int k = -1; k <= 1; ++k) dl->AddCircleFilled(ImVec2(c.x, c.y + k * h * 0.45f), h * 0.13f, col);
            break;
        case IconFolder:
            dl->AddRectFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.4f), ImVec2(c.x + h * 0.7f, c.y + h * 0.5f), col, 2.f);
            dl->AddRectFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.55f), ImVec2(c.x - h * 0.1f, c.y - h * 0.3f), col, 2.f);
            break;
        case IconWait:
            dl->AddCircle(c, h * 0.62f, col, 24, 2.f * S());
            dl->AddLine(c, ImVec2(c.x, c.y - h * 0.4f), col, 2.f * S());
            dl->AddLine(c, ImVec2(c.x + h * 0.3f, c.y), col, 2.f * S());
            break;
        default: DrawLineIcon(dl, icon, c, sz, col); break;
        case IconNote:
            dl->AddCircleFilled(ImVec2(c.x - h * 0.2f, c.y + h * 0.4f), h * 0.28f, col);
            dl->AddLine(ImVec2(c.x + h * 0.06f, c.y + h * 0.4f), ImVec2(c.x + h * 0.06f, c.y - h * 0.6f), col, 2.f * S());
            dl->AddLine(ImVec2(c.x + h * 0.06f, c.y - h * 0.6f), ImVec2(c.x + h * 0.45f, c.y - h * 0.35f), col, 2.f * S());
            break;
    }
}

bool IconButton(const char* id, Icon icon, ImVec2 size, bool active, ImU32 activeColor, const char* tooltip) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    bool clicked = ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = std::min(12.f * s, size.y * 0.3f);
    const float lift = Ease(ImGui::GetItemID(), hov && !held ? 1.f : 0.f);  // rises a pixel on hover
    const ImVec2 a(p.x, p.y - lift * s), b(q.x, q.y - lift * s);
    if (active) {
        const ImU32 c = activeColor ? activeColor : P.accent;
        for (int k = 3; k >= 1; --k)  // a soft glow under it
            dl->AddRectFilled(ImVec2(a.x + 2 * s, a.y + k * 2.f * s), ImVec2(b.x - 2 * s, b.y + k * 2.f * s), withAlpha(c, 0.10f), r + k * s);
        dl->AddRectFilled(a, b, held ? lerpColor(c, IM_COL32(0, 0, 0, 255), 0.15f) : c, r);
        dl->AddRectFilled(a, ImVec2(b.x, a.y + size.y * 0.5f), IM_COL32(255, 255, 255, 30), r, ImDrawFlags_RoundCornersTop);
    } else {
        dl->AddRectFilled(a, b, held ? IM_COL32(58, 63, 73, 255) : hov ? IM_COL32(52, 57, 66, 255) : IM_COL32(42, 46, 54, 255), r);
        dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, a.y + 0.5f), IM_COL32(255, 255, 255, 14), 1.f);
    }
    DrawIcon(dl, icon, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), std::min(size.x, size.y) * 0.62f,
             active ? IM_COL32(28, 20, 10, 255) : (hov ? P.text : IM_COL32(205, 208, 215, 255)));
    if (hov && tooltip) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

float Ease(ImGuiID id, float target, float speed) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float* v = st->GetFloatRef(id ^ 0x5EA5Eu, -1.f);
    if (*v < -0.5f) *v = target;  // first frame: start where it is
    *v += (target - *v) * std::min(1.f, ImGui::GetIO().DeltaTime * speed);
    if (std::fabs(target - *v) < 0.002f) *v = target;
    return *v;
}

float ToggleChipWidth(const char* label) { return ImGui::CalcTextSize(label).x + 44.f * S(); }

bool ToggleChip(const char* label, bool* v, ImU32 onColor, const char* tooltip) {
    if (!onColor) onColor = P.accent;
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float s = S();
    const ImVec2 size(ToggleChipWidth(label), ts.y + 12.f * s);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(label, size);
    if (clicked) *v = !*v;
    const bool hov = ImGui::IsItemHovered();
    const float t = Ease(ImGui::GetItemID(), *v ? 1.f : 0.f);  // the switch slides
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 bg = lerpColor(hov ? IM_COL32(50, 55, 64, 255) : IM_COL32(40, 44, 52, 255), withAlpha(onColor, hov ? 0.26f : 0.18f), t);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, size.y * 0.5f);
    // the switch: a track and a knob
    const float sw = 22.f * s, sh = 12.f * s, sx = p.x + 9.f * s, sy = p.y + (size.y - sh) * 0.5f;
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), lerpColor(IM_COL32(64, 69, 80, 255), onColor, t), sh * 0.5f);
    const float kr = sh * 0.5f - 2.f * s, kx = sx + sh * 0.5f + (sw - sh) * t;
    dl->AddCircleFilled(ImVec2(kx, sy + sh * 0.5f), kr, lerpColor(IM_COL32(200, 203, 210, 255), IM_COL32(255, 255, 255, 255), t), 16);
    dl->AddText(ImVec2(sx + sw + 7.f * s, p.y + (size.y - ts.y) * 0.5f), lerpColor(P.textDim, P.text, t), label);
    if (hov && tooltip) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

float SegmentedWidth(const char* const* labels, int n, const int* icons) {
    const float s = S();
    float w = 6 * s;
    for (int i = 0; i < n; ++i) w += ImGui::CalcTextSize(labels[i]).x + 26 * s + (icons && icons[i] >= 0 ? 22 * s : 0);
    return w;
}

bool Segmented(const char* id, const char* const* labels, int n, int* cur, const int* icons, const char* tooltip) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight() + 4 * s, w = SegmentedWidth(labels, n, icons);
    ImGui::PushID(id);
    ImGui::InvisibleButton("##seg", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiID gid = ImGui::GetItemID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // the sunken track
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(20, 22, 27, 255), 11 * s);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 3 * s), IM_COL32(0, 0, 0, 60), 11 * s, ImDrawFlags_RoundCornersTop);
    // where each option sits
    float xs[16], ws[16];
    float x = p.x + 3 * s;
    for (int i = 0; i < n && i < 16; ++i) {
        ws[i] = ImGui::CalcTextSize(labels[i]).x + 26 * s + (icons && icons[i] >= 0 ? 22 * s : 0);
        xs[i] = x;
        x += ws[i];
    }
    bool changed = false;
    const ImVec2 m = ImGui::GetIO().MousePos;
    int over = -1;
    for (int i = 0; i < n && i < 16; ++i)
        if (hovered && m.x >= xs[i] && m.x < xs[i] + ws[i]) over = i;
    if (ImGui::IsItemClicked() && over >= 0 && over != *cur) *cur = over, changed = true;
    const int c = std::clamp(*cur, 0, n - 1);
    // the highlight glides to the chosen option
    const float kx = Ease(gid, xs[c] - p.x, 14.f), kw = Ease(gid + 1, ws[c], 14.f);
    const ImVec2 ka(p.x + kx, p.y + 3 * s), kb(p.x + kx + kw, p.y + h - 3 * s);
    for (int k = 2; k >= 1; --k) dl->AddRectFilled(ImVec2(ka.x + 2 * s, ka.y + k * 2.f * s), ImVec2(kb.x - 2 * s, kb.y + k * 1.5f * s), withAlpha(P.accent, 0.10f), 9 * s);
    dl->AddRectFilled(ka, kb, P.accent, 9 * s);
    dl->AddRectFilled(ka, ImVec2(kb.x, (ka.y + kb.y) * 0.5f), IM_COL32(255, 255, 255, 34), 9 * s, ImDrawFlags_RoundCornersTop);
    for (int i = 0; i < n && i < 16; ++i) {
        const bool on = i == c;
        const ImU32 tc = on ? IM_COL32(30, 20, 8, 255) : (i == over ? P.text : IM_COL32(165, 169, 178, 255));
        float tx = xs[i] + 13 * s;
        if (icons && icons[i] >= 0) {
            DrawIcon(dl, (Icon)icons[i], ImVec2(tx + 8 * s, p.y + h * 0.5f), 17 * s, tc);
            tx += 22 * s;
        }
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        dl->AddText(on ? boldFont() : ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(tx, p.y + (h - ts.y) * 0.5f), tc, labels[i]);
    }
    if (hovered && tooltip) ImGui::SetTooltip("%s", tooltip);
    ImGui::PopID();
    return changed;
}

void DrawCard(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, ImU32 fill) {
    const float s = S();
    if (r <= 0) r = 14 * s;
    for (int k = 4; k >= 1; --k)  // a soft shadow, darker near the card
        dl->AddRectFilled(ImVec2(a.x - k * 0.5f * s, a.y + k * 1.5f * s), ImVec2(b.x + k * 0.5f * s, b.y + k * 2.5f * s), IM_COL32(0, 0, 0, 22 + 6 * (4 - k)), r + k * s);
    dl->AddRectFilled(a, b, fill ? fill : P.panel, r);
    dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, a.y + 0.5f), IM_COL32(255, 255, 255, 16), 1.f);
}

namespace {
struct CardFrame {
    ImDrawListSplitter split;
    ImDrawList* dl;
    ImVec2 start;
    float width;
};
std::vector<CardFrame>& cardStack() {
    static std::vector<CardFrame> st;
    return st;
}
}  // namespace

void BeginCard() {
    const float s = S();
    ImGui::Dummy(ImVec2(0, 4 * s));
    auto& st = cardStack();
    st.emplace_back();
    CardFrame& f = st.back();
    f.dl = ImGui::GetWindowDrawList();
    f.start = ImGui::GetCursorScreenPos();
    f.width = ImGui::GetContentRegionAvail().x;
    f.split.Split(f.dl, 2);
    f.split.SetCurrentChannel(f.dl, 1);
    ImGui::BeginGroup();
}

void EndCard() {
    const float s = S();
    ImGui::EndGroup();
    auto& st = cardStack();
    if (st.empty()) return;
    CardFrame& f = st.back();
    const float bottom = ImGui::GetItemRectMax().y;
    f.split.SetCurrentChannel(f.dl, 0);
    DrawCard(f.dl, ImVec2(f.start.x - 6 * s, f.start.y - 6 * s), ImVec2(f.start.x + f.width + 6 * s, bottom + 6 * s));
    f.split.Merge(f.dl);
    st.pop_back();
    ImGui::Dummy(ImVec2(0, 10 * s));
}

void SectionLabel(const char* text) {
    std::string up = text;
    bool ascii = true;
    for (char ch : up) ascii = ascii && (unsigned char)ch < 128;
    if (ascii)
        for (char& ch : up) ch = (char)std::toupper((unsigned char)ch);
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 0.74f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(IM_COL32(118, 123, 134, 255)), "%s", up.c_str());
    ImGui::PopFont();
}

void CardHeading(const char* title, Icon icon, const char* note) {
    const float s = S();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float d = 30 * s;
    dl->AddRectFilled(p, ImVec2(p.x + d, p.y + d), IM_COL32(232, 163, 61, 30), 8 * s);
    DrawIcon(dl, icon, ImVec2(p.x + d * 0.5f, p.y + d * 0.5f), 17 * s, IM_COL32(232, 163, 61, 255));
    ImGui::Dummy(ImVec2(d, d));
    ImGui::SameLine(0, 12 * s);
    ImGui::BeginGroup();
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 1.1f);
    if (!note) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (d - ImGui::GetFontSize()) * 0.5f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (note) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.82f);
        ImGui::TextDisabled("%s", note);
        ImGui::PopFont();
    }
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 6 * s));
}

void CentsGauge(float cents, bool valid, ImVec2 size, float green) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, IM_COL32(18, 20, 24, 255), 4.f);
    const float cx = p.x + size.x * 0.5f;
    const float gw = size.x * 0.5f * green / 50.f;
    dl->AddRectFilled(ImVec2(cx - gw, p.y + 2), ImVec2(cx + gw, q.y - 2), IM_COL32(60, 140, 70, 120), 2.f);
    for (int k = -50; k <= 50; k += 10) {
        float x = cx + size.x * 0.5f * k / 50.f * 0.96f;
        float th = (k == 0) ? size.y * 0.5f : size.y * 0.25f;
        dl->AddLine(ImVec2(x, q.y - th), ImVec2(x, q.y - 2), IM_COL32(120, 125, 135, 255), 1.f);
    }
    if (valid) {
        float c = std::clamp(cents, -50.f, 50.f);
        float x = cx + size.x * 0.5f * c / 50.f * 0.96f;
        ImU32 col = std::fabs(cents) <= green ? P.green : (std::fabs(cents) <= 15.f ? P.yellow : P.red);
        dl->AddRectFilled(ImVec2(x - 3.f * S(), p.y + 3), ImVec2(x + 3.f * S(), q.y - 3), col, 2.f);
    }
}

void ChordDiagram(ImDrawList* dl, ImVec2 pos, float w, float h, const int f[6], const char* name, ImU32 col) {
    const float s = S();
    int maxF = 0, minF = 99;
    for (int i = 0; i < 6; ++i)
        if (f[i] > 0) {
            maxF = std::max(maxF, f[i]);
            minF = std::min(minF, f[i]);
        }
    int first = (maxF <= 4) ? 1 : minF;
    const int nFrets = 4;
    const float top = pos.y + ImGui::GetFontSize() * 2.2f, left = pos.x + 14.f * s;
    const float gw = w - 28.f * s, gh = h - (top - pos.y) - 6.f * s;
    const float dx = gw / 5.f, dy = gh / nFrets;
    if (name && *name) {
        ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 1.3f);
        float tw = ImGui::CalcTextSize(name).x;
        dl->AddText(ImVec2(pos.x + w * 0.5f - tw * 0.5f, pos.y), col, name);
        ImGui::PopFont();
    }
    if (first == 1) dl->AddRectFilled(ImVec2(left - 1, top - 4.f * s), ImVec2(left + gw + 1, top), P.text);
    else {
        char b[16];
        std::snprintf(b, sizeof b, "%d", first);
        dl->AddText(ImVec2(pos.x - 2.f * s, top + dy * 0.2f), P.textDim, b);
    }
    for (int i = 0; i <= nFrets; ++i) dl->AddLine(ImVec2(left, top + i * dy), ImVec2(left + gw, top + i * dy), P.grid, 1.5f);
    for (int i = 0; i < 6; ++i) dl->AddLine(ImVec2(left + i * dx, top), ImVec2(left + i * dx, top + gh), P.textDim, 1.2f);
    for (int i = 0; i < 6; ++i) {
        const float x = left + i * dx;
        if (f[i] < 0) {
            const float r = 4.f * s;
            dl->AddLine(ImVec2(x - r, top - 13.f * s - r), ImVec2(x + r, top - 13.f * s + r), P.red, 2.f);
            dl->AddLine(ImVec2(x - r, top - 13.f * s + r), ImVec2(x + r, top - 13.f * s - r), P.red, 2.f);
        } else if (f[i] == 0) {
            dl->AddCircle(ImVec2(x, top - 13.f * s), 4.5f * s, P.text, 16, 1.6f);
        } else {
            const float y = top + (f[i] - first + 0.5f) * dy;
            dl->AddCircleFilled(ImVec2(x, y), std::min(dx, dy) * 0.32f, stringColor(5 - i), 20);
        }
    }
}

void Fretboard(ImDrawList* dl, ImVec2 pos, ImVec2 size, int firstFret, int lastFret, const FretMark* marks, int n) {
    auto row = [](int st) { return stringRow(st); };
    const float s = S();
    const int nf = std::max(1, lastFret - firstFret + 1);
    const float labelW = 22.f * s;
    const float x0 = pos.x + labelW, x1 = pos.x + size.x - 4.f * s;
    const float y0 = pos.y + 4.f * s, y1 = pos.y + size.y - ImGui::GetFontSize() - 2.f * s;
    const float fw = (x1 - x0) / nf, sh = (y1 - y0) / 5.f;
    dl->AddRectFilled(ImVec2(x0, y0 - 4.f * s), ImVec2(x1, y1 + 4.f * s), IM_COL32(58, 42, 30, 255), 4.f);
    // Fret position markers
    for (int f = firstFret; f <= lastFret; ++f) {
        float cx = x0 + (f - firstFret + 0.5f) * fw;
        if (f == 3 || f == 5 || f == 7 || f == 9 || f == 15 || f == 17)
            dl->AddCircleFilled(ImVec2(cx, (y0 + y1) * 0.5f), 4.f * s, IM_COL32(200, 190, 170, 120));
        if (f == 12) {
            dl->AddCircleFilled(ImVec2(cx, y0 + sh * 1.5f), 4.f * s, IM_COL32(200, 190, 170, 120));
            dl->AddCircleFilled(ImVec2(cx, y0 + sh * 3.5f), 4.f * s, IM_COL32(200, 190, 170, 120));
        }
        char b[16];
        std::snprintf(b, sizeof b, "%d", f);
        dl->AddText(ImVec2(cx - TextWidth(b) * 0.5f, y1 + 5.f * s), P.textDim, b);
    }
    for (int f = 0; f <= nf; ++f) {
        float x = x0 + f * fw;
        bool nut = (firstFret + f == 1) && f == 0;
        dl->AddLine(ImVec2(x, y0 - 4.f * s), ImVec2(x, y1 + 4.f * s), nut ? IM_COL32(230, 225, 210, 255) : IM_COL32(170, 170, 175, 255),
                    nut ? 4.f * s : 1.5f);
    }
    const float labelSize = std::min(ImGui::GetFontSize(), sh * 1.05f);  // shrink labels when strings are close together
    for (int st = 0; st < 6; ++st) {
        float y = y0 + row(st) * sh;  // high e on top
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), IM_COL32(200, 200, 205, 200), 1.f + st * 0.35f * s);
        if (labelSize >= 7.f) dl->AddText(nullptr, labelSize, ImVec2(pos.x + 4.f * s, y - labelSize * 0.5f), stringColor(st), stringLabel(st));
    }
    for (int i = 0; i < n; ++i) {
        const FretMark& m = marks[i];
        if (m.string < 0 || m.string > 5) continue;
        float y = y0 + row(m.string) * sh;
        float x;
        if (m.fret == 0) x = x0 - 10.f * s;
        else if (m.fret < firstFret || m.fret > lastFret) continue;
        else x = x0 + (m.fret - firstFret + 0.5f) * fw;
        float r = std::min(sh * 0.48f, 11.f * s);
        if (m.fret == 0) dl->AddCircle(ImVec2(x, y), r * 0.8f, m.col, 20, 2.5f);
        else dl->AddCircleFilled(ImVec2(x, y), r, m.col, 20);
        if (m.label && m.fret > 0) {
            float tw = TextWidth(m.label);
            dl->AddText(ImVec2(x - tw * 0.5f, y - ImGui::GetFontSize() * 0.5f), IM_COL32(20, 20, 20, 255), m.label);
        }
    }
}

void SameLineIfFits(float w) {
    const float lastX2 = ImGui::GetItemRectMax().x;
    const float maxX = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (lastX2 + ImGui::GetStyle().ItemSpacing.x + w <= maxX) ImGui::SameLine();
}

void HelpTip(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

bool PercentSlider(const char* label, float* v) {
    float pct = *v * 100.f;
    if (!ImGui::SliderFloat(label, &pct, 0.f, 100.f, "%.0f%%")) return false;
    *v = std::clamp(pct, 0.f, 100.f) / 100.f;
    return true;
}

void SectionTitle(const char* text, ImU32 col) {
    ImGui::PushFont(boldFont(), 0.f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col ? col : P.accent2));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

}  // namespace gs::ui
