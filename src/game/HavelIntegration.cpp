#include "HavelIntegration.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cstring>
#include <unordered_map>
#include <functional>
#include <memory>

#include <havel.h>
#include "havel-lang/runtime/HavelEngine.hpp"
#include "../demos/Game3D.h"
#include "GameRuntime.h"
#include "GameRuntime3D.h"
#include "../ui/Gui.h"
#include <GLFW/glfw3.h>

namespace {
// The Havel VM only executes bytecode when a scheduler is installed
// (VM::execute's body lives entirely inside `if (scheduler_)`). The C API's
// HavelState never sets one and HavelEngine keeps its VM private, so the engine
// owns the VM itself and installs the process-wide scheduler.
class GemGLHavelRuntime {
public:
    ~GemGLHavelRuntime() {
        if (vm) {
            vm->setScheduler(nullptr);
            vm.reset();
        }
    }

    bool start() {
        try {
            havel::HostContext ctx;
            ctx.vm = nullptr;
            vm = std::make_unique<havel::compiler::VM>(ctx);
            vm->setScheduler(&havel::compiler::Scheduler::instance());
            vm->setYieldCallback([] {
                havel::compiler::Scheduler::instance()
                    .wakeSleepingGoroutines();
            });
            return true;
        } catch (const std::exception& e) {
            lastError = e.what();
            return false;
        }
    }

    // Builds a Havel string Value on the VM heap for host-call returns.
    havel::core::Value makeString(const std::string& s) {
        if (!vm) throw std::runtime_error("Havel VM not initialized");
        return havel::core::Value::makeStringId(
            vm->heap().allocateString(s).id);
    }

    // Builds an argument Value: strings that parse as numbers cross the
    // boundary as numbers so script arithmetic (e.g. 400 * s) keeps working.
    havel::core::Value makeArg(const std::string& s) {
        if (s.empty()) return makeString(s);
        char* end = nullptr;
        double d = std::strtod(s.c_str(), &end);
        if (end && *end == '\0') {
            return havel::core::Value::makeDouble(d);
        }
        return makeString(s);
    }

    std::unique_ptr<havel::compiler::VM> vm;
    std::string lastError;
};
}

class HavelScriptIntegration::Impl {
public:
    struct FunctionCtx {
        std::string name;
    };

    GemGLHavelRuntime runtime;
    std::string lastError;
    bool initialized = false;
    void* gameContext = nullptr;
    std::unordered_map<std::string, std::function<std::string(const std::vector<std::string>&)>> registeredFunctions;
    std::vector<std::unique_ptr<FunctionCtx>> functionContexts;

    Impl() = default;
};

namespace {
    void havel_host_call(HavelScriptIntegration::Impl* impl,
                         const std::string& name,
                         const std::vector<std::string>& args,
                         std::string& out) {
        auto it = impl->registeredFunctions.find(name);
        if (it == impl->registeredFunctions.end()) {
            out = "";
            return;
        }
        out = it->second(args);
    }

    // Calls a script global by name with string arguments.
    void call_named_script(HavelScriptIntegration::Impl* impl,
                           const std::string& name,
                           const std::vector<std::string>& args = {}) {
        if (!impl->runtime.vm) return;
        auto* vm = impl->runtime.vm.get();
        havel::core::Value callee;
        bool found = false;
        // A script function is normally visible as a global, but the compiler
        // also emits it into the compiled chunk (and builtins of the same name
        // can occupy the global slot), so fall back to the chunk's own table.
        auto& globals = vm->getGlobals();
        auto it = globals.find(name);
        if (it != globals.end() && !it->second.isHostFuncId()) {
            callee = it->second;
            found = true;
        }
        if (!found && vm->getMainChunk() &&
            vm->getMainChunk()->getFunction(name)) {
            uint32_t idx = vm->getMainChunk()->getFunctionIndex(
                vm->getMainChunk()->getFunction(name));
            callee = havel::core::Value::makeFunctionObjId(idx);
            found = true;
        }
        if (!found) return;  // script didn't define it
        // A free function's param_count is exactly its declared parameters,
        // so pass one slot per argument (e.g. the delta time for fn update(s)).
        // Verified: fn update(s) receives the numeric delta in s.
        std::vector<havel::core::Value> vals;
        vals.reserve(args.size());
        for (const auto& a : args) vals.push_back(impl->runtime.makeArg(a));
        vm->callFunction(callee, vals);
    }
}

