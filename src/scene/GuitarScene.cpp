#include "scene/GuitarScene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

#include "scene/GlFunctions.h"

namespace gs::scene {

namespace {

constexpr int kShadowSize = 2048;
constexpr int kShadowUnit = 1;  // texture unit for the shadow map (unit 0 belongs to the UI)

// The GL state the UI renderer relies on, saved before drawing the scene and put back afterwards
struct SavedState {
    GLint drawFbo = 0, readFbo = 0, program = 0, vao = 0, arrayBuffer = 0, activeTex = 0, tex1 = 0;
    GLint blendSrcRgb = 0, blendDstRgb = 0, blendSrcA = 0, blendDstA = 0;
    GLint viewport[4] = {0, 0, 0, 0};
    GLfloat clear[4] = {0, 0, 0, 0};
    GLboolean depth = 0, blend = 0, cull = 0, scissor = 0, polyOffset = 0, depthMask = 1;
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
        glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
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
        gl::BlendFuncSeparate((GLenum)blendSrcRgb, (GLenum)blendDstRgb, (GLenum)blendSrcA, (GLenum)blendDstA);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        glDepthMask(depthMask);
        auto set = [](GLenum cap, GLboolean on) { on ? glEnable(cap) : glDisable(cap); };
        set(GL_DEPTH_TEST, depth);
        set(GL_BLEND, blend);
        set(GL_CULL_FACE, cull);
        set(GL_SCISSOR_TEST, scissor);
        set(GL_POLYGON_OFFSET_FILL, polyOffset);
    }
};

}  // namespace

