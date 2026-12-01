// The shared fretboard drawing (see FretboardDraw.h)
#include "ui/FretboardDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs::ui {

namespace {
bool fretMarker(int f) { return f == 3 || f == 5 || f == 7 || f == 9 || f == 15 || f == 17 || f == 19 || f == 21; }
}  // namespace

float Board::wireX(int n) const {
    const float g0 = std::pow(2.f, -(first - 1) / 12.f), g1 = std::pow(2.f, -last / 12.f);
    return bx0 + (bx1 - bx0) * (g0 - std::pow(2.f, -n / 12.f)) / (g0 - g1);
}
float Board::fretX(int f) const { return f == 0 ? bx0 - openW * 0.55f : 0.5f * (wireX(f - 1) + wireX(f)); }
float Board::strY(int st) const { return by0 + stringRow(st) * sh; }

Board makeBoard(float x0, float x1, float y0, float y1, int first, int last) {
    const float s = S();
    Board b;
    b.openW = 34 * s;
    b.bx0 = x0 + 30 * s + b.openW;
    b.bx1 = x1;
    b.by0 = y0;
    b.by1 = y1;
    b.sh = (y1 - y0) / 5.f;
    b.first = first;
    b.last = last;
    return b;
}

void drawBoard(ImDrawList* dl, const Board& b, const float dim[6], const bool hot[32], float labelX) {
    const float s = S();
    // ---- the board: rosewood with grain (no binding: its lines looked like strings), pearl inlays, shaded nickel frets, a bone nut
    const float wy0 = b.by0 - b.sh * 0.5f, wy1 = b.by1 + b.sh * 0.5f;
    const float wx0 = b.first == 1 ? b.bx0 : b.bx0 - (b.wireX(b.first) - b.wireX(b.first - 1)) * 0.15f;
    dl->AddRectFilled(ImVec2(wx0 + 3 * s, wy0 + 6 * s), ImVec2(b.bx1 + 3 * s, wy1 + 8 * s), IM_COL32(0, 0, 0, 90), 6 * s);  // shadow
    dl->AddRectFilledMultiColor(ImVec2(wx0, wy0), ImVec2(b.bx1, (wy0 + wy1) * 0.5f), IM_COL32(86, 54, 36, 255), IM_COL32(80, 50, 33, 255),
                                IM_COL32(68, 42, 28, 255), IM_COL32(72, 45, 30, 255));
    dl->AddRectFilledMultiColor(ImVec2(wx0, (wy0 + wy1) * 0.5f), ImVec2(b.bx1, wy1), IM_COL32(72, 45, 30, 255), IM_COL32(68, 42, 28, 255),
                                IM_COL32(50, 31, 21, 255), IM_COL32(54, 34, 23, 255));
    {  // grain: thin wavy streaks, the same every frame
        unsigned h = 2166136261u;
        auto rnd = [&]() {
            h = (h ^ 0x9e3779b9u) * 16777619u;
            h ^= h >> 13;
            return (h & 0xffff) / 65535.f;
        };
        const int streaks = (int)((wy1 - wy0) / (3.2f * s));
        ImVec2 pts[64];
        for (int i = 0; i < streaks; ++i) {
            const float y = wy0 + (i + rnd()) * (wy1 - wy0) / streaks, amp = (0.6f + 1.6f * rnd()) * s, ph = rnd() * 6.28f,
                        freq = 0.004f + 0.01f * rnd();
            const int n = 48;
            for (int k = 0; k < n; ++k) {
                const float x = wx0 + (b.bx1 - wx0) * k / (n - 1);
                pts[k] = ImVec2(x, y + amp * std::sin(ph + x * freq / s));
            }
            const bool dark = rnd() < 0.6f;
            dl->AddPolyline(pts, n, dark ? IM_COL32(24, 14, 9, (int)(30 + 40 * rnd())) : IM_COL32(150, 100, 70, (int)(12 + 18 * rnd())), 0,
                            (0.6f + 1.4f * rnd()) * s);
        }
    }

    auto pearl = [&](ImVec2 c) {  // a mother-of-pearl dot
        const float r = std::min(7.5f * s, b.sh * 0.2f);
        dl->AddCircleFilled(ImVec2(c.x + 0.8f * s, c.y + 1.2f * s), r, IM_COL32(0, 0, 0, 80), 24);
        dl->AddCircleFilled(c, r, IM_COL32(228, 222, 208, 235), 24);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.25f, c.y - r * 0.25f), r * 0.6f, IM_COL32(250, 248, 255, 150), 20);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.2f, c.y + r * 0.1f), r * 0.35f, IM_COL32(200, 215, 235, 90), 16);
    };
    for (int f = b.first; f <= b.last; ++f) {
        const float cx = b.fretX(f);
        if (fretMarker(f)) pearl(ImVec2(cx, (b.by0 + b.by1) * 0.5f));
        if (f == 12 || f == 24) {
            pearl(ImVec2(cx, b.by0 + b.sh * 1.5f));
            pearl(ImVec2(cx, b.by0 + b.sh * 3.5f));
        }
        char b[8];
        std::snprintf(b, sizeof b, "%d", f);
        const ImU32 nc = (f >= 0 && f < 32 && hot[f]) ? P.yellow : P.textDim;
        const ImVec2 ts = boldFont()->CalcTextSizeA(16 * s, FLT_MAX, 0, b);
        dl->AddText(boldFont(), 16 * s, ImVec2(cx - ts.x * 0.5f, wy1 + 8 * s), nc, b);
    }
    for (int f = 0; f <= (b.last - b.first + 1); ++f) {
        const float x = b.wireX(b.first - 1 + f);
        if (f == 0 && b.first == 1) {  // the bone nut, a little proud of the board
            const float nw = 9 * s;
            dl->AddRectFilled(ImVec2(x - nw + 2 * s, wy0 - 2 * s), ImVec2(x + 4 * s, wy1 + 4 * s), IM_COL32(0, 0, 0, 90), 2 * s);
            dl->AddRectFilledMultiColor(ImVec2(x - nw, wy0 - 3 * s), ImVec2(x, wy1 + 3 * s), IM_COL32(214, 204, 180, 255), IM_COL32(246, 240, 224, 255),
                                        IM_COL32(236, 228, 208, 255), IM_COL32(200, 190, 166, 255));
            dl->AddLine(ImVec2(x, wy0 - 3 * s), ImVec2(x, wy1 + 3 * s), IM_COL32(255, 252, 244, 200), 1.2f * s);
            continue;
        }
        // nickel fret wire: a shadow on the wood, the crown, and a bright line where the light catches it
        dl->AddLine(ImVec2(x + 2.2f * s, wy0), ImVec2(x + 2.2f * s, wy1), IM_COL32(0, 0, 0, 80), 2.5f * s);
        dl->AddLine(ImVec2(x, wy0 - 1 * s), ImVec2(x, wy1 + 1 * s), IM_COL32(150, 152, 160, 255), 3.6f * s);
        dl->AddLine(ImVec2(x - 0.6f * s, wy0 - 1 * s), ImVec2(x - 0.6f * s, wy1 + 1 * s), IM_COL32(236, 238, 244, 230), 1.2f * s);
    }
    for (int st = 0; st < 6; ++st) {  // strings: plain steel (e B G) or wound (D A E), tinted in their colour, dimmed if unused
        const float y = b.strY(st), k = 1.f - 0.65f * dim[st];
        const ImU32 c = stringColor(st);
        const bool wound = st >= 3;
        const float w = std::max(1.6f + st * 0.55f, b.sh * (0.03f + st * 0.008f) / s) * s, x0 = b.bx0 - b.openW, x1 = b.bx1;
        dl->AddLine(ImVec2(x0, y + w * 0.9f + 1.5f * s), ImVec2(x1, y + w * 0.9f + 1.5f * s), IM_COL32(0, 0, 0, (int)(110 * k)), w);  // shadow
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), withAlpha(c, 0.30f * k), w + 4 * s);                                   // colour glow
        const ImU32 metal = wound ? IM_COL32(196, 178, 150, 255) : IM_COL32(206, 208, 216, 255);
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), withAlpha(metal, 0.95f * k), w);
        dl->AddLine(ImVec2(x0, y - w * 0.25f), ImVec2(x1, y - w * 0.25f), withAlpha(IM_COL32(255, 255, 255, 255), 0.55f * k), std::max(1.f, w * 0.3f));
        if (wound) {  // the winding: fine slanted ridges
            const float step = 2.6f * s;
            for (float x = x0; x < x1; x += step)
                dl->AddLine(ImVec2(x, y - w * 0.5f), ImVec2(x + w * 0.35f, y + w * 0.5f), IM_COL32(60, 50, 40, (int)(70 * k)), 0.9f * s);
        }
        dl->AddText(boldFont(), 17 * s, ImVec2(labelX, y - 9 * s), withAlpha(c, 0.4f + 0.6f * k), stringLabel(st));
    }

}

}  // namespace gs::ui
