#include <SDL3/SDL_main.h>

#include <filesystem>

#include "Application.h"
#include "core/Log.h"

int main(int argc, char *argv[])
{
    Application app;
    app.init();

    if (argc > 1) {
        app.requestLoad(std::filesystem::path(argv[1]));
    } else {
        core::log("No model given; usage: vulkanapp path/to/scene.gltf [path/to/environment.hdr]");
    }
    if (argc > 2) {
        app.requestEnvironment(std::filesystem::path(argv[2]));
    }

    app.run();
    app.shutdown();
    return 0;
}
