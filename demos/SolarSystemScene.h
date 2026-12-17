#pragma once
// Solar-system demo scene: planets with orbital mechanics, a debris belt, and
// background stars. Split out of Game3D so each demo scene owns its own build
// and update code; Game3D remains the engine/window/renderer host that drives
// whichever scene is active.
#include <string>

#include "Mesh.hpp"

#include "render/Shader.h"
#include "render/space/CelestialBody.h"

class Renderer3D;
class Scene;
class Camera;
class Cubemap;

class SolarSystemScene {
public:
  SolarSystemScene(Scene &scene, Renderer3D &renderer, Camera &camera)
      : scene(scene), renderer(renderer), camera(camera) {}

  void init();
  void update(float deltaTime);
  void render(Shader &shader);
  void reset();

  bool useSkybox = true; // Enable/disable skybox rendering
  Cubemap *skyboxCubemap = nullptr;
  float timeScale = 1.0f;
  // Assigned from ResourceManager::GetShader (a shared engine shader), so its
  // lifetime outlives this scene.
  Shader *planetShader = nullptr;

  // Population counts for the generated belt/star fields.
  int maxAsteroids = 25;
  int maxKuiperBeltObjects = 200;
  int maxDistantStars = 1000;

  // Hidden-scene objects are owned by the scene; exposed for render(Game3D-owned)
  std::shared_ptr<m3D::Mesh> sphereMesh;

  // Bodies built by init(); owned by this scene.
  std::vector<CelestialBody*> celestialBodies;

private:
  Scene &scene;
  Renderer3D &renderer;
  Camera &camera;
};