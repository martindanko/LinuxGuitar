#pragma once
// The 3D guitar scene: neck geometry, materials, lighting and camera, rendered with OpenGL 3.3 into an offscreen
// texture that the UI shows as an image. Knows nothing about songs or practice; notes come in a later step.
// init(), render() and release() need the application's GL context to be current; render() leaves the GL state
// (framebuffer, viewport, program, bindings, switches) as it found it.
#include <string>

#include "scene/GuitarCamera.h"
#include "scene/GuitarGeometry.h"
#include "scene/GuitarMaterials.h"

namespace gs::scene {

class GuitarScene {
public:
    GuitarScene();
    ~GuitarScene();
    bool init(std::string& err);
    void release();
    bool ready() const { return ready_; }

    GuitarCamera& camera() { return camera_; }
    const GuitarSpec& spec() const { return spec_; }

    // Renders a width x height image (pixels); returns the GL texture that holds it, 0 on failure
    unsigned render(int width, int height);

private:
    struct GpuMesh {
        unsigned vao = 0, vbo = 0, ibo = 0, inst = 0;
        int indexCount = 0, instanceCount = 0;
    };
    GpuMesh upload(const Mesh& mesh, const std::vector<Instance>& instances);
    void destroy(GpuMesh& m);
    void draw(const GpuMesh& m);
    void drawAll(bool lit);
    bool ensureTargets(int w, int h);
    void releaseTargets();
    glm::mat4 lightViewProj(const glm::vec3& toLight) const;

    GuitarSpec spec_;
    GuitarCamera camera_;
    GuitarMaterials materials_;
    GpuMesh board_, neck_, nut_, frets_, strings_, inlays_;
    unsigned shadowFbo_ = 0, shadowTex_ = 0;
    unsigned msFbo_ = 0, msColor_ = 0, msDepth_ = 0, resolveFbo_ = 0, resolveTex_ = 0;
    int targetW_ = 0, targetH_ = 0, samples_ = 0;
    bool ready_ = false;
};

}  // namespace gs::scene
