#include "Game3D.h"
#include "render/primitives/curved/Sphere.h"
#include "scene/ModelComponent.h"
#include "scene/TransformComponent.h"
#include "ui/Gui.h"
#include "Timer.hpp"
#include "asset/ResourceManager.h"
#include "render/primitives/basic/Cube.h"
#include <GLFW/glfw3.h>
#include <ctime>
#include <fstream>
#include <glad/glad.h>
#include <iostream>
#include <unistd.h>

#include "render/ReflectionRenderer.h"
#include <random>

const unsigned SCREEN_WIDTH = 1600;
const unsigned SCREEN_HEIGHT = 900;

// callbacks
static void framebufferSizeCallback([[maybe_unused]] GLFWwindow *window,
                                    int width, int height);

// TEMP DIAGNOSTIC: binary PPM writer for the FBO readback probe.
static void writePPM(const char *path, const unsigned char *rgb, int w,
                     int h) {
  std::ofstream f(path, std::ios::binary);
  if (!f) return;
  f << "P6\n" << w << " " << h << "\n255\n";
  f.write(reinterpret_cast<const char *>(rgb), (std::streamsize)w * h * 3);
}

Game3D::Game3D()
    : camera(glm::vec3(0.0f, 20.0f, 30.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f,
             -33.68f),
      firstMouse(true), lastX(SCREEN_WIDTH / 2.0f), lastY(SCREEN_HEIGHT / 2.0f),
      deltaTime(0.0f), lastFrame(0.0f), cursorEnabled(true),
      projection(glm::mat4(1.0f)), showModelsWindow(false), selectedModel(0),
      useSolarSystemScene(true),
      baseMovementSpeed(6.5f),
      window(nullptr), m_postProcessShader(nullptr),
      m_reflectionRenderer(nullptr), useFramebuffer(false), planetShader(),
      skybox(nullptr), skyboxCubemap(nullptr) {}

Game3D::~Game3D() {
  // Don't delete m_postProcessShader as it's managed by ResourceManager
  delete skybox;
  delete skyboxCubemap;

  // Clean up reflection map texture
  if (reflectionMapTexture != 0) {
    glDeleteTextures(1, &reflectionMapTexture);
  }
}

void Game3D::init() {
  glfwInit();
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
  glfwWindowHint(GLFW_RESIZABLE, true);

  window = glfwCreateWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "3D Model Viewer",
                            nullptr, nullptr);
  if (window == nullptr) {
    std::cerr << "Failed to create GLFW window" << std::endl;
    glfwTerminate();
    return;
  }
  glfwMakeContextCurrent(window);

  if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
    std::cout << "Failed to initialize GLAD" << std::endl;
    return;
  }

  glfwSetWindowUserPointer(window, this);

  auto mouse_callback_lambda = [](GLFWwindow *w, double x, double y) {
    static_cast<Game3D *>(glfwGetWindowUserPointer(w))->mouse_callback(x, y);
  };
  glfwSetCursorPosCallback(window, mouse_callback_lambda);

  auto scroll_callback_lambda = [](GLFWwindow *w, double x, double y) {
    static_cast<Game3D *>(glfwGetWindowUserPointer(w))->scroll_callback(x, y);
  };
  glfwSetScrollCallback(window, scroll_callback_lambda);

  glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);

  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  glEnable(GL_STENCIL_TEST);
  glEnable(GL_BLEND);
  glEnable(GL_CULL_FACE);
  // glEnable(GL_FRAMEBUFFER_SRGB);
  glEnable(GL_PROGRAM_POINT_SIZE);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  if (!m_framebuffer) {
    m_framebuffer = std::make_shared<Framebuffer>();
  }
  if (!m_screenQuad) {
    m_screenQuad = std::make_shared<VO::Quad>();
  }
  Gui::Init(window);

  char cwd[1024];
  if (getcwd(cwd, sizeof(cwd)) != NULL) {
    ResourceManager::root = cwd;
  }
  std::cout << "Root directory: " << ResourceManager::root << std::endl;
  std::cout << "Loading shader: model" << std::endl;
  ResourceManager::LoadShader("3d.vs", "3d.fs", nullptr, "model");
  ResourceManager::LoadShader("outline.vs", "outline.fs", nullptr, "outline");
  std::cout << "Creating framebuffer" << std::endl;
  float aspectRatio = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;
  int fbWidth = 1200;
  int fbHeight = fbWidth / aspectRatio;
  m_framebufferSize = glm::vec2(fbWidth, fbHeight);
  m_framebuffer->create(m_framebufferSize.x, m_framebufferSize.y);
  std::cout << "Loading shader: fb" << std::endl;
  ResourceManager::LoadShader("fb.vs", "fb.fs", nullptr, "fb");
  m_postProcessShader = &ResourceManager::GetShader("fb");
  std::cout << "Creating screen quad" << std::endl;
  m_screenQuad->setup();
  std::cout << "Initializing renderer" << std::endl;
  renderer.init();

  // Initialize skybox
  std::cout << "Initializing skybox..." << std::endl;
  skyboxCubemap = new Cubemap();

  // Set up the skybox texture parameters
  skyboxCubemap->Internal_Format = GL_RGB;
  skyboxCubemap->Image_Format = GL_RGB;
  skyboxCubemap->Wrap_S = GL_CLAMP_TO_EDGE;
  skyboxCubemap->Wrap_T = GL_CLAMP_TO_EDGE;
  skyboxCubemap->Wrap_R = GL_CLAMP_TO_EDGE;
  skyboxCubemap->Filter_Min = GL_LINEAR;
  skyboxCubemap->Filter_Max = GL_LINEAR;

  // Load the skybox texture faces
  std::vector<std::string> faces = {
      ResourceManager::GetTexturePath("skybox/right.jpg"),
      ResourceManager::GetTexturePath("skybox/left.jpg"),
      ResourceManager::GetTexturePath("skybox/top.jpg"),
      ResourceManager::GetTexturePath("skybox/bottom.jpg"),
      ResourceManager::GetTexturePath("skybox/front.jpg"),
      ResourceManager::GetTexturePath("skybox/back.jpg")};

  if (skyboxCubemap->Load(faces)) {
    std::cout << "Skybox cubemap loaded successfully!" << std::endl;
    skybox = new Skybox();
    skybox->cubemap = skyboxCubemap;
  } else {
    std::cerr << "Failed to load skybox cubemap!" << std::endl;
    delete skyboxCubemap;
    skyboxCubemap = nullptr;
  }

  // Initialize reflection renderer
  m_reflectionRenderer = std::make_unique<ReflectionRenderer>();

  // Create a simple reflection map texture (grayscale for reflection intensity)
  // This creates a 4x4 texture with a gradient pattern for reflection intensity
  unsigned char reflectionMapData[] = {
      255, 255, 255, 255, // White (full reflection)
      192, 192, 192, 255, // Light gray (75% reflection)
      128, 128, 128, 255, // Gray (50% reflection)
      64,  64,  64,  255, // Dark gray (25% reflection)

      192, 192, 192, 255, // Light gray (75% reflection)
      255, 255, 255, 255, // White (full reflection)
      64,  64,  64,  255, // Dark gray (25% reflection)
      128, 128, 128, 255, // Gray (50% reflection)

      128, 128, 128, 255, // Gray (50% reflection)
      64,  64,  64,  255, // Dark gray (25% reflection)
      255, 255, 255, 255, // White (full reflection)
      192, 192, 192, 255, // Light gray (75% reflection)

      64,  64,  64,  255, // Dark gray (25% reflection)
      128, 128, 128, 255, // Gray (50% reflection)
      192, 192, 192, 255, // Light gray (75% reflection)
      255, 255, 255, 255  // White (full reflection)
  };

  // Clean up existing reflection map if it exists
  if (reflectionMapTexture != 0) {
    glDeleteTextures(1, &reflectionMapTexture);
    reflectionMapTexture = 0;
  }

  // Generate and set up the reflection map texture
  glGenTextures(1, &reflectionMapTexture);
  glBindTexture(GL_TEXTURE_2D, reflectionMapTexture);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE,
               reflectionMapData);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glBindTexture(GL_TEXTURE_2D, 0);

  m_showMirror = false;
  if (m_showMirror) {
    std::cout << "Creating rear-view mirror" << std::endl;
    m_rearViewMirror = std::make_unique<Mirror>();
    if (!m_rearViewMirror->initialize()) {
      std::cerr << "Failed to initialize rear-view mirror!" << std::endl;
      m_rearViewMirror.reset(); // Clean up on failure
    }
  } else {
    m_rearViewMirror = nullptr;
  }
  std::cout << "Loading models" << std::endl;
  if (useSolarSystemScene) {
    solarSystemScene.init();
  } else {
    loadModels(std::string(cwd) + "/models", std::string(cwd) + "/bin/models");
  }
}

