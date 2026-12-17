#ifndef SCENE_OUTLINER_H
#define SCENE_OUTLINER_H

#include <cstdint>
#include <string>
#include <vector>
#include <glm/glm.hpp>

class Scene;
class SceneObject;

// Unreal-style Scene Outliner: a dockable panel that reflects the live Scene
// graph and lets the user select, hide/rename objects and edit transforms.
//
// Design:
//  - Reads directly from Scene each frame; never caches, so it can never go
//    stale when a script adds/removes objects.
//  - Selection is by object pointer + name hash, so an object removed from the
//    scene (dangling pointer) is detected and dropped on the next draw.
//  - Deliberately NOT a general ECS editor: it edits the SceneObject path
//    (position/rotation/scale/visible), which is the path the renderers use.
class SceneOutliner {
public:
    void draw(bool* open, Scene& scene);

    // Currently selected object, or nullptr. Stable across frames; cleared
    // automatically if the object leaves the scene.
    SceneObject* selected() const { return m_selected; }

private:
    // Renders one row and recurses into children. Returns true if clicked.
    void drawNode(SceneObject& obj, Scene& scene, int depth);

    // Transform fields for the selected object (Unreal "Details" panel body).
    void drawDetailsPanel(SceneObject& obj);

    SceneObject* m_selected = nullptr;
    // Bumped on every click to force ImGui to rebuild the selection highlight.
    uint64_t m_selectionEpoch = 0;
};

#endif // SCENE_OUTLINER_H