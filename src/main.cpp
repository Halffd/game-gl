// Engine entry point. main() wires the engine managers and dispatches the
// requested mode; every subsystem's lifetime belongs to a manager, not main.

#include "Game3D.h"
#include "game/GameRuntime.h"
#include "game/GameRuntime3D.h"
#include "game/HavelIntegration.h"
#include "graph/GraphApp.h"

#include <iostream>
#include <string>

namespace {

// Owns the Havel scripting engine for the process lifetime. Safe to call
// every entry point with: methods are no-ops when scripting failed to start.
class ScriptManager {
public:
    bool initialize() {
        if (!m_havel.initialize())
            return false;
        m_havel.registerDefaultBindings();
        std::cout << "[Main] Havel scripting initialized" << std::endl;
        return true;
    }

    bool available() const { return m_havel.isInitialized(); }

    HavelScriptIntegration& script() { return m_havel; }

    // Points the default bindings at the Game* context they read from.
    void setGameContext(Game3D* game) { m_havel.setGameContext(game); }

    // Runs `path`, reporting its error to stderr. Returns false when it fails
    // or when scripting is unavailable (callers must check available()).
    bool runFile(const std::string& path) {
        if (!available())
            return false;
        if (m_havel.executeFile(path))
            return true;
        std::cerr << "[Main] Script failed: " << m_havel.getLastError()
                  << std::endl;
        return false;
    }

private:
    HavelScriptIntegration m_havel;
};

// Owns a 2D scripted runtime (GameRuntime) plus the Havel script driving it.
class Scripted2DManager {
public:
    int launch(ScriptManager& scripts, const std::string& title, int width,
               int height, const std::string& scriptPath) {
        if (!m_runtime.initWindow(title, width, height))
            return 0;

        scripts.script().registerRuntimeBindings(&m_runtime);
        if (!scripts.available())
            return 0;
        if (!scripts.runFile(scriptPath))
            return 0; // script failed: no loop to run
        scripts.script().runRuntime(false);
        return 0;
    }

private:
    GameRuntime m_runtime;
};

// Owns the 3D scripted runtime (GameRuntime3D): framebuffers, models, sound.
class Scripted3DManager {
public:
    int launch(ScriptManager& scripts, const std::string& title, int width,
               int height, const std::string& scriptPath) {
        if (!m_runtime.initWindow(title, width, height))
            return 0;

        scripts.script().registerRuntime3DBindings(&m_runtime);
        if (!scripts.available())
            return 0;
        if (!scripts.runFile(scriptPath))
            return 0; // script failed: no loop to run
        scripts.script().runRuntime(true);
        return 0;
    }

private:
    GameRuntime3D m_runtime;
};

// Owns the default C++ demo scene (Game3D) and the render window it drives.
class DemoSceneManager {
public:
    void init(bool useSolarSystemScene) {
        m_game.useSolarSystemScene = useSolarSystemScene;
        m_game.init();
    }

    Game3D& game() { return m_game; }

    void run() { m_game.run(); }

private:
    Game3D m_game;
};

} // namespace

int main(int argc, char* argv[]) {
    ScriptManager scripts;
    if (!scripts.initialize())
        std::cerr << "[Main] Warning: Havel initialization failed" << std::endl;

    const std::string mode = argc >= 2 ? argv[1] : "";

    if (mode == "--script-test") {
        scripts.runFile("scripts/test.hv"); // silent when unavailable
        return 0;
    }

    if (mode == "pong")
        return Scripted2DManager().launch(scripts, "Pong", 800, 600,
                                         "demos/pong.hv");

    if (mode == "snake")
        return Scripted2DManager().launch(scripts, "Snake", 600, 600,
                                          "demos/snake.hv");

    if (mode == "fps")
        return Scripted3DManager().launch(scripts, "FPS", 1024, 768,
                                          "demos/fps.hv");

    // Everything past here runs the C++ demo scene, which also hosts the
    // default script bindings.
    DemoSceneManager demo;
    demo.init(mode != "--models");
    scripts.setGameContext(&demo.game());
    scripts.runFile("scripts/test.hv");

    if (mode.empty()) {
        std::cout << "No mode specified, auto-starting in 3D mode..."
                  << std::endl;
        demo.run();
    } else if (mode == "--graph") {
        GraphApp app;
        app.run();
    } else if (mode == "3d" || mode == "--models") {
        demo.run();
    } else {
        std::cout << "Use: pong, snake, --graph, --models, 2d, 3d, --script-test"
                  << std::endl;
    }
    return 0;
}