HavelScriptIntegration::HavelScriptIntegration()
    : impl(std::make_unique<Impl>()) {
}

HavelScriptIntegration::~HavelScriptIntegration() {
    shutdown();
}

HavelScriptIntegration::HavelScriptIntegration(HavelScriptIntegration&&) noexcept = default;
HavelScriptIntegration& HavelScriptIntegration::operator=(HavelScriptIntegration&&) noexcept = default;

bool HavelScriptIntegration::initialize() {
    if (impl->initialized) {
        return true;
    }

    try {
        if (!impl->runtime.start()) {
            impl->lastError = "Failed to create Havel VM: " + impl->runtime.lastError;
            return false;
        }

        impl->initialized = true;
        std::cout << "[Havel] Scripting engine initialized" << std::endl;
        return true;
    } catch (const std::exception& e) {
        impl->lastError = std::string("Failed to initialize Havel: ") + e.what();
        std::cerr << "[Havel] Error: " << impl->lastError << std::endl;
        return false;
    }
}

bool HavelScriptIntegration::isInitialized() const {
    return impl->initialized;
}

bool HavelScriptIntegration::executeString(const std::string& code, const std::string& sourceName) {
    if (!impl->initialized) {
        impl->lastError = "Havel not initialized";
        return false;
    }

    havel::compiler::PipelineOptions options;
    options.compile_unit_name = sourceName;
    options.vm_override = impl->runtime.vm.get();

    try {
        auto result = havel::compiler::runBytecodePipeline(code, "__main__", options);
        (void)result;
        return true;
    } catch (const std::exception& e) {
        impl->lastError = e.what();
        std::cerr << "[Havel] Execution error in " << sourceName << ": " << impl->lastError << std::endl;
        return false;
    }
}

bool HavelScriptIntegration::executeFile(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in) {
        impl->lastError = "cannot open file: " + filepath;
        std::cerr << "[Havel] Error in file: " << filepath << " - " << impl->lastError << std::endl;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return executeString(buffer.str(), filepath);
}

bool HavelScriptIntegration::callFunction(const std::string& functionName,
                      const std::vector<std::string>& args) {
    if (!impl->initialized) {
        impl->lastError = "Havel not initialized";
        return false;
    }

    try {
        auto& globals = impl->runtime.vm->getGlobals();
        auto it = globals.find(functionName);
        if (it == globals.end()) {
            impl->lastError = "function not defined: " + functionName;
            return false;
        }
        std::vector<havel::core::Value> vals;
        vals.reserve(args.size());
        for (const auto& a : args) vals.push_back(impl->runtime.makeArg(a));
        impl->runtime.vm->callFunction(it->second, vals);
        impl->lastError.clear();
        return true;
    } catch (const std::exception& e) {
        impl->lastError = e.what();
        std::cerr << "[Havel] Error calling function " << functionName << ": " << impl->lastError << std::endl;
        return false;
    }
}

std::string HavelScriptIntegration::getLastError() const {
    return impl->lastError;
}

void HavelScriptIntegration::registerFunction(const std::string& name,
    std::function<std::string(const std::vector<std::string>&)> fn) {
    if (!impl->initialized) {
        std::cerr << "[Havel] Cannot register function '" << name << "': Havel not initialized" << std::endl;
        return;
    }

    impl->registeredFunctions[name] = std::move(fn);

    // Arguments cross the boundary as strings and values come back as strings,
    // matching how the .hv scripts call these host bindings.
    Impl* implPtr = impl.get();
    const std::string boundName = name;
    impl->runtime.vm->registerHostFunction(name,
        [implPtr, boundName](const std::vector<havel::core::Value>& args)
            -> havel::core::Value {
            std::vector<std::string> strings;
            strings.reserve(args.size());
            for (const auto& a : args) {
                strings.push_back(implPtr->runtime.vm->resolveStringKey(a));
            }
            std::string out;
            havel_host_call(implPtr, boundName, strings, out);
            // Host bindings are string-typed on both sides, but scripts do
            // arithmetic on numeric results (e.g. 400 * delta()), so values
            // that parse as numbers cross back as numbers.
            return implPtr->runtime.makeArg(out);
        });
}