GuitarScene::GuitarScene() : camera_(GuitarCamera::alongNeck()) {
    constexpr float kTilt = 65.f;  // degrees the fretboard's face is turned up toward the player
    guitarXform_ = glm::rotate(glm::mat4(1.f), glm::radians(kTilt), glm::vec3(0.f, 0.f, 1.f));
    const float bh = boardHalfWidth(spec_, fretZ(spec_, 7.f)), c = std::cos(glm::radians(kTilt)), s = std::sin(glm::radians(kTilt));
    // The highway's floor starts level with the bottom (high e) string and runs away behind the strings
    highwayXform_ = glm::translate(glm::mat4(1.f), {-bh * c - bh, -bh * s, 0.f});
}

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
    board_ = uploadMesh(makeFretboard(spec_), {one});
    neck_ = uploadMesh(makeNeck(spec_), {one});
    nut_ = uploadMesh(makeNut(spec_), {one});
    frets_ = uploadMesh(makeUnitFret(12, 48), fretInstances(spec_));
    {  // the six straight strings only, running across the whole view (no headstock runs: the strings float)
        std::vector<Instance> st = stringInstances(spec_);
        st.resize(6);
        for (Instance& in : st) {  // extend them past the nut to the left edge
            const glm::vec3 a(in.model[3]), d(in.model[2]);
            const glm::vec3 a2 = a - d * (30.f / d.z);
            in.model[3] = glm::vec4(a2, 1.f);
            in.model[2] = glm::vec4(d * ((d.z + 30.f) / d.z), 0.f);
        }
        strings_ = uploadMesh(makeUnitCylinder(16), st);
        for (Instance& in : st) {  // a wider see-through tube round each string for its glow
            in.model[0] *= 6.f;
            in.model[1] *= 6.f;
        }
        stringHalo_ = uploadMesh(makeUnitCylinder(16), st);
    }
    inlays_ = uploadMesh(makeUnitDisc(32), inlayInstances(spec_));
    {
        Instance gloss;  // params.x = 1: the headstock's glossy amber finish
        gloss.params = {1.f, 0.f, 0.f, 0.f};
        headstock_ = uploadMesh(makeHeadstock(spec_), {gloss});
    }
    {
        Instance dark;  // the truss rod cover: black plastic
        dark.color = {0.012f, 0.012f, 0.014f, 1.f};
        truss_ = uploadMesh(makeTrussCover(spec_), {dark});
    }
    body_ = uploadMesh(makeGhostBody(spec_), {one});
    openBar_ = uploadMesh(makeUnitRoundedBox(4, 0.5f), {one});
    {  // atmosphere: soft blue and purple light far down the highway
        std::vector<Instance> glow;
        const glm::vec3 col[3] = {{0.35f, 0.18f, 0.75f}, {0.12f, 0.22f, 0.70f}, {0.30f, 0.15f, 0.65f}};
        for (int i = 0; i < 3; ++i) {
            Instance in;
            in.model = glm::translate(glm::mat4(1.f), {70.f, 14.f, -20.f + 35.f * i});
            in.model[0][0] = 70.f;
            in.color = {col[i], 0.35f};
            glow.push_back(in);
        }
        uint32_t seed = 12345u;  // floating specks of light, fixed in space (they drift past as the camera moves)
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.f; };
        for (int i = 0; i < 90; ++i) {
            Instance in;
            in.model = glm::translate(glm::mat4(1.f), {12.f + rnd() * 70.f, 1.f + rnd() * 22.f, -25.f + rnd() * 95.f});
            in.model[0][0] = 0.25f + rnd() * 0.45f;
            in.color = {rnd() < 0.5f ? glm::vec3(0.3f, 0.7f, 1.f) : glm::vec3(0.7f, 0.4f, 1.f), 0.25f + rnd() * 0.35f};
            glow.push_back(in);
        }
        atmosphere_ = uploadMesh(makeUnitQuad(), glow);
    }
    tunerCyl_ = uploadMesh(makeUnitCylinder(20), tunerCylinderInstances(spec_));
    tunerDiscs_ = uploadMesh(makeUnitDisc(32), tunerDiscInstances(spec_));
    tunerKeys_ = uploadMesh(makeUnitRoundedBox(6, 0.5f), tunerKeyInstances(spec_));
    {  // the highway: a dark surface beyond the fretboard's treble edge, a little below its face, from the nut on
        Instance h;
        const float x0 = 1.f, x1 = 300.f, z0 = -0.5f, z1 = boardEndZ(spec_) + 150.f;  // fades out with distance
        h.model = glm::scale(glm::translate(glm::mat4(1.f), {0.5f * (x0 + x1), NoteAnimator::kHighwayY - 0.01f, 0.5f * (z0 + z1)}),
                             {0.5f * (x1 - x0), 1.f, 0.5f * (z1 - z0)});
        highway_ = uploadMesh(makeUnitQuad(), {h});
    }
    noteRenderer_.init();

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
    for (GpuMesh* m : {&board_, &neck_, &nut_, &frets_, &strings_, &inlays_, &highway_, &headstock_, &truss_, &tunerCyl_, &tunerDiscs_, &tunerKeys_, &body_, &atmosphere_, &stringHalo_, &openBar_})
        destroyMesh(*m);
    noteRenderer_.release();
    if (shadowFbo_) gl::DeleteFramebuffers(1, &shadowFbo_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    shadowFbo_ = shadowTex_ = 0;
    releaseTargets();
    materials_.release();
    ready_ = false;
}

