// Preview of the OpenGL guitar scene in place of the note lane (milestone 1: the neck on its own, no notes yet), with
// camera controls so the view can be tuned and approved. Turned on with --neck-preview along|across.
#include <cstdint>
#include <cstdio>

#include "common/I18n.h"
#include "scene/GuitarScene.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

void App::drawNeckPreview(ImVec2 size) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (!neckScene_ && neckError_.empty()) {
        neckScene_ = std::make_unique<scene::GuitarScene>();
        std::string err;
        if (neckScene_->init(err)) {
            neckScene_->camera() = opt_.neckPreview == 2 ? scene::GuitarCamera::acrossNeck() : scene::GuitarCamera::alongNeck();
        } else {
            neckError_ = err.empty() ? "unknown error" : err;
            neckScene_.reset();
        }
    }
    if (!neckScene_) {
        ImGui::InvisibleButton("##neckpreview", size);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(20, 22, 26, 255), 6 * s);
        char b[600];
        std::snprintf(b, sizeof b, tr("3D guitar scene unavailable: %s"), neckError_.c_str());
        dl->AddText(ImVec2(p.x + 12 * s, p.y + 12 * s), P.red, b);
        return;
    }
    const ImVec2 fb = ImGui::GetIO().DisplayFramebufferScale;
    const unsigned tex = neckScene_->render((int)(size.x * fb.x), (int)(size.y * fb.y));
    if (tex) ImGui::Image((ImTextureID)(uintptr_t)tex, size, ImVec2(0, 1), ImVec2(1, 0));  // GL images are stored bottom-up
    else ImGui::Dummy(size);
    const ImVec2 after = ImGui::GetCursorScreenPos();

    // Camera controls over the top-left corner
    scene::GuitarCamera& cam = neckScene_->camera();
    ImGui::SetCursorScreenPos(ImVec2(p.x + 8 * s, p.y + 8 * s));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(20, 22, 26, 215));
    ImGui::BeginChild("##neckcam", ImVec2(340 * s, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(P.accent), "%s", tr("3D neck preview"));
    ImGui::SameLine();
    if (ImGui::SmallButton(neckCamOpen_ ? tr("Hide camera") : tr("Camera..."))) neckCamOpen_ = !neckCamOpen_;
    if (neckCamOpen_) {
        if (ImGui::Button(tr("Along the neck"))) cam = scene::GuitarCamera::alongNeck();
        ImGui::SameLine();
        if (ImGui::Button(tr("Across the neck"))) cam = scene::GuitarCamera::acrossNeck();
        const float w = 200 * s;
        ImGui::SetNextItemWidth(w);
        ImGui::DragFloat3(tr("Position (cm)"), &cam.position.x, 0.05f, -60.f, 90.f, "%.1f");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Look left/right"), &cam.yawDeg, -180.f, 180.f, "%.0f\xc2\xb0");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Look up/down"), &cam.pitchDeg, -89.f, 60.f, "%.0f\xc2\xb0");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Field of view"), &cam.fovDeg, 15.f, 100.f, "%.0f\xc2\xb0");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(after);
}

}  // namespace gs