void Game3D::reset() {
  scene.clear();
  models.clear();
  modelPositions.clear();
  modelRotations.clear();
  modelScales.clear();
  modelNames.clear();

  const std::string modelsRoot = ResourceManager::root.empty()
                                      ? std::string(".")
                                      : ResourceManager::root;
  if (useSolarSystemScene) {
    solarSystemScene.init();
  } else {
    loadModels(modelsRoot + "/models", modelsRoot + "/bin/models");
  }
}
void Game3D::run() {
  lastFrame = static_cast<float>(glfwGetTime());

  while (!glfwWindowShouldClose(window)) {
    // TEMP DIAGNOSTIC: proves loop entry independent of the readback probe.
    if (loopEntryFrames < 4) {
      std::fprintf(stderr, "[loopentry] frame=%d shouldClose=%d\n",
                   loopEntryFrames,
                   (int)glfwWindowShouldClose(window));
      loopEntryFrames++;
    }
    // Timing
    float currentFrame = static_cast<float>(glfwGetTime());
    deltaTime = currentFrame - lastFrame;
    lastFrame = currentFrame;
    Timers::tick();
    processInput();

    // FPS calculation
    frameCount++;
    avgFrameTime += deltaTime;

    if (currentFrame - lastFPSUpdate >= 1.0f) { // Update every second
      fps = static_cast<int>(frameCount / (currentFrame - lastFPSUpdate));
      avgFrameTime /= frameCount;

      frameCount = 0;
      lastFPSUpdate = currentFrame;

      // Store frame times for history (last 100 frames)
      frameTimes.push_back(avgFrameTime * 1000.0f); // Convert to milliseconds
      if (frameTimes.size() > 100) {
        frameTimes.erase(frameTimes.begin());
      }

      avgFrameTime = 0.0f;
    }

    // Orbital mechanics are owned by the active scene (see SolarSystemScene).
    if (useSolarSystemScene) {
      planetShader.Use();
      planetShader.SetInteger(
          "useBlinnPhong",
          static_cast<int>(!usePhong)); // Remove the extra 'true' parameter
      solarSystemScene.update(deltaTime);
      solarSystemScene.render(planetShader);
    } else {
      auto &modelShader = ResourceManager::GetShader("model");
      modelShader.Use();
      modelShader.SetInteger("useBlinnPhong", static_cast<int>(!usePhong));
    }
    scene.update(deltaTime);

    // MIRROR PASS: Render rear-view to mirror framebuffer (if enabled)
    if (m_rearViewMirror && m_showMirror) {
      glm::mat4 projection = glm::perspective(
          glm::radians(camera.Zoom), (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT,
          0.1f, 1000.0f);

      m_rearViewMirror->renderMirrorView(
          camera.GetViewMatrix(), projection,
          [&](const glm::mat4 &mirrorView, const glm::mat4 &proj) {
            // Create temporary camera for mirror rendering
            Camera tempCamera = camera; // Copy current camera
            // Override the view matrix for mirror rendering
            renderer.renderWithCustomView(scene, tempCamera, mirrorView, proj);
          });
    }

    // MAIN PASS: Render scene to main framebuffer
    m_framebuffer->bind();
    glViewport(0, 0, m_framebufferSize.x, m_framebufferSize.y);
    m_framebuffer->clear(0.05f, 0.05f, 0.1f);
    glEnable(GL_DEPTH_TEST);

    // Configure reflection for models scene
    if (!useSolarSystemScene && skyboxCubemap) {
      renderer.useModelReflection = true;
      renderer.modelReflectivity =
          reflectionIntensity; // Use reflection intensity from UI
      renderer.skyboxTexture =
          skyboxCubemap->ID; // Use the skybox texture for reflections
    } else {
      renderer.useModelReflection =
          false; // Disable reflection for solar system scene
      renderer.modelReflectivity = 0.0f;
      renderer.skyboxTexture = 0;
    }

    // Configure refraction settings
    renderer.useModelRefraction = useRefraction;
    renderer.modelRefractionRatio = refractionRatio;

    renderer.render(scene, camera);

    // Render reflective objects
    if (m_reflectionRenderer && skyboxCubemap) {
      // Simple reflective cube at position (0, 5, -5)
      glm::mat4 model = glm::mat4(1.0f);
      model = glm::translate(model, glm::vec3(0.0f, 5.0f, -5.0f));
      model = glm::scale(model, glm::vec3(2.0f));

      glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom),
                                              (float)m_framebufferSize.x /
                                                  (float)m_framebufferSize.y,
                                              0.1f, 1000.0f);
      // Render with reflection map settings
      m_reflectionRenderer->renderReflection(
          model, camera.GetViewMatrix(), projection, camera.Position,
          skyboxCubemap->ID, reflectionIntensity, useReflectionMap,
          reflectionMapTexture);
    }

    // Render skybox last (if enabled) for performance
    if (skybox && solarSystemScene.useSkybox) {
      // Use the same projection as main camera
      glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom),
                                              (float)m_framebufferSize.x /
                                                  (float)m_framebufferSize.y,
                                              0.1f, 1000.0f);
      skybox->render(camera.GetViewMatrix(), projection);
    }

    // SCREEN PASS: Render framebuffer to screen with post-processing
    m_framebuffer->unbind();
    glViewport(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);

    // Draw the main scene
    m_postProcessShader->Use();
    m_postProcessShader->SetInteger("screenTexture", 0);
    m_framebuffer->bindColorTexture(0);
    m_screenQuad->draw();

    // Draw mirror overlay on top
    if (m_rearViewMirror && m_showMirror) {
      m_rearViewMirror->drawMirror(SCREEN_WIDTH, SCREEN_HEIGHT);
    }

    // GUI
    Gui::Start();

    // Reflection model selection window
    if (showReflectionWindow && m_reflectionRenderer) {
      ImGui::Begin("Reflection Model Selection", &showReflectionWindow);

      if (ImGui::Button("Toggle Reflection Window")) {
        showReflectionWindow = !showReflectionWindow;
      }

      // Model selection dropdown
      int currentIdx = m_reflectionRenderer->getCurrentModelIndex();
      std::string currentModel = m_reflectionRenderer->getCurrentModelName();

      if (ImGui::BeginCombo("Reflection Model", currentModel.c_str())) {
        for (int i = 0; i < m_reflectionRenderer->getModelCount(); i++) {
          std::string modelName = m_reflectionRenderer->getModelName(i);
          bool isSelected = (currentIdx == i);
          if (ImGui::Selectable(modelName.c_str(), isSelected)) {
            m_reflectionRenderer->setModelByIndex(i);
          }
          if (isSelected) {
            ImGui::SetItemDefaultFocus();
          }
        }
        ImGui::EndCombo();
      }

      ImGui::Text("Current model: %s", currentModel.c_str());

      ImGui::Separator();

      // Reflection map controls
      ImGui::Text("Reflection Settings:");
      ImGui::Checkbox("Use Reflection Map", &useReflectionMap);
      ImGui::Checkbox(
          "Use Model Reflections",
          &renderer.useModelReflection); // Toggle general model reflections
      ImGui::SliderFloat("Reflection Intensity", &reflectionIntensity, 0.0f,
                         2.0f, "%.2f");

      // Refraction controls
      ImGui::Separator();
      ImGui::Text("Refraction Settings:");
      ImGui::Checkbox("Use Model Refraction",
                      &useRefraction); // Toggle refractions
      ImGui::SliderFloat("Refraction Ratio", &refractionRatio, 0.0f, 1.0f,
                         "%.2f");

      ImGui::End();
    }

    if (ImGui::BeginMainMenuBar()) {
      if (ImGui::BeginMenu("Tools")) {
        ImGui::MenuItem("Reflection Models", nullptr, &showReflectionWindow);
        if (ImGui::MenuItem("Reflection Controls")) {
          showReflectionControls = !showReflectionControls;
        }
        ImGui::EndMenu();
      }
      ImGui::EndMainMenuBar();
    }

    // Additional reflection controls window
    if (showReflectionControls) {
      ImGui::Begin("Reflection Controls", &showReflectionControls);

      ImGui::Checkbox("Use Reflection Map", &useReflectionMap);
      ImGui::SliderFloat("Reflection Intensity", &reflectionIntensity, 0.0f,
                         2.0f, "%.2f");

      if (ImGui::Button("Toggle Reflection Window")) {
        showReflectionWindow = !showReflectionWindow;
      }

      ImGui::End();
    }

    Gui::Render();

    // TEMP DIAGNOSTIC (fbo probe): read back the scene FBO after the screen
    // pass and the default framebuffer after the swap, to distinguish a black
    // scene from a failed screen-pass blit. Writes one PPM per path on the
    // first N frames, then is inert.
    if (fboProbeFrames < 4) {
      static int fboProbeShaderId = -1;
      if (fboProbeShaderId < 0) fboProbeShaderId = m_postProcessShader->ID;
      const int w = (int)m_framebufferSize.x, h = (int)m_framebufferSize.y;
      std::vector<unsigned char> px((size_t)w * h * 3);
      // 1) FBO color attachment (what the screen pass should sample)
      m_framebuffer->bind();
      glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
      m_framebuffer->unbind();
      char p1[256];
      snprintf(p1, sizeof(p1), "/tmp/fboprobe_fbo_%d.ppm", fboProbeFrames);
      writePPM(p1, px.data(), w, h);
      // 2) default framebuffer (root window / what Xvfb captures)
      glReadBuffer(GL_BACK);
      glReadPixels(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, GL_RGB, GL_UNSIGNED_BYTE,
                   px.data());
      char p2[256];
      snprintf(p2, sizeof(p2), "/tmp/fboprobe_back_%d.ppm", fboProbeFrames);
      writePPM(p2, px.data(), SCREEN_WIDTH, SCREEN_HEIGHT);
      // 3) report the shader in use so a failed link can't be mistaken for
      //    a black scene
      std::fprintf(stderr, "[fboprobe] frame=%d fbo=%dx%d ppShader=%d\n",
                   fboProbeFrames, w, h, fboProbeShaderId);
      fboProbeFrames++;
    }

    glfwSwapBuffers(window);
    glfwPollEvents();
  }

  ResourceManager::Clear();
  Gui::Clean();
  glfwTerminate();
}
void Game3D::processInput() {
  if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
    glfwSetWindowShouldClose(window, true);

  static bool enterToggle = false;
  if (toggleKey(GLFW_KEY_ENTER, enterToggle)) {
    toggleCursor();
    std::cout << "Cursor mode toggled: "
              << (cursorEnabled ? "Enabled" : "Disabled") << std::endl;
  }

  static bool perfToggle = false;
  if (toggleKey(GLFW_KEY_F1, perfToggle)) {
    showPerformanceOverlay = !showPerformanceOverlay;
    std::cout << "Performance overlay: "
              << (showPerformanceOverlay ? "ON" : "OFF") << std::endl;
  }

  if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
    camera.ProcessKeyboard(Camera_Movement::CAMERA_FORWARD, deltaTime);
  if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
    camera.ProcessKeyboard(Camera_Movement::CAMERA_BACKWARD, deltaTime);
  if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
    camera.ProcessKeyboard(Camera_Movement::CAMERA_LEFT, deltaTime);
  if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
    camera.ProcessKeyboard(Camera_Movement::CAMERA_RIGHT, deltaTime);
  if (glfwGetKey(window, GLFW_KEY_P) == GLFW_PRESS) {
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  now.time_since_epoch())
                  .count();
    m_framebuffer->screenshot("screenshot_" + std::to_string(ms) + ".png");
  }
  toggleKey(GLFW_KEY_B, usePhong);
  static bool lastSrgbToggle = false;
  static bool srgbToggle = false;
  toggleKey(GLFW_KEY_R, srgbToggle);
  if (srgbToggle != lastSrgbToggle) {
    lastSrgbToggle = srgbToggle;
    if (srgbToggle) {
      glEnable(GL_FRAMEBUFFER_SRGB);
    } else {
      glDisable(GL_FRAMEBUFFER_SRGB);
    }
  }

  // Toggle reflection window with F2
  static bool reflectionWindowToggle = false;
  static bool lastReflectionWindowToggle = false;
  toggleKey(GLFW_KEY_F2, reflectionWindowToggle);
  if (reflectionWindowToggle != lastReflectionWindowToggle) {
    lastReflectionWindowToggle = reflectionWindowToggle;
    showReflectionWindow = !showReflectionWindow;
  }
}