void HavelScriptIntegration::setGameContext(void* game) {
    impl->gameContext = game;
}

void HavelScriptIntegration::shutdown() {
    if (!impl->initialized) return;

    impl->registeredFunctions.clear();
    impl->functionContexts.clear();
    impl->runtime.vm.reset();
    impl->initialized = false;
    std::cout << "[Havel] Scripting engine shutdown" << std::endl;
}

bool HavelScriptIntegration::reload(const std::string& filepath) {
    if (!impl->initialized) return false;
    shutdown();
    if (!initialize()) return false;
    return executeFile(filepath);
}

bool HavelScriptIntegration::runRuntime(bool is3D) {
    if (!impl->initialized) {
        std::cerr << "[Havel] runtime not initialized" << std::endl;
        return false;
    }
    const std::string binding = is3D ? "runtime_run3d" : "runtime_run";
    auto it = impl->registeredFunctions.find(binding);
    if (it == impl->registeredFunctions.end()) {
        std::cerr << "[Havel] binding '" << binding << "' not registered" << std::endl;
        return false;
    }
    try {
        std::string result = it->second(std::vector<std::string>{});
        return result != "error";
    } catch (const std::exception& e) {
        std::cerr << "[Havel] " << binding << " failed: " << e.what() << std::endl;
        return false;
    }
}

void HavelScriptIntegration::registerDefaultBindings() {
    registerFunction("print", [](const std::vector<std::string>& args) {
        std::string msg;
        for (size_t i = 0; i < args.size(); i++) {
            if (i > 0) msg += " ";
            msg += args[i];
        }
        std::cout << msg << std::endl;
        return std::string("ok");
    });

    registerFunction("get_fps", [this](const std::vector<std::string>&) {
        if (impl->gameContext) {
            return std::string("fps query called");
        }
        return std::string("no game context");
    });

    registerFunction("get_level", [this](const std::vector<std::string>&) {
        if (impl->gameContext) {
            auto* game = static_cast<Game3D*>(impl->gameContext);
            return game->useSolarSystemScene ? std::string("solar-system")
                                             : std::string("models");
        }
        return std::string("0");
    });

    registerFunction("set_level", [this](const std::vector<std::string>& args) {
        if (!impl->gameContext || args.empty()) return std::string("error: missing level number");
        auto* game = static_cast<Game3D*>(impl->gameContext);
        try {
            int lvl = std::stoi(args[0]);
            // Levels map onto the two scene kinds the engine ships: 0 = solar
            // system, 1 = model viewer. Anything else is rejected by the script.
            if (lvl == 0 || lvl == 1) {
                game->useSolarSystemScene = (lvl == 0);
                return std::string("ok");
            }
        } catch (...) {}
        return std::string("error: invalid level");
    });

    registerFunction("reset_game", [this](const std::vector<std::string>&) {
        if (impl->gameContext) {
            static_cast<Game3D*>(impl->gameContext)->reset();
            return std::string("ok");
        }
        return std::string("error: no game context");
    });

    registerFunction("get_window_size", [this](const std::vector<std::string>&) {
        if (impl->gameContext) {
            auto* game = static_cast<Game3D*>(impl->gameContext);
            GLFWwindow* window = glfwGetCurrentContext();
            if (!window) return std::string("0 0");
            int width = 0, height = 0;
            glfwGetWindowSize(window, &width, &height);
            (void)game;
            return std::to_string(width) + " " + std::to_string(height);
        }
        return std::string("0 0");
    });

    std::cout << "[Havel] Registered default bindings" << std::endl;
}

