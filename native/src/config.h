#pragma once

#include <cstdint>

enum class Renderer { Auto, Surface, Gles, Vulkan };
enum class Backend { Auto, OpenXR, VrApi };

struct Config {
    float x = 0.5F;
    float y = 0.5F;
    float widthMeters = 0.52F;
    uint32_t updateMs = 250;
    bool visible = true;
    Renderer renderer = Renderer::Auto;
    Backend backend = Backend::Auto;
};

void load_config(const char* directory, Config& config);