void Game3D::mouse_callback([[maybe_unused]] double xposIn, double yposIn) {
  float xpos = static_cast<float>(xposIn);
  float ypos = static_cast<float>(yposIn);

  if (firstMouse) {
    lastX = xpos;
    lastY = ypos;
    firstMouse = false;
  }

  float xoffset = xpos - lastX;
  float yoffset =
      lastY - ypos; // reversed since y-coordinates go from bottom to top

  lastX = xpos;
  lastY = ypos;

  if (!cursorEnabled) {
    camera.ProcessMouseMovement(xoffset, yoffset);
  }
}

void Game3D::scroll_callback(double /*xoffset*/, double yoffset) {
  camera.ProcessMouseScroll(static_cast<float>(yoffset));
}

bool Game3D::toggleKey(int key, bool &toggleState) {
  bool keyCurrentlyPressed = glfwGetKey(window, key) == GLFW_PRESS;

  if (!keyWasPressed[key] && keyCurrentlyPressed) {
    toggleState = !toggleState;
    keyWasPressed[key] = true;
    return true;
  } else if (keyWasPressed[key] && !keyCurrentlyPressed) {
    keyWasPressed[key] = false;
  }

  return false;
}

void Game3D::toggleCursor() {
  cursorEnabled = !cursorEnabled;
  glfwSetInputMode(window, GLFW_CURSOR,
                   cursorEnabled ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);

  if (!cursorEnabled) {
    firstMouse = true;
  }
}

