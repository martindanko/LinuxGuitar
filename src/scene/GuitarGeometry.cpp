#include "scene/GuitarGeometry.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace gs::scene {

namespace {

constexpr float kPi = 3.14159265f;

float lerp(float a, float b, float t) { return a + (b - a) * t; }
float halfScale(const GuitarSpec& g, float z) { return std::max(0.f, z) / (g.scaleLength * 0.5f); }  // 0 at the nut, 1 at fret 12

uint32_t add(Mesh& m, glm::vec3 p, glm::vec3 n, glm::vec2 uv) {
    m.vertices.push_back({p, glm::normalize(n), uv});
    return (uint32_t)m.vertices.size() - 1;
}
void tri(Mesh& m, uint32_t a, uint32_t b, uint32_t c) { m.indices.insert(m.indices.end(), {a, b, c}); }
void quad(Mesh& m, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    tri(m, a, b, c);
    tri(m, a, c, d);
}
// Grid of (rows + 1) x (cols + 1) vertices already added from `base`, row by row
void grid(Mesh& m, uint32_t base, int rows, int cols) {
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            const uint32_t a = base + r * (cols + 1) + c;
            quad(m, a, a + 1, a + cols + 2, a + cols + 1);
        }
}

}  // namespace

float fretZ(const GuitarSpec& g, float n) { return g.scaleLength * (1.f - std::pow(2.f, -n / 12.f)); }
float boardEndZ(const GuitarSpec& g) { return fretZ(g, (float)g.frets) + g.boardOverhang; }
float boardHalfWidth(const GuitarSpec& g, float z) { return 0.5f * lerp(g.boardWidthNut, g.boardWidth12, halfScale(g, z)); }
float boardDrop(const GuitarSpec& g, float x) { return x * x / (2.f * g.boardRadius); }
float stringX(const GuitarSpec& g, int string, float z) {
    const float spread = lerp(g.stringSpreadNut, g.stringSpreadBridge, std::max(0.f, z) / g.scaleLength);
    return (2.5f - (float)std::clamp(string, 0, 5)) / 5.f * spread;
}
float stringY(const GuitarSpec& g, int string, float z) {
    const int s = std::clamp(string, 0, 5);
    const float bottom = lerp(g.nutSlot, g.fretHeight + g.action12, halfScale(g, z));  // a straight line from the nut
    return bottom + g.gauge[s] * 0.5f - boardDrop(g, stringX(g, s, z));                 // over the curved face
}
bool isWound(int string) { return string >= 3; }

glm::vec3 getNotePosition(const GuitarSpec& g, int string, int fret) {
    const int s = std::clamp(string, 0, 5);
    const float z = fret <= 0 ? 0.8f : fretZ(g, fret - 1.f) + 0.7f * (fretZ(g, (float)fret) - fretZ(g, fret - 1.f));
    return {stringX(g, s, z), stringY(g, s, z) + g.gauge[s] * 0.5f + 0.06f, z};
}

Mesh makeFretboard(const GuitarSpec& g) {
    Mesh m;
    const float z0 = 0.f, z1 = boardEndZ(g);
    const int nx = 24, nz = 16;
    // Face: curved to the fretboard's radius
    uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= nz; ++iz) {
        const float z = lerp(z0, z1, (float)iz / nz);
        for (int ix = 0; ix <= nx; ++ix) {
            const float t = -1.f + 2.f * ix / nx;
            const float x = t * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {x / g.boardRadius, 1.f, 0.f}, {t, z});
        }
    }
    grid(m, base, nz, nx);
    // Edges (the taper tilts them slightly)
    const float taper = 0.5f * (g.boardWidth12 - g.boardWidthNut) / (g.scaleLength * 0.5f);
    for (float side : {-1.f, 1.f}) {
        base = (uint32_t)m.vertices.size();
        for (int iz = 0; iz <= nz; ++iz) {
            const float z = lerp(z0, z1, (float)iz / nz);
            const float x = side * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {side, 0.f, -taper}, {z, 0.f});
            add(m, {x, -g.boardThickness, z}, {side, 0.f, -taper}, {z, 1.f});
        }
        grid(m, base, nz, 1);
    }
    // Ends
    for (float z : {z0, z1}) {
        base = (uint32_t)m.vertices.size();
        for (int ix = 0; ix <= nx; ++ix) {
            const float x = (-1.f + 2.f * ix / nx) * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {0.f, 0.f, z == z0 ? -1.f : 1.f}, {x, 0.f});
            add(m, {x, -g.boardThickness, z}, {0.f, 0.f, z == z0 ? -1.f : 1.f}, {x, 1.f});
        }
        for (int ix = 0; ix < nx; ++ix) {
            const uint32_t a = base + ix * 2;
            quad(m, a, a + 2, a + 3, a + 1);
        }
    }
    return m;
}

