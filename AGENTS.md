# Repository Guidelines

## Project Overview

`game-gl` is a C++23 OpenGL game engine + graphics sandbox, built as a learning
platform (LearnOpenGL-derived) that has evolved into a **script-driven engine**:
game logic lives in `.hv` (Havel) scripts, the C++ side provides GLFW/OpenGL
rendering, an object/camera binding surface, and the per-frame loop.

Single executable target `GameEngine` → `bin/GameEngine`. Vendored deps
(`include_libs/`: ImGui, glad, stb, tinyexpr, glm).

## Architecture & Data Flow

### Two parallel engines

| Layer | Role | State |
|---|---|---|
| `Game` (`src/game/Game.cpp`) | Legacy 2D Breakout: `GameState` enum, levels, particle effects | Dead code path — not reachable from `main.cpp` |
| `GameRuntime` (`src/game/GameRuntime.cpp`) | 2D script sandbox | Current — driven by `scripts/pong.hv`, `snake.hv` |
| `GameRuntime3D` (`src/game/GameRuntime3D.cpp`) | 3D script sandbox | Current — driven by `scripts/fps.hv` |
| `Game3D` (`src/game/Game3D.cpp`, ~1060 lines) | Monolithic C++ demo: solar system / model viewer with reflection, mirror, skybox | Default mode, hardcoded loop |
| `GraphApp` (`src/graph/`) | Standalone 2D/3D graphing app | `--graph` mode |

**Key architectural fact:** for `pong` / `snake` / `fps` modes **all game logic
is in the Havel script**; the C++ `GameRuntime`/`GameRuntime3D` classes only own
object lists, a camera, shaders and the frame timing. The loop itself is
implemented *inside a Havel binding* — `runtime_run` / `runtime_run3d`
(`src/game/HavelIntegration.cpp`) call back into script `init/input/update/render`
functions each frame.

### Startup flow (`src/main.cpp`)

```
HavelScriptIntegration havel;
havel.initialize();
havel.registerDefaultBindings();          // print/get_fps/get_level/... → Game*
mode dispatch:
  --script-test   → executeFile("scripts/test.hv"); exit
  pong | snake    → GameRuntime; registerRuntimeBindings(rt);
                    executeFile("scripts/<mode>.hv"); callFunction("runtime_run")
  fps             → GameRuntime3D; registerRuntime3DBindings(rt3d);
                    executeFile("scripts/fps.hv"); callFunction("runtime_run3d")
  default|3d|--models → Game3D game; init(); setGameEngineContext(&game);
                        executeFile("scripts/test.hv"); game.run()
  --graph         → GraphApp app; app.run()
```

### Havel integration (`src/game/HavelIntegration.{h,cpp}`, ~530 lines)

- Pimpl over the **Havel C API** (`havel.h`): `havel_newstate/close/loadfile/
  getglobal/pcall/pushstring/…` from the `havel/` git submodule (linked as
  pre-built static libs `libhavel_{core,lang,modules,gui,extension_runtime}.a`).
- **All bindings are string-in / string-out**
  (`std::function<std::string(std::vector<std::string>)>`); numeric args are
  parsed with `std::stof`/`std::stoi` inside the C++ callback. Values come back
  as strings — e.g. `obj_set_x(str(id), str(x))`.
- Binding sets: `registerDefaultBindings()` (2D game context),
  `registerRuntimeBindings(GameRuntime*)` (2D script sandbox),
  `registerRuntime3DBindings(GameRuntime3D*)` (3D sandbox, incl. framebuffer,
  model loading, ImGui hooks, sound stub).
- Convention for a script: optional `fn init()`, `fn input()`, `fn update(dt)`,
  `fn render()`; the engine drives them from `runtime_run`/`runtime_run3d`.

### Render pipeline (`Game3D::run`)

input → orbital/scene physics update (`scene.update(dt)`) → optional mirror pass
(`Renderer3D::renderWithCustomView` into a mirror FBO) → **main pass** into
`m_framebuffer` (scene, reflection cube, skybox last) → **screen pass** with the
`fb` post-process shader → ImGui `Gui::Start()` … `Gui::Render()` → swap.

Shaders are loaded through `ResourceManager` (`src/asset/ResourceManager.cpp`),
which resolves `shaders/<f>` against `cwd`, `<root>/shaders/<f>`, and
`<root>/bin/shaders/<f>`. Engine sets `root` from cwd in `Game3D::init`.