bool Game3D::loadModel(const std::string &name, const std::string &relativePath,
                       const std::string &modelRoot, const std::string &binRoot,
                       const glm::vec3 &position, const glm::vec3 &rotation,
                       const glm::vec3 &scale) {
  auto findModelPath = [&](const std::string &relPath) -> std::string {
    std::string regular = modelRoot + "/" + relPath;
    std::string bin = binRoot + "/" + relPath;
    if (std::ifstream(regular).good())
      return regular;
    if (std::ifstream(bin).good())
      return bin;
    return regular; // fallback, will fail on open
  };

  try {
    std::string path = findModelPath(relativePath);
    std::ifstream file(path);
    if (!file.good()) {
      std::cout << "Model file not found or unreadable: " << path << std::endl;
      return false;
    }

    auto entity = std::make_unique<Entity>();
    auto model = new m3D::Model(path);
    entity->addComponent<ModelComponent>(model);
    entity->addComponent<TransformComponent>(position, rotation, scale);
    scene.addEntity(std::move(entity));

    modelNames.push_back(name);
    std::cout << "Loaded model: " << name << " from " << path << std::endl;
    return true;

  } catch (const std::exception &e) {
    std::cout << "Error loading model " << name << ": " << e.what()
              << std::endl;
    return false;
  }
}