Mesh makeNeck(const GuitarSpec& g) {
    Mesh m;
    const float zA = -g.nutLength - 1.5f, zB = boardEndZ(g);
    const int nTheta = 24, nz = 16;
    auto halfW = [&](float z) { return boardHalfWidth(g, std::max(0.f, z)); };
    auto depth = [&](float z) { return lerp(g.neckDepthNut, g.neckDepth12, halfScale(g, z)); };
    // Rounded back: half an ellipse under the fretboard
    uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= nz; ++iz) {
        const float z = lerp(zA, zB, (float)iz / nz);
        const float a = halfW(z), b = depth(z);
        for (int it = 0; it <= nTheta; ++it) {
            const float th = kPi * it / nTheta;
            add(m, {a * std::cos(th), -g.boardThickness - b * std::sin(th), z}, {std::cos(th) / a, -std::sin(th) / b, 0.f},
                {(float)it / nTheta, z});
        }
    }
    grid(m, base, nz, nTheta);
    // Flat top where there is no fretboard (behind the nut)
    {
        const float a = halfW(0.f), y = -g.boardThickness;
        const uint32_t p0 = add(m, {-a, y, zA}, {0, 1, 0}, {0, 0}), p1 = add(m, {a, y, zA}, {0, 1, 0}, {1, 0});
        const uint32_t p2 = add(m, {a, y, -g.nutLength}, {0, 1, 0}, {1, 1}), p3 = add(m, {-a, y, -g.nutLength}, {0, 1, 0}, {0, 1});
        quad(m, p0, p1, p2, p3);
    }
    // Ends
    for (float z : {zA, zB}) {
        const float a = halfW(z), b = depth(z), nzz = z == zA ? -1.f : 1.f;
        const uint32_t c = add(m, {0.f, -g.boardThickness - b * 0.4f, z}, {0, 0, nzz}, {0.5f, 0.5f});
        uint32_t prev = 0;
        for (int it = 0; it <= nTheta; ++it) {
            const float th = kPi * it / nTheta;
            const uint32_t v = add(m, {a * std::cos(th), -g.boardThickness - b * std::sin(th), z}, {0, 0, nzz}, {0, 0});
            if (it > 0) tri(m, c, prev, v);
            prev = v;
        }
        const uint32_t l = add(m, {-a, -g.boardThickness, z}, {0, 0, nzz}, {0, 0}), r = add(m, {a, -g.boardThickness, z}, {0, 0, nzz}, {0, 0});
        tri(m, c, l, r);
    }
    return m;
}

Mesh makeNut(const GuitarSpec& g) {
    Mesh m;
    const float a = boardHalfWidth(g, 0.f) + 0.03f;
    const glm::vec3 lo(-a, -g.boardThickness, -g.nutLength), hi(a, g.nutHeight, 0.f);
    auto face = [&](glm::vec3 n, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3) {
        quad(m, add(m, p0, n, {0, 0}), add(m, p1, n, {1, 0}), add(m, p2, n, {1, 1}), add(m, p3, n, {0, 1}));
    };
    face({0, 1, 0}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});  // top
    face({0, 0, 1}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});  // toward the frets
    face({0, 0, -1}, {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}); // toward the headstock
    face({-1, 0, 0}, {lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}); // bass end
    face({1, 0, 0}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z});  // treble end
    return m;
}

Mesh makeUnitFret(int profileSegments, int lengthSegments) {
    Mesh m;
    const uint32_t base = (uint32_t)m.vertices.size();
    for (int ix = 0; ix <= lengthSegments; ++ix) {
        const float x = -1.f + 2.f * ix / lengthSegments;
        const float ax = std::fabs(x);
        // Fret ends are filed round: the crown shrinks to nothing over the last few percent
        const float e = ax < 0.95f ? 1.f : std::sqrt(std::max(0.f, 1.f - ((ax - 0.95f) / 0.05f) * ((ax - 0.95f) / 0.05f)));
        for (int ip = 0; ip <= profileSegments; ++ip) {
            const float ph = kPi * ip / profileSegments;
            const float y = std::sin(ph) * e, z = std::cos(ph) * (0.6f + 0.4f * e);
            add(m, {x, y, z}, {(x < 0 ? -1.f : 1.f) * (1.f - e) * 2.f, std::sin(ph), std::cos(ph)}, {(x + 1.f) * 0.5f, (float)ip / profileSegments});
        }
    }
    grid(m, base, lengthSegments, profileSegments);
    return m;
}

