#include "scene/GuitarScene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "scene/GlFunctions.h"

namespace gs::scene {

namespace {

constexpr int kShadowSize = 2048;
constexpr int kShadowUnit = 1;  // texture unit for the shadow map (unit 0 belongs to the UI)

// The GL state the UI renderer relies on, saved before drawing the scene and put back afterwards
struct SavedState {
    GLint drawFbo = 0, readFbo = 0, program = 0, vao = 0, arrayBuffer = 0, activeTex = 0, tex1 = 0;
    GLint viewport[4] = {0, 0, 0, 0};
    GLfloat clear[4] = {0, 0, 0, 0};
    GLboolean depth = 0, blend = 0, cull = 0, scissor = 0, polyOffset = 0;
    void save() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
        gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex1);
        gl::ActiveTexture((GLenum)activeTex);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        depth = glIsEnabled(GL_DEPTH_TEST);
        blend = glIsEnabled(GL_BLEND);
        cull = glIsEnabled(GL_CULL_FACE);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        polyOffset = glIsEnabled(GL_POLYGON_OFFSET_FILL);
    }
    void restore() const {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)drawFbo);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)readFbo);
        gl::UseProgram((GLuint)program);
        gl::BindVertexArray((GLuint)vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, (GLuint)arrayBuffer);
        gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
        glBindTexture(GL_TEXTURE_2D, (GLuint)tex1);
        gl::ActiveTexture((GLenum)activeTex);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        auto set = [](GLenum cap, GLboolean on) { on ? glEnable(cap) : glDisable(cap); };
        set(GL_DEPTH_TEST, depth);
        set(GL_BLEND, blend);
        set(GL_CULL_FACE, cull);
        set(GL_SCISSOR_TEST, scissor);
        set(GL_POLYGON_OFFSET_FILL, polyOffset);
    }
};

}  // namespace

GuitarScene::GuitarScene() : camera_(GuitarCamera::alongNeck()) {}

GuitarScene::~GuitarScene() = default;  // release() is called by the owner while the GL context is current

bool GuitarScene::init(std::string& err) {
    if (ready_) return true;
    if (!gl::load()) {
        err = "OpenGL 3.3 functions are missing";
        return false;
    }
    SavedState saved;
    saved.save();
    if (!materials_.init(err)) {
        saved.restore();
        return false;
    }
    const Instance one;  // static parts: drawn once, where they were built
    board_ = upload(makeFretboard(spec_), {one});
    neck_ = upload(makeNeck(spec_), {one});
    nut_ = upload(makeNut(spec_), {one});
    frets_ = upload(makeUnitFret(12, 48), fretInstances(spec_));
    strings_ = upload(makeUnitCylinder(16), stringInstances(spec_));
    inlays_ = upload(makeUnitDisc(32), inlayInstances(spec_));

    // Shadow map: a depth texture the light's view is rendered into
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::GenFramebuffers(1, &shadowFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool shadowOk = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    samples_ = std::clamp((int)maxSamples, 0, 4);
    saved.restore();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!shadowOk) {
        err = "the shadow map framebuffer is incomplete";
        release();
        return false;
    }
    ready_ = true;
    return true;
}

void GuitarScene::release() {
    for (GpuMesh* m : {&board_, &neck_, &nut_, &frets_, &strings_, &inlays_}) destroy(*m);
    if (shadowFbo_) gl::DeleteFramebuffers(1, &shadowFbo_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    shadowFbo_ = shadowTex_ = 0;
    releaseTargets();
    materials_.release();
    ready_ = false;
}

GuitarScene::GpuMesh GuitarScene::upload(const Mesh& mesh, const std::vector<Instance>& instances) {
    GpuMesh g;
    gl::GenVertexArrays(1, &g.vao);
    gl::BindVertexArray(g.vao);
    gl::GenBuffers(1, &g.vbo);
    gl::BindBuffer(GL_ARRAY_BUFFER, g.vbo);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh.vertices.size() * sizeof(Vertex)), mesh.vertices.data(), GL_STATIC_DRAW);
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, pos));
    gl::EnableVertexAttribArray(1);
    gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, normal));
    gl::EnableVertexAttribArray(2);
    gl::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, uv));
    gl::GenBuffers(1, &g.ibo);
    gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    gl::BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh.indices.size() * sizeof(uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);
    gl::GenBuffers(1, &g.inst);
    gl::BindBuffer(GL_ARRAY_BUFFER, g.inst);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(instances.size() * sizeof(Instance)), instances.data(), GL_STATIC_DRAW);
    for (int c = 0; c < 4; ++c) {  // model matrix, one column per attribute
        gl::EnableVertexAttribArray(3 + c);
        gl::VertexAttribPointer(3 + c, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (const void*)(offsetof(Instance, model) + sizeof(glm::vec4) * c));
        gl::VertexAttribDivisor(3 + c, 1);
    }
    gl::EnableVertexAttribArray(7);
    gl::VertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (const void*)offsetof(Instance, params));
    gl::VertexAttribDivisor(7, 1);
    gl::BindVertexArray(0);
    g.indexCount = (int)mesh.indices.size();
    g.instanceCount = (int)instances.size();
    return g;
}

