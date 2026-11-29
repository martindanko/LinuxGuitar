// Offline tests of the 3D guitar scene's geometry (no OpenGL needed): fret spacing, string layout, note positions and
// the meshes and instances handed to the GPU.
#include <cmath>
#include <cstdio>

#include "scene/GuitarCamera.h"
#include "scene/GuitarGeometry.h"

using namespace gs::scene;

static int g_fail = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            std::printf("  [FAIL] line %d: %s\n", __LINE__, #c);  \
            ++g_fail;                                             \
        }                                                         \
    } while (0)

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

static void meshOk(const Mesh& m, const char* what) {
    bool ok = !m.vertices.empty() && !m.indices.empty() && m.indices.size() % 3 == 0;
    for (uint32_t i : m.indices) ok = ok && i < m.vertices.size();
    for (const Vertex& v : m.vertices) ok = ok && near(glm::length(v.normal), 1.f, 1e-3f);
    if (!ok) std::printf("  mesh: %s\n", what);
    CHECK(ok);
}

static void frets() {
    std::printf("== Frets ==\n");
    const GuitarSpec g;
    CHECK(near(fretZ(g, 0.f), 0.f));
    CHECK(near(fretZ(g, 12.f), g.scaleLength * 0.5f));     // the 12th fret halves the string
    CHECK(near(fretZ(g, 24.f), g.scaleLength * 0.75f));
    for (int n = 1; n < g.frets; ++n)  // each fret is closer to the next than the one before
        CHECK(fretZ(g, n + 1.f) - fretZ(g, (float)n) < fretZ(g, (float)n) - fretZ(g, n - 1.f));
    CHECK(near(boardHalfWidth(g, 0.f) * 2.f, g.boardWidthNut));
    CHECK(near(boardHalfWidth(g, fretZ(g, 12.f)) * 2.f, g.boardWidth12));
    CHECK(boardEndZ(g) > fretZ(g, (float)g.frets));
}

static void strings() {
    std::printf("== Strings and notes ==\n");
    const GuitarSpec g;
    CHECK(near(stringX(g, 0, 0.f), g.stringSpreadNut * 0.5f));    // high e on the +X side
    CHECK(near(stringX(g, 5, 0.f), -g.stringSpreadNut * 0.5f));   // low E on the -X side
    for (int s = 0; s < 5; ++s) CHECK(stringX(g, s, 10.f) > stringX(g, s + 1, 10.f));
    for (int s = 0; s < 6; ++s) {
        CHECK(stringY(g, s, 0.f) > 0.f);                                  // above the fretboard
        CHECK(stringY(g, s, fretZ(g, 12.f)) > g.fretHeight);              // and above the frets
        CHECK(stringY(g, s, fretZ(g, 12.f)) > stringY(g, s, fretZ(g, 1.f)));  // action rises toward the body
    }
    CHECK(!isWound(0) && !isWound(2) && isWound(3) && isWound(5));
    const glm::vec3 n = getNotePosition(g, 5, 3);  // low E, 3rd fret
    CHECK(n.z > fretZ(g, 2.f) && n.z < fretZ(g, 3.f));
    CHECK(n.z - fretZ(g, 2.f) > fretZ(g, 3.f) - n.z);  // just behind the fret wire
    CHECK(n.x < 0.f && near(n.x, stringX(g, 5, n.z)));
    CHECK(n.y > stringY(g, 5, n.z));
    CHECK(getNotePosition(g, 0, 0).z > 0.f && getNotePosition(g, 0, 0).z < fretZ(g, 1.f));
}

static void meshes() {
    std::printf("== Meshes and instances ==\n");
    const GuitarSpec g;
    meshOk(makeFretboard(g), "fretboard");
    meshOk(makeNeck(g), "neck");
    meshOk(makeNut(g), "nut");
    meshOk(makeUnitFret(12, 48), "fret");
    meshOk(makeUnitCylinder(16), "cylinder");
    meshOk(makeUnitDisc(32), "disc");
    CHECK((int)fretInstances(g).size() == g.frets);
    const auto st = stringInstances(g);
    CHECK(st.size() == 6);
    // A string's instance maps the unit cylinder's axis onto the string: start at the nut, along +Z
    const glm::vec4 a = st[5].model * glm::vec4(0.f, 0.f, 0.f, 1.f), b = st[5].model * glm::vec4(0.f, 0.f, 1.f, 1.f);
    CHECK(near(a.z, 0.f) && b.z > boardEndZ(g) && near(a.x, stringX(g, 5, 0.f)));
    CHECK(st[5].params.x == 1.f && st[0].params.x == 0.f);
    const auto in = inlayInstances(g);
    CHECK(in.size() == 20);  // 8 single + 2 at the 12th on the face, the same on the side
    // Camera: looking down the neck by default, across it when yawed
    const GuitarCamera along = GuitarCamera::alongNeck(), across = GuitarCamera::acrossNeck();
    CHECK(along.forward().z > 0.9f && along.forward().y < 0.f);
    CHECK(across.forward().x > 0.9f && across.forward().y < 0.f);
}

int main() {
    frets();
    strings();
    meshes();
    std::printf(g_fail ? "%d FAILED\n" : "All scene tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
