#pragma once

#include "scene/Scene.h"
#include "render/Renderer3D.h"
#include "Camera.hpp"
#include <map>
#include <vector>
#include <string>
#include <glm/glm.hpp>
#include "render/Shader.h"
#include "render/Model.h"
#include "render/primitives/PrimitiveShapes.h"
#include "render/Framebuffer.hpp"
#include "render/primitives/2d/2D.hpp"
#include "render/objects/Mirror.h"
#include "render/space/CelestialBody.h"
#include "render/space/Star.h"
#include "render/space/Planet.h"
#include "render/Skybox.h"
#include "render/ReflectionRenderer.h"
#include "SolarSystemScene.h"
struct GLFWwindow;

class Game3D {
public:
    Game3D();
    ~Game3D();
    void init();
    void run();
    // Drops the active scene and rebuilds it from the current scene kind
    // (solar system or model viewer). Safe to call between frames.
    void reset();

private:
    void processInput();
    void mouse_callback(double xpos, double ypos);
    void scroll_callback(double xoffset, double yoffset);
    bool toggleKey(int key, bool &toggleState);
    void toggleCursor();
    void loadModels(const std::string& modelBasePath, const std::string& binModelBasePath);
    bool loadModel(const std::string& name, const std::string& relativePath, const std::string& modelRoot, const std::string& binRoot, const glm::vec3& position, const glm::vec3& rotation, const glm::vec3& scale);
    std::shared_ptr<Framebuffer> m_framebuffer;
    std::shared_ptr<VO::Quad> m_screenQuad;
    Shader* m_postProcessShader;
    std::unique_ptr<ReflectionRenderer> m_reflectionRenderer;
    glm::vec2 m_framebufferSize;
    bool usePhong = false;
    bool showReflectionWindow = false; // Toggle for reflection model selection GUI
    // Reflection map functionality
    unsigned int reflectionMapTexture = 0;
    bool useReflectionMap = false;
    float reflectionIntensity = 0.3f;  // Default to match Renderer3D default
    bool showReflectionControls = false;

    // Refraction properties
    bool useRefraction = false;  // Whether to enable refractions for models
    float refractionRatio = 0.66f;  // Default refraction ratio (glass-like)
public:
    Camera camera;
    bool firstMouse;
    float lastX;
    float lastY;
    float deltaTime;
    float lastFrame;
    bool cursorEnabled;
    std::map<int, bool> keyWasPressed;

    glm::mat4 projection;

    std::vector<m3D::Model *> models;
    std::vector<glm::vec3> modelPositions;
    std::vector<glm::vec3> modelRotations;
    std::vector<glm::vec3> modelScales;
    bool showModelsWindow;
    int selectedModel;

    std::vector<std::string> modelNames;

    void updateSolarSystem(float deltaTime);
    void renderSolarSystem(Shader& shader);
    std::unique_ptr<Mirror> m_rearViewMirror;
    bool m_showMirror = false;
    bool useSolarSystemScene;

    std::shared_ptr<m3D::Mesh> sphereMesh;
    Shader planetShader;  // Shader for rendering planets with gradients

    // Skybox functionality
    Skybox* skybox;
    Cubemap* skyboxCubemap;

    float baseMovementSpeed;
    bool useFramebuffer;
    bool showPerformanceOverlay = true; // Toggle for FPS and performance counter

private:
    Scene scene;
    Renderer3D renderer;
    GLFWwindow* window;

    // Solar-system demo scene, kept separate from the engine host so each
    // demo scene owns its own build/update/render code.
    SolarSystemScene solarSystemScene{scene, renderer, camera};

    // Performance counters
    float frameCount = 0;
    float lastFPSUpdate = 0.0f;
    int fps = 0;
    float avgFrameTime = 0.0f;
    std::vector<float> frameTimes;

    // TEMP DIAGNOSTIC: frames remaining for the FBO/back-buffer readback probe.
    int fboProbeFrames = 0;
    // TEMP DIAGNOSTIC: proves the run() loop is actually entered.
    int loopEntryFrames = 0;
};