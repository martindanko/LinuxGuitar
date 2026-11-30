#pragma once
// The 3D guitar scene: neck geometry, materials, lighting and camera, rendered with OpenGL 3.3 into an offscreen
// texture that the UI shows as an image; optionally with this frame's notes (NoteAnimator / NoteRenderer). Knows
// nothing about songs or practice. init(), render() and release() need the application's GL context to be current;
// render() leaves the GL state (framebuffer, viewport, program, bindings, switches) as it found it.
#include <string>

#include "scene/GpuMesh.h"
#include "scene/GuitarCamera.h"
#include "scene/GuitarGeometry.h"
#include "scene/GuitarMaterials.h"
#include "scene/NoteRenderer.h"

namespace gs::scene {

class GuitarScene {
public:
    GuitarScene();
    ~GuitarScene();
    bool init(std::string& err);
    void release();
    bool ready() const { return ready_; }

    GuitarCamera& camera() { return camera_; }
    // The glowing bar across the strings where open strings are played (the nut, or the left end of the view)
    void setOpenBar(float z) { openBarZ_ = z; }
    void setStringColors(const glm::vec3 colors[6]) {  // linear RGB, high e .. low E
        for (int i = 0; i < 6; ++i) stringColors_[i] = colors[i];
    }
    const GuitarSpec& spec() const { return spec_; }

    // Renders a width x height image (pixels), with the notes if given; returns the GL texture holding it, 0 on failure
    unsigned render(int width, int height, const NoteFrame* notes = nullptr);
    // Where a point lands in the last rendered image (pixels from its top-left); false if behind the camera
    bool projectToImage(const glm::vec3& world, glm::vec2& px) const;
    // The guitar is tilted up to face the player, its strings floating across the view; the highway starts at the top
    // string and runs away from there. These map guitar and highway coordinates into the scene.
    glm::vec3 guitarPoint(const glm::vec3& p) const { return glm::vec3(guitarXform_ * glm::vec4(p, 1.f)); }
    glm::vec3 highwayPoint(const glm::vec3& p) const { return glm::vec3(highwayXform_ * glm::vec4(p, 1.f)); }
    const glm::mat4& guitarXform() const { return guitarXform_; }
    const glm::mat4& highwayXform() const { return highwayXform_; }

private:
    void drawAll(bool lit);
    bool ensureTargets(int w, int h);
    void releaseTargets();
    glm::mat4 lightViewProj(const glm::vec3& toLight) const;

    GuitarSpec spec_;
    GuitarCamera camera_;
    GuitarMaterials materials_;
    NoteRenderer noteRenderer_;
    GpuMesh board_, neck_, nut_, frets_, strings_, inlays_, highway_;
    GpuMesh headstock_, truss_, tunerCyl_, tunerDiscs_, tunerKeys_, body_, atmosphere_, stringHalo_, openBar_;
    glm::vec3 stringColors_[6] = {};
    glm::mat4 guitarXform_{1.f}, highwayXform_{1.f};
    float openBarZ_ = 0.8f;
    unsigned shadowFbo_ = 0, shadowTex_ = 0;
    unsigned msFbo_ = 0, msColor_ = 0, msDepth_ = 0, resolveFbo_ = 0, resolveTex_ = 0;
    int targetW_ = 0, targetH_ = 0, samples_ = 0;
    glm::mat4 lastViewProj_{1.f};
    int lastW_ = 0, lastH_ = 0;
    bool ready_ = false;
};

}  // namespace gs::scene