`GameRuntime3D::endFrame()` performs the actual `renderer.render(scene, camera)`
+ swap, so a script's `render()` (including ImGui windows) runs before composition.

### Scene graph

`src/scene/Scene.h` keeps **two parallel containers**: an ECS path
(`vector<unique_ptr<Entity>>` with `Component`/`TransformComponent`/
`ModelComponent`/`PrimitiveShapeComponent`) and a classic object path
(`vector<shared_ptr<SceneObject>>`, `ModelObject : SceneObject`). Renderers accept
`Scene&` + `Camera&`.

## Key Directories

| Path | Contents |
|---|---|
| `src/main.cpp` | Entry point and CLI mode dispatch |
| `src/game/` | `Game` (legacy Breakout), `GameRuntime`, `GameRuntime3D`, `Game3D`, `HavelIntegration` |
| `src/render/` | `Renderer3D`, `Shader`, `Framebuffer`, `Model`, `Skybox`, `ReflectionRenderer`, `primitives/` (Cube/Sphere/… geometry) |
| `src/scene/` | Scene containers, entity/component types, transforms |
| `src/asset/` | `ResourceManager` (singleton), `Texture1D/2D/3D`, `Cubemap`, `Animation`, `TilemapManager` |
| `src/effects/` | `ParticleGenerator`, `PostProcessor` (PostProcessor unused) |
| `src/ui/` | ImGui lifecycle wrapper `Gui` (`Init/Start/Render/Clean`) |
| `src/graph/` | `GraphApp`, `Graph2D`, `Graph3D`, `VectorField` |
| `src/input/` | `Input.h` edge-detect key helpers (header-only, include once) |
| `src/util/` | math, logging, filesystem helpers |
| `include/` | Public headers incl. a self-contained `include/math/` library and its **unbuilt** tests |
| `include_libs/` | Vendored ImGui, glad, stb, tinyexpr, glm |
| `scripts/` | Havel scripts: `pong.hv`, `snake.hv`, `fps.hv`, `test*.hv`, `*_ai.hv` |
| `shaders/` | `*.vs`/`*.fs` pairs plus `sprite/`, `model/`, `light/` |
| `resources → bin/` | `textures/`, `models/`, `levels/`, `audio/` (copied at configure time) |
| `test/` | Unbuilt LearnOpenGL scratch programs — **not part of the build** |
| `havel/` | Git submodule: the Havel scripting language implementation |

## Development Commands

```bash
# Prerequisites (Arch): qt6-base opencv glfw-x11 assimp tesseract leptonica \
#   libxfixes libxrandr libxinerama libxcomposite libxtst libxi ncurses dbus \
#   pcre2 openssl libffi cmake

# 1. Havel static libs FIRST — root CMake hard-errors without them:
cd havel && ./build.sh 6 build && cd ..

# 2. Configure + build (debug is the default CMAKE_BUILD_TYPE):
./build.sh                 # cmake -S . -B build && cmake --build build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j

# 3. Run (from repo root so ResourceManager finds assets; bin/ has copies):
./bin/GameEngine                 # solar-system scene (default)
./bin/GameEngine pong            # 2D scripted Pong
./bin/GameEngine snake           # 2D scripted Snake
./bin/GameEngine fps             # 3D scripted FPS demo
./bin/GameEngine 3d | --models   # demo scenes
./bin/GameEngine --graph         # graphing app
./bin/GameEngine --script-test   # run scripts/test.hv, exit
```

Useful CMake options: `-DENABLE_HAVEL_LANG=OFF` (skip Havel libs — some scripts
stop working), `-DENABLE_WARNINGS=OFF`, `-DENABLE_VERBOSE=OFF`.

Cross-builds: `./build.sh linux` (tarball into `bin/linux/`),
`./build.sh windows 64` (MinGW). The `Makefile` targets, `wasm.bat`,
`gcc.bat`, `toolchain.cmake`, and `cmake/modules/` are legacy/inconsistent with
the current build — **prefer direct cmake or `./build.sh`**.

## Code Conventions & Common Patterns

- **Formatting**: 4-space indent, `Allman`-ish braces on new lines for
  functions, attached for control flow (see `src/game/GameRuntime.cpp`,
  `src/main.cpp`). C++23 (`requires` clauses, designated init in places).
- **Naming**: types `PascalCase`; functions/methods `lowerCamelCase`; members
  `m_`-prefixed in newer code (`m_framebuffer`, `m_screenQuad`) and unprefixed
  in older legacy files; constants/enums `SCREAMING_CASE`.
