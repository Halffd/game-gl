#pragma once

#include <vector>
#include <memory>
#include "Entity.h"
#include "../render/SceneObject.h"

class Shader;

class Scene {
public:
    void addEntity(std::unique_ptr<Entity> entity);
    void AddObject(std::shared_ptr<SceneObject> object);
    // Drops every entity and object; used to rebuild a scene from scratch.
    void clear();
    void update(float dt);
    void draw(Shader& shader);

    std::vector<std::shared_ptr<SceneObject>>& getObjects();
    const std::vector<std::unique_ptr<Entity>>& getEntities() const;

private:
    std::vector<std::unique_ptr<Entity>> entities;
    std::vector<std::shared_ptr<SceneObject>> objects;
};