void GuitarScene::destroy(GpuMesh& m) {
    if (m.vao) gl::DeleteVertexArrays(1, &m.vao);
    for (unsigned* b : {&m.vbo, &m.ibo, &m.inst})
        if (*b) gl::DeleteBuffers(1, b);
    m = GpuMesh{};
}

void GuitarScene::draw(const GpuMesh& m) {
    if (!m.vao || !m.indexCount || !m.instanceCount) return;
    gl::BindVertexArray(m.vao);
    gl::DrawElementsInstanced(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr, m.instanceCount);
}

void GuitarScene::drawAll(bool lit) {
    auto with = [&](Material mat, const GpuMesh& m) {
        if (lit) materials_.setMaterial(mat);
        draw(m);
    };
    with(Material::Maple, neck_);
    with(Material::Rosewood, board_);
    with(Material::Pearl, inlays_);
    with(Material::Bone, nut_);
    with(Material::FretMetal, frets_);
    with(Material::String, strings_);
}

bool GuitarScene::ensureTargets(int w, int h) {
    if (w == targetW_ && h == targetH_ && msFbo_) return true;
    releaseTargets();
    gl::GenRenderbuffers(1, &msColor_);
    gl::BindRenderbuffer(GL_RENDERBUFFER, msColor_);
    gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_RGBA8, w, h);
    gl::GenRenderbuffers(1, &msDepth_);
    gl::BindRenderbuffer(GL_RENDERBUFFER, msDepth_);
    gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_DEPTH_COMPONENT24, w, h);
    gl::GenFramebuffers(1, &msFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor_);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msDepth_);
    bool ok = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenTextures(1, &resolveTex_);
    glBindTexture(GL_TEXTURE_2D, resolveTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::GenFramebuffers(1, &resolveFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTex_, 0);
    ok = ok && gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl::BindRenderbuffer(GL_RENDERBUFFER, 0);
    if (!ok) {
        releaseTargets();
        return false;
    }
    targetW_ = w;
    targetH_ = h;
    return true;
}

void GuitarScene::releaseTargets() {
    if (msFbo_) gl::DeleteFramebuffers(1, &msFbo_);
    if (resolveFbo_) gl::DeleteFramebuffers(1, &resolveFbo_);
    if (msColor_) gl::DeleteRenderbuffers(1, &msColor_);
    if (msDepth_) gl::DeleteRenderbuffers(1, &msDepth_);
    if (resolveTex_) glDeleteTextures(1, &resolveTex_);
    msFbo_ = resolveFbo_ = msColor_ = msDepth_ = resolveTex_ = 0;
    targetW_ = targetH_ = 0;
}

// Orthographic view from the light that just covers the neck
glm::mat4 GuitarScene::lightViewProj(const glm::vec3& toLight) const {
    const glm::vec3 lo(-4.f, -3.f, -2.f), hi(4.f, 1.f, boardEndZ(spec_) + 3.f);
    const glm::vec3 c = 0.5f * (lo + hi);
    const glm::vec3 up = std::fabs(toLight.y) > 0.95f ? glm::vec3(0.f, 0.f, 1.f) : glm::vec3(0.f, 1.f, 0.f);
    const glm::mat4 view = glm::lookAt(c + toLight * 80.f, c, up);
    glm::vec3 mn(1e9f), mx(-1e9f);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        const glm::vec3 v(view * glm::vec4(corner, 1.f));
        mn = glm::min(mn, v);
        mx = glm::max(mx, v);
    }
    return glm::ortho(mn.x, mx.x, mn.y, mx.y, -mx.z - 1.f, -mn.z + 1.f) * view;
}

unsigned GuitarScene::render(int width, int height) {
    if (!ready_ || width < 8 || height < 8) return 0;
    SavedState saved;
    saved.save();
    if (!ensureTargets(width, height)) {
        saved.restore();
        return 0;
    }
    const glm::vec3 toLight = glm::normalize(glm::vec3(-0.45f, 1.f, -0.35f));  // above, from the player's side
    const glm::mat4 lightVP = lightViewProj(toLight);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    // 1. Shadow map
    gl::BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.f);
    materials_.beginDepth(lightVP, spec_.boardRadius);
    drawAll(false);
    glDisable(GL_POLYGON_OFFSET_FILL);

    // 2. The image, multisampled
    gl::BindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    glViewport(0, 0, width, height);
    glClearColor(0.055f, 0.058f, 0.07f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    const glm::mat4 viewProj = camera_.projection((float)width / (float)height) * camera_.view();
    materials_.beginLit(viewProj, lightVP, camera_.position, toLight, kShadowUnit, 1.f / kShadowSize, spec_.boardRadius);
    drawAll(true);

    // 3. Resolve into the texture the UI shows
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, msFbo_);
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    gl::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    saved.restore();
    return resolveTex_;
}

}  // namespace gs::scene