void GuitarScene::drawAll(bool lit) {
    materials_.setGroup(guitarXform_);
    auto with = [&](Material mat, const GpuMesh& m) {
        if (lit) materials_.setMaterial(mat);
        drawMesh(m);
    };
    // The wood (neck, headstock, fretboard) is see-through: drawn afterwards in the ghost pass
    if (!lit) {
        drawMesh(neck_);
        drawMesh(headstock_);
        drawMesh(board_);
    }
    // Only the frets and strings are solid; the rest of the guitar is a faint glass outline (ghost pass). The nut,
    // inlays and headstock hardware are left out so the strings float clean
    with(Material::Pearl, inlays_);
    with(Material::FretMetal, frets_);
    if (lit) {  // the open-string bar across the strings
        const float bh = boardHalfWidth(spec_, openBarZ_);
        Instance bar;
        bar.model = glm::scale(glm::translate(glm::mat4(1.f), {0.f, stringY(spec_, 0, openBarZ_) * 0.5f, openBarZ_}), {bh + 0.25f, 0.18f, 0.16f});
        bar.params = {0.f, 0.f, 1.1f, 0.f};
        bar.color = {0.75f, 0.85f, 1.f, 1.f};
        setInstances(openBar_, {bar});
        materials_.setMaterial(Material::Note);
        drawMesh(openBar_);
    }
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
    const glm::vec3 lo(-8.f, -8.f, -24.f), hi(8.f, 2.f, boardEndZ(spec_) + 3.f);  // the neck and the headstock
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

unsigned GuitarScene::render(int width, int height, const NoteFrame* notes) {
    if (!ready_ || width < 8 || height < 8) return 0;
    SavedState saved;
    saved.save();
    if (!ensureTargets(width, height)) {
        saved.restore();
        return 0;
    }
    const glm::vec3 toLight = glm::normalize(glm::vec3(-0.45f, 1.f, -0.35f));  // above, from the player's side
    const glm::mat4 lightVP = lightViewProj(toLight);
    const glm::mat4 view = camera_.view();
    const glm::mat4 viewProj = camera_.projection((float)width / (float)height) * view;
    if (notes) noteRenderer_.update(*notes, camera_.position);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);

    // 1. Shadow map
    gl::BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.f);
    materials_.beginDepth(lightVP, spec_.boardRadius);
    drawAll(false);
    materials_.setGroup(highwayXform_);
    if (notes) noteRenderer_.drawShadowCasters();
    glDisable(GL_POLYGON_OFFSET_FILL);

    // 2. The image, multisampled
    gl::BindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    glViewport(0, 0, width, height);
    glClearColor(0.020f, 0.024f, 0.060f, 1.f);  // dark navy
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    materials_.beginLit(viewProj, lightVP, camera_.position, toLight, kShadowUnit, 1.f / kShadowSize, spec_.boardRadius);
    static const float kNoGlow[6] = {0, 0, 0, 0, 0, 0};
    static const glm::vec3 kNoColour[6] = {};
    materials_.setStringGlow(notes ? notes->stringGlow : kNoGlow, stringColors_);
    (void)kNoColour;
    drawAll(true);
    const glm::vec3 camRight(view[0][0], view[1][0], view[2][0]), camUp(view[0][1], view[1][1], view[2][1]);
    {  // atmosphere behind everything else that's see-through
        materials_.beginGlow(viewProj, camRight, camUp);
        glEnable(GL_BLEND);
        gl::BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        drawMesh(atmosphere_);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        materials_.beginLit(viewProj, lightVP, camera_.position, toLight, kShadowUnit, 1.f / kShadowSize, spec_.boardRadius);
        materials_.setStringGlow(notes ? notes->stringGlow : kNoGlow, stringColors_);
    }
    if (notes) {
        materials_.setMaterial(Material::Highway);
        materials_.setGroup(highwayXform_);
        drawMesh(highway_);
        noteRenderer_.drawLit(materials_);
        noteRenderer_.drawGlows(materials_, viewProj, camRight, camUp);
        materials_.beginLit(viewProj, lightVP, camera_.position, toLight, kShadowUnit, 1.f / kShadowSize, spec_.boardRadius);
    }
    {  // the ghosted body last: see-through, no depth writes, so nothing behind it gets cut off
        glEnable(GL_BLEND);
        gl::BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        materials_.setMaterial(Material::Ghost);
        materials_.setGroup(guitarXform_);
        drawMesh(board_);
        drawMesh(body_);
        gl::BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);  // string halos: added light
        materials_.setMaterial(Material::StringHalo);
        drawMesh(stringHalo_);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // 3. Resolve into the texture the UI shows
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, msFbo_);
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    gl::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    saved.restore();
    lastViewProj_ = viewProj;
    lastW_ = width;
    lastH_ = height;
    return resolveTex_;
}

bool GuitarScene::projectToImage(const glm::vec3& world, glm::vec2& px) const {
    if (lastW_ <= 0) return false;
    const glm::vec4 c = lastViewProj_ * glm::vec4(world, 1.f);
    if (c.w <= 1e-4f) return false;
    px = {(c.x / c.w * 0.5f + 0.5f) * (float)lastW_, (0.5f - c.y / c.w * 0.5f) * (float)lastH_};
    return true;
}

}  // namespace gs::scene
