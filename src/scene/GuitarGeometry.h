#pragma once
// Guitar neck dimensions and meshes for the 3D scene. Pure geometry: no OpenGL here.
//
// Units are centimetres. Coordinates: X across the fretboard (low E at -X, high e at +X), Y up from the fretboard's
// face (Y = 0 along its centre line), Z along the neck from the nut (Z = 0) toward the body. Strings run parallel to
// Z, frets across X.
#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace gs::scene {

struct GuitarSpec {
    float scaleLength = 64.8f;                                // 25.5"
    int frets = 22;
    float boardWidthNut = 4.2f, boardWidth12 = 5.2f;          // fretboard width at the nut and at the 12th fret
    float boardThickness = 0.6f;                              // rosewood
    float boardRadius = 30.5f;                                // 12" radius: the face is slightly curved across X
    float boardOverhang = 0.6f;                               // fretboard past the last fret
    float neckDepthNut = 1.5f, neckDepth12 = 1.7f;            // maple neck under the fretboard
    float stringSpreadNut = 3.5f, stringSpreadBridge = 5.2f;  // high e to low E (centres)
    float fretHeight = 0.11f, fretWidth = 0.24f;              // fret wire crown
    float nutSlot = 0.20f;                                    // string bottom above the fretboard at the nut
    float action12 = 0.20f;                                   // string bottom above the fret tops at the 12th fret
    float nutLength = 0.5f, nutHeight = 0.32f;                // the nut sits at Z = -nutLength .. 0
    float gauge[6] = {0.0254f, 0.0330f, 0.0432f, 0.0660f, 0.0914f, 0.1168f};  // diameters, high e .. low E (.010-.046)
};

float fretZ(const GuitarSpec& g, float n);                    // fret wire n from the nut (equal temperament)
float boardEndZ(const GuitarSpec& g);
float boardHalfWidth(const GuitarSpec& g, float z);
float boardDrop(const GuitarSpec& g, float x);                // how far the curved face falls below Y = 0 at x
float stringX(const GuitarSpec& g, int string, float z);      // string 0 = high e .. 5 = low E
float stringY(const GuitarSpec& g, int string, float z);      // height of the string's centre
bool isWound(int string);                                     // D, A and low E
// Where a note is played: on the string just behind the fret wire, where the fingertip goes (fret 0: just past the
// nut), floating slightly above the string.
glm::vec3 getNotePosition(const GuitarSpec& g, int string, int fret);

struct Vertex {
    glm::vec3 pos, normal;
    glm::vec2 uv;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};
// One copy of a mesh: where it goes, and per-copy settings for the shader. params.w = 1: the part sits on the fretboard
// and follows its radius.
struct Instance {
    glm::mat4 model{1.f};
    glm::vec4 params{0.f};
};

Mesh makeFretboard(const GuitarSpec& g);  // tapered slab with a curved face
Mesh makeNeck(const GuitarSpec& g);       // the maple neck's rounded back under the fretboard
Mesh makeNut(const GuitarSpec& g);
Mesh makeUnitFret(int profileSegments, int lengthSegments);  // crown: X -1..1, Y 0..1, Z -1..1, rounded off at the ends
Mesh makeUnitCylinder(int sides);                            // along Z 0..1, radius 1, capped
Mesh makeUnitDisc(int sides);                                // radius 1 in the XZ plane, facing +Y

std::vector<Instance> fretInstances(const GuitarSpec& g);
std::vector<Instance> stringInstances(const GuitarSpec& g);  // params.x = wound, params.y = windings along the string
std::vector<Instance> inlayInstances(const GuitarSpec& g);   // dots on the face, and side dots on the bass edge (params.x = 1)

}  // namespace gs::scene