- **Bindings are stringly-typed.** Adding a Havel-visible function means:
  `registerFunction("name", [](std::vector<std::string> args) -> std::string {...})`
  inside the matching `register*Bindings` block in
  `src/game/HavelIntegration.cpp`. Keep numeric parsing (`std::stof`) defensive
  when a value can be absent.
- **Assets go through `ResourceManager`**, never `stb_image`/shader code inline.
  Add new shaders under `shaders/` and load with `ResourceManager::LoadShader`
  so the `<root>/shaders` fallback works.
- **Input uses edge detect** (`toggleKey` in `src/input/Input.h` /
  `Game3D::toggleKey`) for toggles; polling for held keys reads GLFW directly.
- **Lifetime**: raw pointers for engine-wide singletons (`ResourceManager`,
  `Camera::GetInstance()`); `unique_ptr`/`shared_ptr` in scene containers.
- Script-side (Havel) style: `fn name(args) { … }`, implicit return of the last
  expression, `and`/`or`, no mandatory semicolons. Pass ids as `str(...)`.

## Important Files

| File | Why |
|---|---|
| `CMakeLists.txt` | Sole build definition (one executable target, `GLOB_RECURSE` over `src/**`) |
| `src/main.cpp` | Entry point; CLI mode dispatch |
| `src/game/HavelIntegration.{h,cpp}` | All Havel ↔ engine bindings; the frame loops for scripted modes |
| `src/game/GameRuntime.{h,cpp}` | 2D scripted object sandbox |
| `src/game/GameRuntime3D.{h,cpp}` | 3D scripted object/camera/framebuffer sandbox |
| `src/game/Game3D.{h,cpp}` | Default demo app + render pipeline |
| `src/render/Renderer3D.h`, `src/scene/Scene.h` | Scene rendering contract |
| `src/asset/ResourceManager.{h,cpp}` | Shader/texture cache + path resolution |
| `config/game.cfg` | INI render flags (`UseReflection`, `ReflectionIntensity`, …) |
| `configuration/root_directory.h(.in)` | CMake-configured project root path |
| `.gitmodules` | `havel` submodule — must be initialized |

## Runtime/Tooling Preferences

- **Toolchain**: GCC/Clang with C++23, CMake ≥ 3.28.1. Linux/X11 is the primary
  and only fully configured platform.
- **Havel libs must be pre-built** by the submodule's own
  `cmake` build (`cd havel && ./build.sh 6 build`); the engine only **links**
  the resulting `havel/build-debug/*.a`. `HAVEL_BUILD_DIR` is hardcoded to
  `build-debug`, so a Havel `build-release` requires editing `CMakeLists.txt`.
- Adding or deleting `.cpp` files under `src/` **requires re-running cmake**
  (source list is captured at configure time by `GLOB_RECURSE`).
- Assets are copied to `bin/` at configure time (`textures`, `levels`,
  `shaders`, `audio`) and `shaders`/`models`/`textures` to the build dir
  post-build; run the binary from `bin/` or repo root.
- `test/`, `include/math/test/`, `include/math/program.cpp`,
  `src/asset/CMakeLists.txt`, `cmake/modules/`, and `toolchain.cmake` are
  **dead** — not referenced by any build. Do not extend them as if live.

## Testing & QA

There is **no automated test suite**: no `enable_testing()`, no `add_test()`, no
gtest/Catch/doctest, no CI config.

- `test/*.cpp` are standalone LearnOpenGL demo programs, never compiled by the
  build system. Build one ad hoc if needed:
  `g++ -std=c++23 -Iinclude_libs test/square.cpp src/glad.c -lglfw -ldl -o /tmp/t`
- `include/math/test/*.h` + `include/math/program.cpp` are a hand-rolled,
  unbuilt math-assert harness (contains a "check googletest" TODO).
- `make test` is misleading: it delegates to `./build.sh test`, which has no
  such verb and just rebuilds the engine.

**Verification is manual and GUI-observational.** After a change, build and run
each affected mode and inspect the window plus terminal output:

```bash
./build.sh && ./bin/GameEngine pong      # 2D scripted path
./bin/GameEngine fps                     # 3D scripted path
./bin/GameEngine                         # Game3D demo pipeline
./bin/GameEngine --graph                 # graph path
```

Regression-relevant touch points: reflection/mirror/skybox toggles
(`config/game.cfg` + in-app `toggleKey` bindings), post-process framebuffer
resize on window resize, and script binding arity changes (existing `.hv`
scripts assume the current string-binding signatures).