void HavelScriptIntegration::registerRuntimeBindings(GameRuntime* rt) {
    registerFunction("obj_rect", [rt](const std::vector<std::string>& a) {
        float x = a.size() > 0 ? std::stof(a[0]) : 0;
        float y = a.size() > 1 ? std::stof(a[1]) : 0;
        float w = a.size() > 2 ? std::stof(a[2]) : 32;
        float h = a.size() > 3 ? std::stof(a[3]) : 32;
        return std::to_string(rt->createObject("rect", x, y, w, h));
    });

    registerFunction("obj_set_x", [rt](const std::vector<std::string>& a) {
        if (a.size() < 2) return std::string("0");
        int idx = std::stoi(a[0]); float v = std::stof(a[1]);
        rt->getObject(idx).x = v; return std::string("1");
    });
    registerFunction("obj_get_x", [rt](const std::vector<std::string>& a) {
        if (a.empty()) return std::string("0");
        return std::to_string(rt->getObject(std::stoi(a[0])).x);
    });
    registerFunction("obj_set_y", [rt](const std::vector<std::string>& a) {
        if (a.size() < 2) return std::string("0");
        rt->getObject(std::stoi(a[0])).y = std::stof(a[1]); return std::string("1");
    });
    registerFunction("obj_get_y", [rt](const std::vector<std::string>& a) {
        if (a.empty()) return std::string("0");
        return std::to_string(rt->getObject(std::stoi(a[0])).y);
    });
    registerFunction("obj_set_color", [rt](const std::vector<std::string>& a) {
        if (a.size() < 4) return std::string("0");
        int idx = std::stoi(a[0]);
        rt->getObject(idx).r = std::stof(a[1]);
        rt->getObject(idx).g = std::stof(a[2]);
        rt->getObject(idx).b = std::stof(a[3]);
        return std::string("1");
    });

    registerFunction("key_down", [rt](const std::vector<std::string>& a) {
        if (a.empty()) return std::string("0");
        int key = 0;
        auto& k = a[0];
        if (k == "up") key = GLFW_KEY_UP; else if (k == "down") key = GLFW_KEY_DOWN;
        else if (k == "left") key = GLFW_KEY_LEFT; else if (k == "right") key = GLFW_KEY_RIGHT;
        else if (k == "w" || k == "W") key = GLFW_KEY_W; else if (k == "s" || k == "S") key = GLFW_KEY_S;
        else if (k == "a" || k == "A") key = GLFW_KEY_A; else if (k == "d" || k == "D") key = GLFW_KEY_D;
        else if (k == "space") key = GLFW_KEY_SPACE; else if (k == "enter") key = GLFW_KEY_ENTER;
        bool pressed = rt->keyDown(key);
        return pressed ? std::string("1") : std::string("0");
    });

    registerFunction("delta", [rt](const std::vector<std::string>&) {
        return std::to_string(rt->delta());
    });

    registerFunction("get_width", [rt](const std::vector<std::string>&) {
        return std::to_string(rt->getWidth());
    });

    registerFunction("get_height", [rt](const std::vector<std::string>&) {
        return std::to_string(rt->getHeight());
    });

    registerFunction("time", [rt](const std::vector<std::string>&) {
        return std::to_string(rt->getTime());
    });

    registerFunction("obj_destroy", [rt](const std::vector<std::string>& a) {
        if (!a.empty()) rt->destroyObject(std::stoi(a[0]));
        return std::string("1");
    });

    registerFunction("obj_count", [rt](const std::vector<std::string>&) {
        return std::to_string(rt->gameObjectCount());
    });

    registerFunction("obj_set_w", [rt](const std::vector<std::string>& a) {
        if (a.size() >= 2) rt->getObject(std::stoi(a[0])).w = std::stof(a[1]);
        return std::string("1");
    });
    registerFunction("obj_set_h", [rt](const std::vector<std::string>& a) {
        if (a.size() >= 2) rt->getObject(std::stoi(a[0])).h = std::stof(a[1]);
        return std::string("1");
    });

    registerFunction("obj_hide", [rt](const std::vector<std::string>& a) {
        if (!a.empty()) rt->getObject(std::stoi(a[0])).hidden = true;
        return std::string("1");
    });

    // Run the game loop: calls the script's init/input/update/render functions by name
    registerFunction("runtime_run", [this, rt](const std::vector<std::string>& a) {
        std::string initFn = a.size() > 0 ? a[0] : "init";
        std::string inputFn = a.size() > 1 ? a[1] : "input";
        std::string updateFn = a.size() > 2 ? a[2] : "update";
        std::string renderFn = a.size() > 3 ? a[3] : "render";

        call_named_script(impl.get(), initFn.c_str());

        while (!rt->shouldClose()) {
            rt->beginFrame();
            call_named_script(impl.get(), inputFn.c_str());
            // Scripts take the frame delta: fn update(s)
            const float dt2d = rt->delta();
            if (dt2d > 0.0f) {
                call_named_script(impl.get(), updateFn.c_str(),
                                  {std::to_string(dt2d)});
            } else {
                call_named_script(impl.get(), updateFn.c_str());
            }
            for (int i = 0; i < rt->gameObjectCount(); i++)
                rt->draw(i);
            call_named_script(impl.get(), renderFn.c_str());
            rt->endFrame();
        }
        return std::string("done");
    });
}

