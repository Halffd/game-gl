#include "SolarSystemScene.h"

// Full Shader definition first: several engine headers (Scene.h via
// Component.h) only forward-declare Shader, and GetShader() returns a
// complete Shader&.
#include "render/Shader.h"

#include "render/primitives/curved/Sphere.h"
#include "asset/ResourceManager.h"
#include "asset/Cubemap.h"
#include "render/Renderer3D.h"
#include "render/primitives/basic/Cube.h"
#include "scene/Scene.h"
#include "render/space/Star.h"
#include "render/space/Planet.h"
// GLFW and glad come after the engine headers, matching Game3D.cpp: those
// headers pull in the GL loader, and glad must not be included twice.
#include <GLFW/glfw3.h>
#include <glad/glad.h>
#include <random>
#include <cstdlib>

// Screen size used to place the generated star field; mirrors Game3D.
static const unsigned SCENE_SCREEN_WIDTH = 1600;
static const unsigned SCENE_SCREEN_HEIGHT = 900;

void SolarSystemScene::init() {
  std::cout << "Initializing Solar System Scene with Physics" << std::endl;

  // Physical constants
  const float AU = 1.496e11f;          // Astronomical Unit (meters)
  const float EARTH_MASS = 5.972e24f;  // Earth mass (kg)
  const float EARTH_RADIUS = 6.371e6f; // Earth radius (m)
  const float SOLAR_MASS = 1.989e30f;  // Solar mass (kg)
  const float SOLAR_RADIUS = 6.957e8f; // Solar radius (m)
  const float DAY = 86400.0f;          // Day in seconds
  const float YEAR = 365.25f * DAY;    // Year in seconds
  const float PI = 3.14159265359f;

  // Display scale factors (for visualization)
  const float DISTANCE_SCALE = 1.0f / (AU / 50.0f); // 1 AU = 50 units in scene
  const float SIZE_SCALE = 1.0f / 1e7f; // Scale radii for visibility

  // Load shaders
  ResourceManager::LoadShader("star.vs", "star.fs", nullptr, "star");
  ResourceManager::LoadShader("planet.vs", "planet.fs", nullptr, "planet");
  ResourceManager::LoadShader("glow.vs", "glow.fs", nullptr, "glow");
  ResourceManager::LoadShader("corona.vs", "corona.fs", nullptr, "corona");
  ResourceManager::LoadShader("limb_darkening.vs", "limb_darkening.fs", nullptr,
                              "limb_darkening");
  // Additional shaders needed for star effects
  ResourceManager::LoadShader("blur.vs", "blur.fs", nullptr, "blur");
  ResourceManager::LoadShader("bloom.vs", "bloom.fs", nullptr, "bloom");

  // Assign loaded shaders to member variables
  planetShader = &ResourceManager::GetShader("planet");

  // Create shared sphere mesh
  auto sphere =
      std::make_shared<m3D::Sphere>("Sphere", glm::vec3(0.0f), glm::vec3(0.0f),
                                    glm::vec3(1.0f), glm::vec3(1.0f));
  sphereMesh = sphere->getMesh();

  // Setup projection matrix
  glm::mat4 projection = glm::perspective(
      glm::radians(45.0f), (float)SCENE_SCREEN_WIDTH / (float)SCENE_SCREEN_HEIGHT, 0.1f,
      10000.0f);

  // ========== THE SUN ==========
  Star *sun = new Star(SOLAR_MASS, SOLAR_RADIUS,
                       25.05f * DAY, // Rotation period
                       0.0f,         // No axial tilt
                       1.0f,         // Solar luminosity (normalized)
                       5778.0f,      // Surface temperature (K) - G-type star
                       sphereMesh);

  sun->SetPosition(glm::vec3(0.0f, 0.0f, 0.0f));
  sun->SetColor(glm::vec3(1.0f, 0.9f, 0.7f));

  // Store sun reference for lighting
  celestialBodies.push_back(sun);

  // Setup renderer lighting from sun
  renderer.pointLight.enabled = true;
  renderer.pointLight.position = sun->GetPosition();
  renderer.pointLight.diffuse = sun->GetColor();
  renderer.pointLight.specular = glm::vec3(1.0f, 1.0f, 0.9f);
  renderer.pointLight.linear = 0.0001f;
  renderer.pointLight.quadratic = 0.000001f;

  // ========== MERCURY ==========
  Planet *mercury =
      new Planet(3.3011e23f,           // Mass (kg)
                 2.4397e6f,            // Radius (m)
                 1407.6f * 3600.0f,    // Rotation period (58.6 Earth days)
                 0.034f * PI / 180.0f, // Axial tilt (0.034°)
                 sun,                  // Parent body
                 87.969f * DAY,        // Orbital period
                 0.387f * AU,          // Semi-major axis
                 0.2056f,              // Eccentricity (high!)
                 7.005f * PI / 180.0f, // Inclination
                 sphereMesh,
                 29.124f * PI / 180.0f, // Argument of periapsis
                 48.331f * PI / 180.0f, // Longitude of ascending node
                 0.0f                   // Mean anomaly at epoch
      );

  mercury->SetColor(glm::vec3(0.7f, 0.6f, 0.5f));
  mercury->SetRelativisticFactor(1.0f); // Enable GR precession
  celestialBodies.push_back(mercury);

  // ========== VENUS ==========
  Planet *venus =
      new Planet(4.8675e24f, 6.0518e6f,
                 -5832.5f * 3600.0f,    // Retrograde rotation (negative)
                 177.36f * PI / 180.0f, // Nearly upside down
                 sun, 224.701f * DAY, 0.723f * AU,
                 0.0067f, // Nearly circular
                 3.39f * PI / 180.0f, sphereMesh, 54.884f * PI / 180.0f,
                 76.680f * PI / 180.0f, 0.0f);

  venus->SetColor(glm::vec3(0.9f, 0.7f, 0.5f));
  celestialBodies.push_back(venus);

  // ========== EARTH ==========
  Planet *earth = new Planet(EARTH_MASS, EARTH_RADIUS,
                             DAY,                  // 24 hours
                             23.44f * PI / 180.0f, // Axial tilt (23.44°)
                             sun,
                             YEAR,    // 365.25 days
                             AU,      // 1 AU
                             0.0167f, // Low eccentricity
                             0.0f,    // Reference plane
                             sphereMesh, 102.94f * PI / 180.0f, 0.0f, 0.0f);

  earth->SetColor(glm::vec3(0.2f, 0.5f, 0.9f));
  celestialBodies.push_back(earth);

  // ========== MOON (Earth's satellite) ==========
  Planet *moon =
      new Planet(7.342e22f, 1.737e6f,
                 27.322f * DAY, // Tidally locked
                 1.54f * PI / 180.0f,
                 earth, // Orbits Earth!
                 27.322f * DAY,
                 3.844e8f, // 384,400 km
                 0.0549f, 5.145f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);

  moon->SetColor(glm::vec3(0.7f, 0.7f, 0.7f));
  earth->AddSatellite(moon);
  celestialBodies.push_back(moon);

  // ========== MARS ==========
  Planet *mars =
      new Planet(6.4171e23f, 3.3895e6f,
                 24.6229f * 3600.0f, // ~24.6 hours
                 25.19f * PI / 180.0f, sun,
                 686.98f * DAY, // ~1.88 Earth years
                 1.524f * AU, 0.0934f, 1.850f * PI / 180.0f, sphereMesh,
                 286.502f * PI / 180.0f, 49.558f * PI / 180.0f, 0.0f);

  mars->SetColor(glm::vec3(0.8f, 0.4f, 0.2f));
  celestialBodies.push_back(mars);

  // Mars moons
  Planet *phobos = new Planet(
      1.0659e16f, 11.267e3f, 7.65f * 3600.0f, 0.0f, mars, 7.65f * 3600.0f,
      9.376e6f, 0.0151f, 1.093f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  phobos->SetColor(glm::vec3(0.5f, 0.3f, 0.2f));
  mars->AddSatellite(phobos);
  celestialBodies.push_back(phobos);

  Planet *deimos = new Planet(
      1.4762e15f, 6.2e3f, 30.3f * 3600.0f, 0.0f, mars, 30.3f * 3600.0f,
      2.3459e7f, 0.00033f, 1.793f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  deimos->SetColor(glm::vec3(0.4f, 0.2f, 0.1f));
  mars->AddSatellite(deimos);
  celestialBodies.push_back(deimos);

  // ========== JUPITER ==========
  Planet *jupiter =
      new Planet(1.8982e27f,       // Massive!
                 6.9911e7f,        // Large radius
                 9.925f * 3600.0f, // Fast rotation (~10 hours)
                 3.13f * PI / 180.0f, sun,
                 11.862f * YEAR, // ~12 Earth years
                 5.204f * AU, 0.0489f, 1.303f * PI / 180.0f, sphereMesh,
                 273.867f * PI / 180.0f, 100.464f * PI / 180.0f, 0.0f);

  jupiter->SetColor(glm::vec3(0.9f, 0.8f, 0.6f));
  celestialBodies.push_back(jupiter);

  // Galilean moons
  Planet *io = new Planet(8.9319e22f, 1.8216e6f, 42.5f * 3600.0f, 0.0f, jupiter,
                          42.5f * 3600.0f, 4.217e8f, 0.0041f,
                          0.05f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  io->SetColor(glm::vec3(1.0f, 0.8f, 0.2f));
  jupiter->AddSatellite(io);
  celestialBodies.push_back(io);

  Planet *europa = new Planet(
      4.7998e22f, 1.5608e6f, 85.2f * 3600.0f, 0.0f, jupiter, 85.2f * 3600.0f,
      6.711e8f, 0.009f, 0.47f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  europa->SetColor(glm::vec3(0.6f, 0.6f, 0.8f));
  jupiter->AddSatellite(europa);
  celestialBodies.push_back(europa);

  Planet *ganymede = new Planet(
      1.4819e23f, 2.6341e6f, 172.0f * 3600.0f, 0.0f, jupiter, 172.0f * 3600.0f,
      1.0704e9f, 0.0013f, 0.2f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  ganymede->SetColor(glm::vec3(0.7f, 0.7f, 0.6f));
  jupiter->AddSatellite(ganymede);
  celestialBodies.push_back(ganymede);

  Planet *callisto = new Planet(
      1.0759e23f, 2.4103e6f, 400.5f * 3600.0f, 0.0f, jupiter, 400.5f * 3600.0f,
      1.8827e9f, 0.0074f, 0.19f * PI / 180.0f, sphereMesh, 0.0f, 0.0f, 0.0f);
  callisto->SetColor(glm::vec3(0.5f, 0.4f, 0.3f));
  jupiter->AddSatellite(callisto);
  celestialBodies.push_back(callisto);

  // ========== SATURN ==========
  Planet *saturn =
      new Planet(5.6834e26f, 5.8232e7f,
                 10.656f * 3600.0f, // ~10.7 hours
                 26.73f * PI / 180.0f, sun,
                 29.457f * YEAR, // ~29.5 years
                 9.537f * AU, 0.0565f, 2.485f * PI / 180.0f, sphereMesh,
                 339.392f * PI / 180.0f, 113.665f * PI / 180.0f, 0.0f);

  saturn->SetColor(glm::vec3(0.9f, 0.9f, 0.7f));

  // Add Saturn's iconic rings
  Texture2D ringTexture =
      ResourceManager::LoadTexture2D("saturn_rings.png", "", true);
  saturn->EnableRings(ringTexture.ID, 7.4e7f * SIZE_SCALE, 1.4e8f * SIZE_SCALE);

  celestialBodies.push_back(saturn);

  // ========== URANUS ==========
  Planet *uranus = new Planet(
      8.6810e25f, 2.5362e7f,
      17.24f * 3600.0f,     // Retrograde rotation
      97.77f * PI / 180.0f, // Extreme tilt (sideways!)
      sun, 84.011f * YEAR, 19.191f * AU, 0.04717f, 0.773f * PI / 180.0f,
      sphereMesh, 96.998857f * PI / 180.0f, 74.006f * PI / 180.0f, 0.0f);

  uranus->SetColor(glm::vec3(0.6f, 0.8f, 0.9f));
  celestialBodies.push_back(uranus);

  // ========== NEPTUNE ==========
  Planet *neptune = new Planet(
      1.02413e26f, 2.4622e7f, 16.11f * 3600.0f, 28.32f * PI / 180.0f, sun,
      164.79f * YEAR, 30.07f * AU, 0.008678f, 1.767f * PI / 180.0f, sphereMesh,
      273.187f * PI / 180.0f, 131.784f * PI / 180.0f, 0.0f);

  neptune->SetColor(glm::vec3(0.2f, 0.3f, 0.9f));
  celestialBodies.push_back(neptune);

  // ========== PLUTO (Dwarf Planet) ==========
  Planet *pluto = new Planet(1.303e22f, 1.188e6f,
                             153.3f * 3600.0f,      // 6.4 Earth days
                             122.53f * PI / 180.0f, // Extreme tilt
                             sun,
                             248.09f * YEAR, // ~248 years!
                             39.482f * AU,
                             0.2488f,              // Very eccentric
                             17.16f * PI / 180.0f, // Highly inclined
                             sphereMesh, 113.834f * PI / 180.0f,
                             110.299f * PI / 180.0f, 0.0f);

  pluto->SetColor(glm::vec3(0.8f, 0.7f, 0.6f));
  celestialBodies.push_back(pluto);

  // ========== ASTEROID BELT ==========
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_real_distribution<float> asteroidRadiusDist(
      2.2f * AU, 3.2f * AU); // Between Mars and Jupiter
  std::uniform_real_distribution<float> angleDist(0.0f, 2.0f * PI);
  std::uniform_real_distribution<float> inclinationDist(0.0f,
                                                        20.0f * PI / 180.0f);
  std::uniform_real_distribution<float> eccentricityDist(0.0f, 0.3f);
  std::uniform_real_distribution<float> asteroidSizeDist(
      100.0f, 500000.0f); // 100m to 500km

  std::cout << "Generating " << maxAsteroids << " asteroids..." << std::endl;

  for (int i = 0; i < maxAsteroids; ++i) {
    float semiMajor = asteroidRadiusDist(gen);
    float eccentricity = eccentricityDist(gen);
    float inclination = inclinationDist(gen);
    float size = asteroidSizeDist(gen);
    float meanAnomaly = angleDist(gen);

    // Orbital period from Kepler's third law: T² ∝ a³
    float orbitalPeriod =
        2.0f * PI * sqrtf(powf(semiMajor, 3.0f) / (6.674e-11f * SOLAR_MASS));

    Planet *asteroid = new Planet(1e12f, // ~1 billion kg (small)
                                  size,
                                  12.0f * 3600.0f, // Random fast rotation
                                  angleDist(gen),  // Random tilt
                                  sun, orbitalPeriod, semiMajor, eccentricity,
                                  inclination, sphereMesh,
                                  angleDist(gen), // Random periapsis
                                  angleDist(gen), // Random ascending node
                                  meanAnomaly);

    asteroid->SetColor(glm::vec3(0.3f, 0.25f, 0.2f));
    celestialBodies.push_back(asteroid);
  }

  // ========== KUIPER BELT ==========
  std::uniform_real_distribution<float> kuiperRadiusDist(30.0f * AU,
                                                         50.0f * AU);
  std::uniform_real_distribution<float> kuiperSizeDist(
      50000.0f, 1000000.0f); // 50km to 1000km
  std::uniform_real_distribution<float> kuiperInclinationDist(0.0f, 30.0f * PI /
                                                                        180.0f);

  std::cout << "Generating " << maxKuiperBeltObjects
            << " Kuiper Belt objects..." << std::endl;

  for (int i = 0; i < maxKuiperBeltObjects; ++i) {
    float semiMajor = kuiperRadiusDist(gen);
    float eccentricity = eccentricityDist(gen);
    float inclination = kuiperInclinationDist(gen);
    float size = kuiperSizeDist(gen);
    float meanAnomaly = angleDist(gen);

    float orbitalPeriod =
        2.0f * PI * sqrtf(powf(semiMajor, 3.0f) / (6.674e-11f * SOLAR_MASS));

    Planet *kbo =
        new Planet(5e20f, // ~500 billion kg
                   size, 18.0f * 3600.0f, angleDist(gen), sun, orbitalPeriod,
                   semiMajor, eccentricity, inclination, sphereMesh,
                   angleDist(gen), angleDist(gen), meanAnomaly);

    kbo->SetColor(glm::vec3(0.4f, 0.35f, 0.3f));
    celestialBodies.push_back(kbo);
  }

  // ========== DISTANT STARS (Background) ==========
  std::uniform_real_distribution<float> starPosDist(-1.0f, 1.0f);
  std::uniform_real_distribution<float> starTempDist(3000.0f, 40000.0f);
  std::uniform_real_distribution<float> starMassDist(0.1f * SOLAR_MASS,
                                                     50.0f * SOLAR_MASS);
  std::uniform_real_distribution<float> starRadiusDist(0.1f * SOLAR_RADIUS,
                                                       100.0f * SOLAR_RADIUS);
  float starFieldRadius = 5000.0f * AU; // Very far away

  std::cout << "Generating " << maxDistantStars << " background stars..."
            << std::endl;

  for (int i = 0; i < maxDistantStars; ++i) {
    // Random position on celestial sphere
    glm::vec3 starDirection = glm::normalize(
        glm::vec3(starPosDist(gen), starPosDist(gen), starPosDist(gen)));
    glm::vec3 starPosition = starDirection * starFieldRadius;

    float temp = starTempDist(gen);
    float mass = starMassDist(gen);
    float radius = starRadiusDist(gen);

    // Calculate luminosity based on mass-luminosity relation: L ∝ M^3.5
    float luminosity = powf(mass / SOLAR_MASS, 3.5f);

    Star *backgroundStar =
        new Star(mass, radius,
                 (10.0f + (rand() % 100)) * DAY, // Random rotation 10-110 days
                 0.0f, luminosity, temp, sphereMesh);

    backgroundStar->SetPosition(starPosition);

    // Disable expensive effects for distant stars would go here
    // Currently not implemented in Star class

    celestialBodies.push_back(backgroundStar);
  }

  std::cout << "Solar System scene initialized with " << celestialBodies.size()
            << " celestial bodies" << std::endl;
}
void SolarSystemScene::update(float deltaTime) {
  // Apply time scale
  float scaledDeltaTime = deltaTime * timeScale;

  // Update all celestial bodies
  for (auto *body : celestialBodies) {
    body->Update(scaledDeltaTime);
  }

  // Update sun position for lighting (if sun moved)
  if (!celestialBodies.empty()) {
    CelestialBody *sun = celestialBodies[0]; // First body is the Sun
    renderer.pointLight.position = sun->GetPosition();
  }
}

void SolarSystemScene::render(Shader &shader) {
  // Setup camera and projection
  glm::mat4 projection = glm::perspective(
      glm::radians(camera.Zoom), (float)SCENE_SCREEN_WIDTH / (float)SCENE_SCREEN_HEIGHT,
      0.1f, 10000.0f);
  glm::mat4 view = camera.GetViewMatrix();

  shader.Use();
  shader.SetMatrix4("projection", projection);
  shader.SetMatrix4("view", view);
  shader.SetVector3f("viewPos", camera.Position);

  // Render all celestial bodies
  for (auto *body : celestialBodies) {
    // Check if it's a Star or Planet for specialized rendering
    if (Star *star = dynamic_cast<Star *>(body)) {
      star->Draw(shader);
    } else if (Planet *planet = dynamic_cast<Planet *>(body)) {
      planet->Draw(shader);
    } else {
      body->Draw(shader);
    }
  }
}
