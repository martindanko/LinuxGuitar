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
float Board::spread(float x) const { return 1.f + taper * std::clamp((x - bx0) / std::max(1.f, bx1 - bx0), 0.f, 1.f); }
float Board::strY(int st) const { return by0 + stringRow(st) * sh; }
float Board::strY(int st, float x) const {
    const float mid = 0.5f * (by0 + by1);
    return mid + (strY(st) - mid) * spread(x);
}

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
    const float wy0 = b.by0 - b.sh * 0.14f, wy1 = b.by1 + b.sh * 0.25f;  // a narrow margin past the outer strings (less on top: the thin e looks further in)
    const float wx0 = b.first == 1 ? b.bx0 : b.bx0 - (b.wireX(b.first) - b.wireX(b.first - 1)) * 0.15f;
    const float midY = 0.5f * (wy0 + wy1);
    auto topY = [&](float x) { return midY + (wy0 - midY) * b.spread(x); };
    auto botY = [&](float x) { return midY + (wy1 - midY) * b.spread(x); };
    auto quad = [&](ImVec2 a, ImVec2 bb, ImVec2 c, ImVec2 d, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 cd) {  // a b top, d c bottom
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        dl->PrimReserve(6, 4);
        const ImDrawIdx i0 = (ImDrawIdx)dl->_VtxCurrentIdx;
        dl->PrimWriteIdx(i0); dl->PrimWriteIdx(i0 + 1); dl->PrimWriteIdx(i0 + 2);
        dl->PrimWriteIdx(i0); dl->PrimWriteIdx(i0 + 2); dl->PrimWriteIdx(i0 + 3);
        dl->PrimWriteVtx(a, uv, ca); dl->PrimWriteVtx(bb, uv, cb); dl->PrimWriteVtx(c, uv, cc); dl->PrimWriteVtx(d, uv, cd);
    };
    const ImU32 sh0 = IM_COL32(0, 0, 0, 90);
    quad(ImVec2(wx0 + 3 * s, topY(wx0) + 6 * s), ImVec2(b.bx1 + 3 * s, topY(b.bx1) + 6 * s), ImVec2(b.bx1 + 3 * s, botY(b.bx1) + 8 * s),
         ImVec2(wx0 + 3 * s, botY(wx0) + 8 * s), sh0, sh0, sh0, sh0);  // shadow
    quad(ImVec2(wx0, topY(wx0)), ImVec2(b.bx1, topY(b.bx1)), ImVec2(b.bx1, midY), ImVec2(wx0, midY), IM_COL32(86, 54, 36, 255),
         IM_COL32(80, 50, 33, 255), IM_COL32(68, 42, 28, 255), IM_COL32(72, 45, 30, 255));
    quad(ImVec2(wx0, midY), ImVec2(b.bx1, midY), ImVec2(b.bx1, botY(b.bx1)), ImVec2(wx0, botY(wx0)), IM_COL32(72, 45, 30, 255),
         IM_COL32(68, 42, 28, 255), IM_COL32(50, 31, 21, 255), IM_COL32(54, 34, 23, 255));
    // The quads have hard edges; smooth the sloping top and bottom with anti-aliased lines along them
    dl->AddLine(ImVec2(wx0 + 3 * s, botY(wx0) + 8 * s), ImVec2(b.bx1 + 3 * s, botY(b.bx1) + 8 * s), sh0, 1.5f * s);
    dl->AddLine(ImVec2(wx0, topY(wx0) + 0.5f * s), ImVec2(b.bx1, topY(b.bx1) + 0.5f * s), IM_COL32(84, 53, 35, 255), 1.2f * s);
    dl->AddLine(ImVec2(wx0, botY(wx0) - 0.5f * s), ImVec2(b.bx1, botY(b.bx1) - 0.5f * s), IM_COL32(52, 32, 22, 255), 1.2f * s);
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
                pts[k] = ImVec2(x, midY + (y - midY) * b.spread(x) + amp * std::sin(ph + x * freq / s));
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
        if (fretMarker(f)) pearl(ImVec2(cx, midY));
        if (f == 12 || f == 24) {
            pearl(ImVec2(cx, midY - b.sh * b.spread(cx)));
            pearl(ImVec2(cx, midY + b.sh * b.spread(cx)));
        }
        char num[8];
        std::snprintf(num, sizeof num, "%d", f);
        const ImU32 nc = (f >= 0 && f < 32 && hot[f]) ? P.yellow : P.textDim;
        const float fs = std::min(16 * s, 0.6f * (b.wireX(f) - b.wireX(f - 1)));  // smaller where the frets are narrow
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, num);
        dl->AddText(boldFont(), fs, ImVec2(cx - ts.x * 0.5f, botY(b.bx1) + 8 * s), nc, num);
    }
    for (int f = 0; f <= (b.last - b.first + 1); ++f) {
        const float x = b.wireX(b.first - 1 + f);
        if (f == 0 && b.first == 1) {  // the bone nut, a little proud of the board
            const float nw = 9 * s;
            dl->AddRectFilled(ImVec2(x - nw + 2 * s, topY(x) - 2 * s), ImVec2(x + 4 * s, botY(x) + 4 * s), IM_COL32(0, 0, 0, 90), 2 * s);
            dl->AddRectFilledMultiColor(ImVec2(x - nw, topY(x) - 3 * s), ImVec2(x, botY(x) + 3 * s), IM_COL32(214, 204, 180, 255), IM_COL32(246, 240, 224, 255),
                                        IM_COL32(236, 228, 208, 255), IM_COL32(200, 190, 166, 255));
            dl->AddLine(ImVec2(x, topY(x) - 3 * s), ImVec2(x, botY(x) + 3 * s), IM_COL32(255, 252, 244, 200), 1.2f * s);
            continue;
        }
        // nickel fret wire: a shadow on the wood, the crown, and a bright line where the light catches it
        dl->AddLine(ImVec2(x + 2.2f * s, topY(x)), ImVec2(x + 2.2f * s, botY(x)), IM_COL32(0, 0, 0, 80), 2.5f * s);
        dl->AddLine(ImVec2(x, topY(x) + 0.5f * s), ImVec2(x, botY(x) - 0.5f * s), IM_COL32(150, 152, 160, 255), 3.6f * s);
        dl->AddLine(ImVec2(x - 0.6f * s, topY(x) + 0.5f * s), ImVec2(x - 0.6f * s, botY(x) - 0.5f * s), IM_COL32(236, 238, 244, 230), 1.2f * s);
    }
    for (int st = 0; st < 6; ++st) {  // strings: plain steel (e B G) or wound (D A E), tinted in their colour, dimmed if unused
        const float y = b.strY(st, b.bx0 - b.openW), y1 = b.strY(st, b.bx1), k = 1.f - 0.65f * dim[st];
        const ImU32 c = stringColor(st);
        const bool wound = st >= 3;
        const float w = std::max(1.6f + st * 0.55f, b.sh * (0.03f + st * 0.008f) / s) * s, x0 = b.bx0 - b.openW, x1 = b.bx1;
        dl->AddLine(ImVec2(x0, y + w * 0.9f + 1.5f * s), ImVec2(x1, y1 + w * 0.9f + 1.5f * s), IM_COL32(0, 0, 0, (int)(110 * k)), w);  // shadow
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y1), withAlpha(c, 0.30f * k), w + 4 * s);                                   // colour glow
        const ImU32 metal = wound ? IM_COL32(196, 178, 150, 255) : IM_COL32(206, 208, 216, 255);
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y1), withAlpha(metal, 0.95f * k), w);
        dl->AddLine(ImVec2(x0, y - w * 0.25f), ImVec2(x1, y1 - w * 0.25f), withAlpha(IM_COL32(255, 255, 255, 255), 0.55f * k), std::max(1.f, w * 0.3f));
        if (wound) {  // the winding: fine slanted ridges
            const float step = 2.6f * s;
            for (float x = x0; x < x1; x += step) {
                const float yx = y + (y1 - y) * (x - x0) / (x1 - x0);
                dl->AddLine(ImVec2(x, yx - w * 0.5f), ImVec2(x + w * 0.35f, yx + w * 0.5f), IM_COL32(60, 50, 40, (int)(70 * k)), 0.9f * s);
            }
        }
        dl->AddText(boldFont(), 17 * s, ImVec2(labelX, y - 9 * s), withAlpha(c, 0.4f + 0.6f * k), stringLabel(st));
    }

}

}  // namespace gs::ui