void HavelScriptIntegration::registerRuntime3DBindings(GameRuntime3D* rt3d) {
    registerFunction("obj3d_cube", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 7) return std::string("-1");
        float x = std::stof(a[0]), y = std::stof(a[1]), z = std::stof(a[2]);
        float sx = std::stof(a[3]), sy = std::stof(a[4]), sz = std::stof(a[5]);
        float r = std::stof(a[6]), g = a.size() > 7 ? std::stof(a[7]) : 0.8f, b = a.size() > 8 ? std::stof(a[8]) : 0.8f;
        int id = rt3d->createObject("cube", glm::vec3(x, y, z), glm::vec3(sx, sy, sz), glm::vec3(r, g, b));
        return std::to_string(id);
    });

    registerFunction("obj3d_sphere", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 4) return std::string("-1");
        float x = std::stof(a[0]), y = std::stof(a[1]), z = std::stof(a[2]);
        float rad = std::stof(a[3]);
        float r = a.size() > 4 ? std::stof(a[4]) : 1.0f, g = a.size() > 5 ? std::stof(a[5]) : 0.2f, b = a.size() > 6 ? std::stof(a[6]) : 0.2f;
        return std::to_string(rt3d->createObject("sphere", glm::vec3(x, y, z), glm::vec3(rad), glm::vec3(r, g, b)));
    });

    registerFunction("cam_get_pos", [rt3d](const std::vector<std::string>&) {
        auto p = rt3d->camPos();
        return std::to_string(p.x) + " " + std::to_string(p.y) + " " + std::to_string(p.z);
    });

    registerFunction("cam_get_front", [rt3d](const std::vector<std::string>&) {
        auto f = rt3d->camFront();
        return std::to_string(f.x) + " " + std::to_string(f.y) + " " + std::to_string(f.z);
    });

    registerFunction("cam_move", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 2) return std::string("0");
        int dir = std::stoi(a[0]);
        rt3d->moveCamera(dir, rt3d->delta());
        return std::string("1");
    });

    registerFunction("key_down", [rt3d](const std::vector<std::string>& a) {
        if (a.empty()) return std::string("0");
        int key = 0;
        auto& k = a[0];
        if (k == "w" || k == "W") key = GLFW_KEY_W; else if (k == "s" || k == "S") key = GLFW_KEY_S;
        else if (k == "a" || k == "A") key = GLFW_KEY_A; else if (k == "d" || k == "D") key = GLFW_KEY_D;
        else if (k == "space") key = GLFW_KEY_SPACE; else if (k == "enter") key = GLFW_KEY_ENTER;
        else if (k == "up") key = GLFW_KEY_UP; else if (k == "down") key = GLFW_KEY_DOWN;
        return rt3d->keyDown(key) ? std::string("1") : std::string("0");
    });

    registerFunction("mouse_btn", [rt3d](const std::vector<std::string>& a) {
        int btn = a.empty() ? 0 : std::stoi(a[0]);
        return rt3d->mouseButton(btn) ? std::string("1") : std::string("0");
    });

    registerFunction("delta", [rt3d](const std::vector<std::string>&) {
        return std::to_string(rt3d->delta());
    });

    registerFunction("get_time", [rt3d](const std::vector<std::string>&) {
        return std::to_string(rt3d->getTime());
    });

    // Model loading
    registerFunction("load_model", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 2) return std::string("-1");
        std::string name = a[0], path = a[1];
        float x = a.size() > 2 ? std::stof(a[2]) : 0;
        float y = a.size() > 3 ? std::stof(a[3]) : 0;
        float z = a.size() > 4 ? std::stof(a[4]) : 0;
        return std::to_string(rt3d->loadModel(name, path, glm::vec3(x,y,z), glm::vec3(0), glm::vec3(1)));
    });

    // Shaders
    registerFunction("load_shader", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 3) return std::string("0");
        return std::to_string(rt3d->loadShader(a[0], a[1], a[2]));
    });
    registerFunction("shader_vec3", [rt3d](const std::vector<std::string>& a) {
        if (a.size() >= 5) rt3d->setShaderVec3(a[0], a[1], std::stof(a[2]), std::stof(a[3]), std::stof(a[4]));
        return std::string("1");
    });
    registerFunction("shader_float", [rt3d](const std::vector<std::string>& a) {
        if (a.size() >= 3) rt3d->setShaderFloat(a[0], a[1], std::stof(a[2]));
        return std::string("1");
    });

    // Framebuffers
    registerFunction("fb_create", [rt3d](const std::vector<std::string>& a) {
        int w = a.size() > 0 ? std::stoi(a[0]) : rt3d->getWidth();
        int h = a.size() > 1 ? std::stoi(a[1]) : rt3d->getHeight();
        return std::to_string(rt3d->createFramebuffer(w, h));
    });
    registerFunction("fb_bind", [rt3d](const std::vector<std::string>& a) {
        if (!a.empty()) rt3d->bindFramebuffer(std::stoi(a[0]));
        return std::string("1");
    });
    registerFunction("fb_unbind", [rt3d](const std::vector<std::string>&) {
        rt3d->unbindFramebuffer(); return std::string("1");
    });
    registerFunction("fb_color_tex", [rt3d](const std::vector<std::string>& a) {
        if (a.empty()) return std::string("0");
        return std::to_string(rt3d->fbColorTexture(std::stoi(a[0])));
    });

    // Audio (stub)
    registerFunction("play_sound", [rt3d](const std::vector<std::string>& a) {
        if (!a.empty()) rt3d->playSound(a[0]);
        return std::string("1");
    });

    // ImGui
    registerFunction("gui_window", [rt3d](const std::vector<std::string>& a) {
        rt3d->guiBegin(a.empty() ? "Debug" : a[0]);
        return std::string("1");
    });
    registerFunction("gui_end", [rt3d](const std::vector<std::string>&) {
        rt3d->guiEnd(); return std::string("1");
    });
    registerFunction("gui_text", [rt3d](const std::vector<std::string>& a) {
        std::string t;
        for (size_t i = 0; i < a.size(); i++) { if (i > 0) t += " "; t += a[i]; }
        rt3d->guiText(t);
        return std::string("1");
    });
    registerFunction("gui_button", [rt3d](const std::vector<std::string>& a) {
        return rt3d->guiButton(a.empty() ? "OK" : a[0]) ? std::string("1") : std::string("0");
    });
    registerFunction("gui_slider", [rt3d](const std::vector<std::string>& a) {
        if (a.size() < 4) return std::string("0");
        return std::to_string(rt3d->guiSlider(a[0], std::stof(a[1]), std::stof(a[2]), std::stof(a[3])));
    });

    registerFunction("runtime_run3d", [this, rt3d](const std::vector<std::string>& a) {
        std::string initFn = a.size() > 0 ? a[0] : "init";
        std::string inputFn = a.size() > 1 ? a[1] : "input";
        std::string updateFn = a.size() > 2 ? a[2] : "update";
        std::string renderFn = a.size() > 3 ? a[3] : "render";
        call_named_script(impl.get(), initFn.c_str());
        while (!rt3d->shouldClose()) {
            rt3d->beginFrame();
            call_named_script(impl.get(), inputFn.c_str());
            // Scripts take the frame delta: fn update(s)
            const float dt3d = rt3d->delta();
            if (dt3d > 0.0f) {
                call_named_script(impl.get(), updateFn.c_str(),
                                  {std::to_string(dt3d)});
            } else {
                call_named_script(impl.get(), updateFn.c_str());
            }
            Gui::Start();
            call_named_script(impl.get(), renderFn.c_str());
            Gui::Render();
            rt3d->endFrame();
        }
        return std::string("done");
    });
}
