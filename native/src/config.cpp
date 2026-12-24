#include "config.h"
#include "core.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

void load_config(const char* directory, Config& config) {
    char path[448];
    std::snprintf(path, sizeof(path), "%s/universal-lib.ini", directory);
    std::ifstream input(path);
    if (!input) {
        std::ofstream output(path);
        output << "x=0.5\ny=0.5\nwidth_m=0.52\nupdate_ms=250\nvisible=1\n"
                  "renderer=auto\nbackend=auto\n";
    }
    char line[256];
    while (input && input.getline(line, sizeof(line))) {
        char* equals = std::strchr(line, '=');
        if (!equals) continue;
        *equals++ = '\0';
        if (std::strcmp(line, "renderer") == 0) {
            if (std::strcmp(equals, "auto") == 0) config.renderer = Renderer::Auto;
            else if (std::strcmp(equals, "surface") == 0) config.renderer = Renderer::Surface;
            else if (std::strcmp(equals, "gles") == 0) config.renderer = Renderer::Gles;
            else if (std::strcmp(equals, "vulkan") == 0) config.renderer = Renderer::Vulkan;
            else {
                config.renderer = Renderer::Auto;
                report("ERROR: unknown renderer '%s'; using auto", equals);
            }
            continue;
        }
        if (std::strcmp(line, "backend") == 0) {
            if (std::strcmp(equals, "auto") == 0) config.backend = Backend::Auto;
            else if (std::strcmp(equals, "openxr") == 0) config.backend = Backend::OpenXR;
            else if (std::strcmp(equals, "vrapi") == 0) config.backend = Backend::VrApi;
            else {
                config.backend = Backend::Auto;
                report("ERROR: unknown backend '%s'; using auto", equals);
            }
            continue;
        }
        const float number = std::strtof(equals, nullptr);
        if (!std::isfinite(number)) continue;
        if (std::strcmp(line, "x") == 0) config.x = std::clamp(number, 0.0F, 1.0F);
        else if (std::strcmp(line, "y") == 0) config.y = std::clamp(number, 0.0F, 1.0F);
        else if (std::strcmp(line, "width_m") == 0) config.widthMeters = std::clamp(number, 0.1F, 1.5F);
        else if (std::strcmp(line, "update_ms") == 0)
            config.updateMs = static_cast<uint32_t>(std::clamp(number, 16.0F, 5000.0F));
        else if (std::strcmp(line, "visible") == 0) config.visible = number != 0.0F;
    }
    const char* renderer = std::getenv("UNIVERSAL_LIB_RENDERER");
    if (renderer) {
        if (std::strcmp(renderer, "auto") == 0) config.renderer = Renderer::Auto;
        else if (std::strcmp(renderer, "surface") == 0) config.renderer = Renderer::Surface;
        else if (std::strcmp(renderer, "gles") == 0) config.renderer = Renderer::Gles;
        else report("ERROR: invalid launcher renderer '%s'; using configuration file", renderer);
    }
}
