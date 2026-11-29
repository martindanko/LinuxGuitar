#pragma once
// Shaders and materials for the guitar scene: rosewood fretboard, satin maple neck, polished nickel frets, plain steel
// and nickel-wound strings, pearloid inlays and a bone nut. One lighting model for all of them: ambient sky light, a
// directional key light with soft shadows (shadow map), a cool fill light, Blinn-Phong highlights and, for the metal,
// a simple studio reflection; tone-mapped to sRGB. Needs a current GL context.
#include <glm/glm.hpp>

#include <string>

namespace gs::scene {

enum class Material : int { Rosewood = 0, Maple, FretMetal, String, Pearl, Bone };

class GuitarMaterials {
public:
    bool init(std::string& err);
    void release();
    // Shadow-map pass: depth only, from the light
    void beginDepth(const glm::mat4& lightViewProj, float boardRadius);
    // Image pass. The shadow map must be bound to texture unit `shadowUnit`.
    void beginLit(const glm::mat4& viewProj, const glm::mat4& lightViewProj, const glm::vec3& camPos, const glm::vec3& lightDir,
                  int shadowUnit, float shadowTexel, float boardRadius);
    void setMaterial(Material m);

private:
    unsigned lit_ = 0, depth_ = 0;
    int litViewProj_ = -1, litLightViewProj_ = -1, litRadius_ = -1, litMaterial_ = -1, litCamPos_ = -1, litLightDir_ = -1,
        litShadow_ = -1, litTexel_ = -1;
    int depthViewProj_ = -1, depthRadius_ = -1;
};

}  // namespace gs::scene
