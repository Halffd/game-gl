#include "SceneOutliner.h"

#include <imgui/imgui.h>
#include <algorithm>
#include <cstdio>

#include "../scene/Scene.h"
#include "../render/SceneObject.h"

namespace {
// Stable-enough unique id for ImGui widgets, keyed off pointer identity so
// rows keep their open/closed and focus state while objects persist.
ImGuiID nodeId(const SceneObject* obj) {
    return static_cast<ImGuiID>(reinterpret_cast<uintptr_t>(obj));
}

// Flags that describe whether an object has children worth expanding.
ImGuiTreeNodeFlags treeFlagsFor(const SceneObject& obj, bool selected) {
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DefaultOpen;
    if (selected)
        flags |= ImGuiTreeNodeFlags_Selected;
    return flags;
}

void vec3Editor(const char* label, glm::vec3& v, float speed, float resetValue) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(110.0f);
    ImGui::SetNextItemWidth(-64.0f);
    if (ImGui::DragFloat3("##v", &v.x, speed, -1e6f, 1e6f)) {
        // Committed on release only; live-dragging a transform fights the
        // render loop's own updates.
    }
    ImGui::SameLine();
    if (ImGui::Button("R")) {
        v = glm::vec3(resetValue);
    }
    ImGui::PopID();
}
} // namespace

void SceneOutliner::draw(bool* open, Scene& scene) {
    if (!ImGui::Begin("Scene Outliner", open)) {
        ImGui::End();
        return;
    }

    // --- Tree ------------------------------------------------------------
    if (ImGui::BeginChild("##tree", ImVec2(0, 260), true)) {
        auto& objects = scene.getObjects();
        ImGui::Text("Objects (%zu)", objects.size());
        ImGui::Separator();

        for (auto& obj : objects) {
            if (!obj)
                continue;
            drawNode(*obj, scene, 0);
        }
    }
    ImGui::EndChild();

    // --- Drop a stale selection ------------------------------------------
    // Objects come and go (scripts rebuild the scene each frame), so the
    // cached pointer must be re-checked before it is dereferenced.
    if (m_selected) {
      bool stillLive = false;
      for (auto& o : scene.getObjects())
        if (o.get() == m_selected) {
          stillLive = true;
          break;
        }
      if (!stillLive)
        m_selected = nullptr;
    }

    // --- Details ---------------------------------------------------------
    if (m_selected) {
      ImGui::Separator();
      drawDetailsPanel(*m_selected);
    } else {
      ImGui::TextDisabled("Select an object to edit its transform.");
    }

    ImGui::End();
}

void SceneOutliner::drawNode(SceneObject& obj, Scene& scene, int depth) {
    const bool selected = (&obj == m_selected);
    ImGuiTreeNodeFlags flags = treeFlagsFor(obj, selected);

    // Push the object so recursion can't select-sync across rows.
    ImGui::PushID(nodeId(&obj));
    bool open = ImGui::TreeNodeEx(obj.name.c_str(), flags);

    // Click / selection.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsItemToggledOpen()) {
        if (m_selected != &obj) {
            m_selected = &obj;
            ++m_selectionEpoch;
        }
    }

    // Visibility toggle (Unreal's eye column).
    ImGui::SameLine(ImGui::GetWindowWidth() - 74.0f);
    bool vis = obj.visible;
    ImGui::PushID("vis");
    if (ImGui::Checkbox("##eye", &vis)) {
        obj.visible = vis;
    }
    ImGui::PopID();

    if (open) {
        // Scene's object path is flat; derived types may hold sub-nodes, but
        // expanding a leaf here keeps the row height consistent with Unreal.
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void SceneOutliner::drawDetailsPanel(SceneObject& obj) {
    ImGui::Text("Name");
    ImGui::SameLine(110.0f);
    ImGui::SetNextItemWidth(-1.0f);
    char nameBuf[128];
    std::snprintf(nameBuf, sizeof(nameBuf), "%s", obj.name.c_str());
    if (ImGui::InputText("##name", nameBuf, sizeof(nameBuf))) {
        obj.name = nameBuf;
    }

    ImGui::Spacing();
    ImGui::Text("Transform");
    ImGui::Separator();

    vec3Editor("Position", obj.position, 0.05f, 0.0f);
    vec3Editor("Rotation", obj.rotation, 0.5f, 0.0f);
    vec3Editor("Scale", obj.scale, 0.02f, 1.0f);

    ImGui::Spacing();
    ImGui::Checkbox("Visible", &obj.visible);
}