Mesh makeUnitCylinder(int sides) {
    Mesh m;
    const uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= 1; ++iz)
        for (int i = 0; i <= sides; ++i) {
            const float a = 2.f * kPi * i / sides;
            add(m, {std::cos(a), std::sin(a), (float)iz}, {std::cos(a), std::sin(a), 0.f}, {(float)i / sides, (float)iz});
        }
    grid(m, base, 1, sides);
    for (int iz = 0; iz <= 1; ++iz) {  // caps
        const float n = iz ? 1.f : -1.f;
        const uint32_t c = add(m, {0.f, 0.f, (float)iz}, {0, 0, n}, {0.5f, 0.5f});
        uint32_t prev = 0;
        for (int i = 0; i <= sides; ++i) {
            const float a = 2.f * kPi * i / sides;
            const uint32_t v = add(m, {std::cos(a), std::sin(a), (float)iz}, {0, 0, n}, {0, 0});
            if (i > 0) tri(m, c, prev, v);
            prev = v;
        }
    }
    return m;
}

Mesh makeUnitDisc(int sides) {
    Mesh m;
    const uint32_t c = add(m, {0, 0, 0}, {0, 1, 0}, {0.5f, 0.5f});
    uint32_t prev = 0;
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.f * kPi * i / sides;
        const uint32_t v = add(m, {std::cos(a), 0.f, std::sin(a)}, {0, 1, 0}, {0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)});
        if (i > 0) tri(m, c, prev, v);
        prev = v;
    }
    return m;
}

std::vector<Instance> fretInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    for (int n = 1; n <= g.frets; ++n) {
        const float z = fretZ(g, (float)n);
        Instance in;
        in.model = glm::scale(glm::translate(glm::mat4(1.f), {0.f, 0.f, z}), {boardHalfWidth(g, z) - 0.01f, g.fretHeight, g.fretWidth * 0.5f});
        in.params = {0.f, 0.f, 0.f, 1.f};  // follows the fretboard's radius
        out.push_back(in);
    }
    return out;
}

std::vector<Instance> stringInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    const float zEnd = boardEndZ(g) + 2.f;
    for (int s = 0; s < 6; ++s) {
        const glm::vec3 a(stringX(g, s, 0.f), stringY(g, s, 0.f), 0.f), b(stringX(g, s, zEnd), stringY(g, s, zEnd), zEnd);
        const glm::vec3 d = b - a, dn = glm::normalize(d);
        const glm::vec3 x = glm::normalize(glm::cross(glm::vec3(0.f, 1.f, 0.f), dn)), y = glm::cross(dn, x);
        const float r = g.gauge[s] * 0.5f;
        Instance in;
        in.model = glm::mat4(glm::vec4(x * r, 0.f), glm::vec4(y * r, 0.f), glm::vec4(d, 0.f), glm::vec4(a, 1.f));
        const float len = glm::length(d);
        in.params = {isWound(s) ? 1.f : 0.f, isWound(s) ? len * 38.f : 0.f, 0.f, 0.f};  // ~38 windings per cm
        out.push_back(in);
    }
    return out;
}

std::vector<Instance> inlayInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    auto centre = [&](int f) { return 0.5f * (fretZ(g, f - 1.f) + fretZ(g, (float)f)); };
    auto faceDot = [&](float x, float z) {
        Instance in;
        in.model = glm::scale(glm::translate(glm::mat4(1.f), {x, 0.003f, z}), {0.3f, 1.f, 0.3f});
        in.params = {0.f, 0.f, 0.f, 1.f};
        out.push_back(in);
    };
    auto sideDot = [&](float z, float dz) {
        Instance in;
        glm::mat4 t = glm::translate(glm::mat4(1.f), {-boardHalfWidth(g, z) - 0.003f, -g.boardThickness * 0.45f, z + dz});
        t = glm::rotate(t, kPi * 0.5f, {0.f, 0.f, 1.f});  // face the bass side (-X)
        in.model = glm::scale(t, {0.1f, 1.f, 0.1f});
        in.params = {1.f, 0.f, 0.f, 0.f};
        out.push_back(in);
    };
    for (int f : {3, 5, 7, 9, 12, 15, 17, 19, 21, 24}) {
        if (f > g.frets) continue;
        const float z = centre(f);
        if (f % 12 == 0) {
            const float x = 0.3f * (g.stringSpreadNut + (g.stringSpreadBridge - g.stringSpreadNut) * z / g.scaleLength);
            faceDot(-x, z);
            faceDot(x, z);
            sideDot(z, -0.25f);
            sideDot(z, 0.25f);
        } else {
            faceDot(0.f, z);
            sideDot(z, 0.f);
        }
    }
    return out;
}

}  // namespace gs::scene
