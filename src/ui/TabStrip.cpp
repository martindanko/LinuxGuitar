#include "ui/TabStrip.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>

#include "ui/Theme.h"

namespace gs::ui {

void drawTabStrip(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const std::vector<TabColumn>& cols, const TabStripView& v) {
    const float s = S();
    const int shown = std::max(1, v.bars);
    const float x0 = p0.x + 30 * s, x1 = p1.x - 8 * s, ty0 = p0.y + 14 * s, ty1 = p1.y - 22 * s;
    auto ty = [&](int stg) { return ty0 + stg * (ty1 - ty0) / 5.f; };
    const float bw = (x1 - x0) / shown;
    auto colX = [&](const TabColumn& c) { return x0 + (c.bar - v.firstBar) * bw + bw * (0.04f + 0.9f * c.at); };
    auto visible = [&](const TabColumn& c) { return c.bar >= v.firstBar && c.bar < v.firstBar + shown; };
    dl->AddRectFilled(ImVec2(x0 - 8 * s, p0.y + 2 * s), ImVec2(x1 + 4 * s, ty1 + 11 * s), IM_COL32(26, 28, 33, 255), 6 * s);
    for (int stg = 0; stg < 6; ++stg) {
        dl->AddLine(ImVec2(x0, ty(stg)), ImVec2(x1, ty(stg)), withAlpha(stringColor(stg), 0.55f), (1.f + 0.25f * stg) * s);
        dl->AddText(boldFont(), 13 * s, ImVec2(p0.x + 6 * s, ty(stg) - 7 * s), stringColor(stg), stringLabel(stg));
    }
    for (int b = 0; b <= shown; ++b) {
        const float x = x0 + b * bw;
        dl->AddLine(ImVec2(x, ty0), ImVec2(x, ty1), IM_COL32(107, 111, 120, 255), (b == 0 || b == shown ? 2.f : 1.2f) * s);
        if (b < shown) {
            char n[16];
            std::snprintf(n, sizeof n, "%d", v.firstBar + b + 1);
            dl->AddText(boldFont(), 15 * s, ImVec2(x + 4 * s, ty1 + 9 * s), IM_COL32(178, 182, 192, 255), n);
        }
    }
    const float fsz = std::min(19 * s, (ty1 - ty0) / 5.f * 0.8f);  // as big as the string spacing allows
    for (int i = 0; i < (int)cols.size(); ++i) {
        const TabColumn& c = cols[i];
        if (!visible(c) || c.notes.empty()) continue;
        const float x = colX(c);
        const bool done = v.cur >= 0 && i < v.cur, now = i == v.cur;
        if (now) dl->AddRectFilled(ImVec2(x - 16 * s, ty0 - 8 * s), ImVec2(x + 16 * s, ty1 + 8 * s), IM_COL32(255, 255, 255, 16), 5 * s);
        for (const TabChip& n : c.notes) {
            const float y = ty(n.string);
            char t[16];
            std::snprintf(t, sizeof t, n.dead ? "x" : "%d", n.fret);
            const ImVec2 ts = boldFont()->CalcTextSizeA(fsz, FLT_MAX, 0, t);
            const float w = std::max(ts.x, fsz * 0.6f) + 8 * s, h = fsz + 3 * s;
            const ImU32 col = v.numbers ? n.col : IM_COL32(150, 154, 164, 255);
            dl->AddRectFilled(ImVec2(x - w * 0.5f, y - h * 0.5f), ImVec2(x + w * 0.5f, y + h * 0.5f), withAlpha(col, done ? 0.35f : now ? 1.f : 0.85f), 5 * s);
            if (now) dl->AddRect(ImVec2(x - w * 0.5f, y - h * 0.5f), ImVec2(x + w * 0.5f, y + h * 0.5f), IM_COL32(255, 255, 255, 230), 5 * s, 0, 2 * s);
            if (v.numbers) dl->AddText(boldFont(), fsz, ImVec2(x - ts.x * 0.5f, y - ts.y * 0.5f), IM_COL32(21, 22, 26, done ? 150 : 255), t);
        }
    }
    for (auto [a, b] : v.groups) {  // brackets over groups in one bar
        if (a < 0 || b >= (int)cols.size() || !visible(cols[a]) || cols[a].bar != cols[b].bar) continue;
        const float xa = colX(cols[a]), xb = colX(cols[b]), yb = ty0 - 9 * s;
        const ImU32 gc = IM_COL32(150, 154, 164, 160);
        dl->AddLine(ImVec2(xa, yb + 3 * s), ImVec2(xa, yb), gc, 1 * s);
        dl->AddLine(ImVec2(xa, yb), ImVec2(xb, yb), gc, 1 * s);
        dl->AddLine(ImVec2(xb, yb), ImVec2(xb, yb + 3 * s), gc, 1 * s);
    }
    if (v.playhead >= v.firstBar && v.playhead < v.firstBar + shown) {
        const int b = (int)v.playhead;
        const float x = x0 + (b - v.firstBar) * bw + bw * (0.04f + 0.9f * (v.playhead - b));
        dl->AddLine(ImVec2(x, ty0 - 6 * s), ImVec2(x, ty1 + 6 * s), withAlpha(P.accent, 0.8f), 2 * s);
    }
}

int drawTabPage(const char* id, ImVec2 size, const std::vector<TabColumn>& cols, const TabStripView& v, TabPage& pg,
                const std::vector<std::string>* barNames) {
    const float s = S();
    const int per = 4, total = std::max(1, v.totalBars), rows = (total + per - 1) / per;
    const float rowH = std::clamp(size.y / 3.2f, 130 * s, 190 * s), gap = 12 * s;
    int clicked = -1;
    ImGui::BeginChild(id, size, ImGuiChildFlags_None);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(w, rows * (rowH + gap) + gap));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Keep the bar being played in view when it changes (scrolling by hand is left alone until then)
    const int curRow = v.curBar / per;
    if (v.curBar != pg.lastBar) {
        pg.lastBar = v.curBar;
        const float top = gap + curRow * (rowH + gap), sy = ImGui::GetScrollY(), wh = ImGui::GetWindowHeight();
        if (top < sy || top + rowH > sy + wh) ImGui::SetScrollY(std::max(0.f, top - (rowH + gap) * 0.5f));
    }
    const float viewTop = ImGui::GetWindowPos().y, viewBot = viewTop + ImGui::GetWindowHeight();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool hovered = ImGui::IsWindowHovered();
    for (int r = 0; r < rows; ++r) {
        const float y = o.y + gap + r * (rowH + gap);
        if (y + rowH < viewTop || y > viewBot) continue;  // off screen
        const int n = std::min(per, total - r * per);
        TabStripView rv = v;
        rv.firstBar = r * per;
        rv.bars = n;
        const float rw = 38 * s + (w - 42 * s) * n / per;  // a short last row keeps the bar widths of the others
        const ImVec2 a(o.x, y), b(o.x + rw, y + rowH);
        drawTabStrip(dl, a, b, cols, rv);
        const float x0 = a.x + 30 * s, x1 = b.x - 8 * s, bw = (x1 - x0) / n;
        for (int k = 0; k < n; ++k) {
            const int bar = r * per + k;
            const float bx = x0 + k * bw;
            if (bar == v.curBar)
                dl->AddRect(ImVec2(bx + 2 * s, y + 2 * s), ImVec2(bx + bw - 2 * s, b.y - 2 * s), withAlpha(P.accent, 0.45f), 6 * s, 0, 1.5f * s);
            if (barNames && bar < (int)barNames->size() && !(*barNames)[bar].empty())
                dl->AddText(boldFont(), 13 * s, ImVec2(bx + 26 * s, b.y - 12 * s), IM_COL32(200, 202, 210, 255), (*barNames)[bar].c_str());
            const bool over = hovered && mouse.x >= bx && mouse.x < bx + bw && mouse.y >= y && mouse.y < b.y;
            if (over) {
                dl->AddRectFilled(ImVec2(bx + 2 * s, y + 2 * s), ImVec2(bx + bw - 2 * s, b.y - 2 * s), IM_COL32(255, 255, 255, 10), 6 * s);
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (ImGui::IsMouseClicked(0)) clicked = bar;
            }
        }
    }
    ImGui::EndChild();
    return clicked;
}

}  // namespace gs::ui