void Game3D::loadModels(const std::string &modelBasePath,
                        const std::string &binModelBasePath) {
  std::cout << "Starting to load models using Scene class..." << std::endl;

  struct ModelData {
    std::string name;
    std::string relPath;
    glm::vec3 position;
    glm::vec3 rotation;
    glm::vec3 scale;
  };

  std::vector<ModelData> modelsToLoad = {
      {"Backpack", "backpack/backpack.obj", glm::vec3(0.0f, 1.5f, 0.0f),
       glm::vec3(0), glm::vec3(1.0f)},
      {"Mansion", "low_poly_mansion__house/scene.gltf",
       glm::vec3(-10.0f, -0.5f, -10.0f), glm::vec3(0.0f, 245.0f, 0.0f),
       glm::vec3(0.00625f)},
      //{"Tiptup", "n64/Tiptup/ObjectTortRunner.obj", glm::vec3(13.0f,
      // 0.0f, 5.0f), glm::vec3(0.0f, 180.0f, 0.0f), glm::vec3(0.5f)},
      {"Solar System", "solar_system_model_orrery/scene.gltf",
       glm::vec3(0.0f, 0.0f, 18.0f), glm::vec3(0.0f, 0.0f, 0.0f),
       glm::vec3(0.1f)},
      {"Model", "koseki_bijou/Model.glb", glm::vec3(-1.0f, 0.0f, 5.0f),
       glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(3.0f)},
      //        {"ModelH", "hakos_baelz_3d_model_-_mmd_download/scene.gltf",
      //        glm::vec3(2.0f, 0.0f, 3.0f), glm::vec3(0.0f, 0.0f, 0.0f),
      //        glm::vec3(2.0f)},
      {"ModelM", "hatsune_miku.glb", glm::vec3(-4.0f, 1.0f, 9.0f),
       glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(3.4f)},
      {"Island",
       "GameCube - The Legend of Zelda The Wind Waker - Windfall Island Lenzos "
       "Shop/Lenzos Shop.obj",
       glm::vec3(8.0f, 0.0f, -1.0f), glm::vec3(0.0f, 5.0f, 0.0f),
       glm::vec3(0.2f)},
      {"Bird",
       "GameCube - The Legend of Zelda The Wind Waker - Medli/MediBody.dae",
       glm::vec3(3.0f, 8.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f),
       glm::vec3(0.1f)},
      {"Pirate",
       "GameCube - The Legend of Zelda The Wind Waker - Pirate Ship "
       "Interior/Pirate Ship Interior.dae",
       glm::vec3(6.0f, 2.0f, 9.0f), glm::vec3(0.0f, 0.0f, 0.0f),
       glm::vec3(0.003f)},
  };

  for (const auto &m : modelsToLoad) {
    loadModel(m.name, m.relPath, modelBasePath, binModelBasePath, m.position,
              m.rotation, m.scale);
  }
}

static void framebufferSizeCallback(GLFWwindow * /*window*/, int width,
                                    int height) {
  glViewport(0, 0, width, height);
}
